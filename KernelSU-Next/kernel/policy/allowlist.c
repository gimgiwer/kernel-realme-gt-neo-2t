#include <linux/rcupdate.h>
#include <linux/limits.h>
#include <linux/rculist.h>
#include <linux/mutex.h>
#include <linux/task_work.h>
#include <linux/capability.h>
#include <linux/compiler.h>
#include <linux/fs.h>
#include <linux/gfp.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/printk.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/version.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 11, 0)
#include <linux/sched/task.h>
#else
#include <linux/sched.h>
#endif
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 14, 0)
#include <linux/compiler_types.h>
#endif

#include "klog.h" // IWYU pragma: keep
#include "ksu.h"
#include "runtime/ksud_boot.h"
#include "selinux/selinux.h"
#include "policy/allowlist.h"
#include "policy/uid_policy.h"
#include "uapi/supercall.h"
#include "manager/manager_identity.h"
#include "feature/shell_su_adb_only.h"
#include "infra/su_mount_ns.h"
#include "compat/kernel_compat.h"

#define FILE_MAGIC 0x7f4b5355 // ' KSU', u32
#define FILE_FORMAT_VERSION 4 // u32

#define KSU_APP_PROFILE_PRESERVE_UID 9999 // NOBODY_UID
#define KSU_DEFAULT_SELINUX_DOMAIN "u:r:" KERNEL_SU_DOMAIN ":s0"

// default profiles, these may be used frequently, so we cache it
static struct root_profile default_root_profile;
static struct non_root_profile default_non_root_profile = { .umount_modules = true };

static int allow_list_arr[PAGE_SIZE / sizeof(int)] __read_mostly
	__aligned(PAGE_SIZE);
static int allow_list_pointer __read_mostly = 0;
static DEFINE_SPINLOCK(allow_list_arr_lock);

static void add_uid_to_arr(uid_t uid)
{
	unsigned long flags;
	int i;

	spin_lock_irqsave(&allow_list_arr_lock, flags);
	for (i = 0; i < allow_list_pointer; i++) {
		if (allow_list_arr[i] == (int)uid) {
			spin_unlock_irqrestore(&allow_list_arr_lock, flags);
			return;
		}
	}
	if (allow_list_pointer >= ARRAY_SIZE(allow_list_arr)) {
		spin_unlock_irqrestore(&allow_list_arr_lock, flags);
		pr_err("too many apps registered\n");
		WARN_ON(1);
		return;
	}
	allow_list_arr[allow_list_pointer++] = uid;
	spin_unlock_irqrestore(&allow_list_arr_lock, flags);
}

static void remove_uid_from_arr(uid_t uid)
{
	unsigned long flags;
	int i;

	spin_lock_irqsave(&allow_list_arr_lock, flags);
	for (i = 0; i < allow_list_pointer; ) {
		if (allow_list_arr[i] == (int)uid) {
			int remaining = allow_list_pointer - 1 - i;
			if (remaining > 0) {
				memmove(&allow_list_arr[i], &allow_list_arr[i + 1],
					remaining * sizeof(allow_list_arr[0]));
			}
			allow_list_pointer--;
			allow_list_arr[allow_list_pointer] = -1;
			continue;
		}
		i++;
	}
	spin_unlock_irqrestore(&allow_list_arr_lock, flags);
}

static void init_default_profiles()
{
	kernel_cap_t full_cap = CAP_FULL_SET;

    default_root_profile.uid = 0;
    default_root_profile.gid = 0;
    default_root_profile.groups_count = 1;
    default_root_profile.groups[0] = 0;
    memcpy(&default_root_profile.capabilities.effective, &full_cap,
           sizeof(default_root_profile.capabilities.effective));
    default_root_profile.namespaces = KSU_NS_INHERITED;
    strcpy(default_root_profile.selinux_domain, KSU_DEFAULT_SELINUX_DOMAIN);

	// This means that we will umount modules by default!
	default_non_root_profile.umount_modules = true;
    	default_root_profile.flags = 0;
}

struct perm_data {
    struct list_head list;
    struct rcu_head rcu;
    struct app_profile profile;
};

static struct list_head allow_list;

static uint8_t allow_list_bitmap[PAGE_SIZE] __read_mostly __aligned(PAGE_SIZE);
#define BITMAP_UID_MAX ((sizeof(allow_list_bitmap) * BITS_PER_BYTE) - 1)

#define KERNEL_SU_ALLOWLIST "/data/adb/ksu/.allowlist"

void ksu_persistent_allow_list(void);

void ksu_show_allow_list(void)
{
    struct perm_data *p = NULL;
    pr_info("ksu_show_allow_list\n");
    rcu_read_lock();
    list_for_each_entry_rcu (p, &allow_list, list) {
        pr_info("uid :%d, allow: %d\n", p->profile.current_uid,
                p->profile.allow_su);
    }
    rcu_read_unlock();
}

#ifdef CONFIG_KSU_DEBUG
static void ksu_grant_root_to_shell()
{
    struct app_profile profile = {
        .version = KSU_APP_PROFILE_VER,
        .allow_su = true,
        .current_uid = 2000,
    };
    strcpy(profile.key, "com.android.shell");
    strcpy(profile.rp_config.profile.selinux_domain,
           KSU_DEFAULT_SELINUX_DOMAIN);
    ksu_set_app_profile(&profile);
}
#endif

bool ksu_get_app_profile(struct app_profile *profile)
{
    struct perm_data *p = NULL;
    bool found = false;

    rcu_read_lock();
    list_for_each_entry_rcu (p, &allow_list, list) {
        bool uid_match = profile->current_uid == p->profile.current_uid;
        if (uid_match) {
            // found it, override it with ours
            memcpy(profile, &p->profile, sizeof(*profile));
            found = true;
            goto exit;
        }
    }

exit:
    rcu_read_unlock();
    return found;
}

static inline bool forbid_system_uid(uid_t uid)
{
#define SHELL_UID 2000
#define SYSTEM_UID 1000
	return uid < SHELL_UID && uid != SYSTEM_UID;
}

static bool uid_policy_allow_su(uid_t uid, const struct app_profile *profile)
{
    if (forbid_system_uid(uid))
        return false;
    if (unlikely(is_uid_manager(uid)))
        return true;
    return profile && profile->allow_su;
}

static bool default_uid_policy_umount(void)
{
#ifdef CONFIG_KSU_DISABLE_POLICY
    return true;
#else
    return READ_ONCE(default_non_root_profile.umount_modules);
#endif
}

static bool uid_policy_should_umount(uid_t uid, const struct app_profile *profile)
{
    if (unlikely(is_uid_manager(uid)) || unlikely(uid == WEBVIEW_ZYGOTE_UID))
        return false;
#ifdef CONFIG_KSU_DISABLE_POLICY
    return !uid_policy_allow_su(uid, profile);
#else
    if (!profile)
        return READ_ONCE(default_non_root_profile.umount_modules);
    if (profile->allow_su)
        return false;
    if (profile->nrp_config.use_default)
        return READ_ONCE(default_non_root_profile.umount_modules);
    return profile->nrp_config.profile.umount_modules;
#endif
}

static bool uid_policy_equal(const struct app_profile *old, const struct app_profile *new)
{
    uid_t uid = new->current_uid;

    return uid_policy_allow_su(uid, old) == uid_policy_allow_su(uid, new) &&
           uid_policy_should_umount(uid, old) == uid_policy_should_umount(uid, new);
}

static bool profile_valid(struct app_profile *profile)
{
	if (!profile) {
		return false;
	}

	if (strnlen(profile->key, sizeof(profile->key)) >= sizeof(profile->key)) {
		pr_err("invalid app_profile key\n");
		return false;
	}

	if (profile->version != KSU_APP_PROFILE_VER) {
		pr_info("Unsupported profile version: %d\n", profile->version);
		return false;
	}

	if (profile->allow_su) {
#ifndef CONFIG_KSU_DISABLE_POLICY
		if (profile->rp_config.profile.groups_count > KSU_MAX_GROUPS) {
			pr_err("invalid groups_count in app_profile: %s\n", profile->key);
			return false;
		}

		static const size_t domain_len = sizeof(profile->rp_config.profile.selinux_domain);
		size_t len = strnlen(profile->rp_config.profile.selinux_domain, domain_len);

		if (len == 0 || len >= domain_len) {
			pr_err("invalid selinux_domain in app_profile: %s\n", profile->key);
			return false;
		}
#endif
	}

	return true;
}

int ksu_set_app_profile(struct app_profile *profile)
{
    struct perm_data *p = NULL, *np;
    int result = 0;
    u16 count = 0;
    bool changed = false;

    if (!profile_valid(profile)) {
        pr_err("Failed to set app profile: invalid profile!\n");
        return -EINVAL;
    }

#ifdef CONFIG_KSU_DISABLE_POLICY
    if (profile->allow_su) {
        profile->rp_config.use_default = true;
        memset(profile->rp_config.template_name, 0, sizeof(profile->rp_config.template_name));
        memset(&profile->rp_config.profile, 0, sizeof(profile->rp_config.profile));
    } else {
        profile->nrp_config.use_default = true;
        memset(&profile->nrp_config.profile, 0, sizeof(profile->nrp_config.profile));
    }
#endif

    mutex_lock(&ksu_uid_policy_mutex);

    list_for_each_entry (p, &allow_list, list) {
        ++count;
        // both uid and package must match, otherwise it will break multiple package with different user id
        if (profile->current_uid == p->profile.current_uid &&
            !strcmp(profile->key, p->profile.key)) {
            // found it, just override it all!
            np = (struct perm_data *)kzalloc(sizeof(struct perm_data),
                                             GFP_KERNEL);
            if (!np) {
                result = -ENOMEM;
                goto out_unlock;
            }
            memcpy(&np->profile, profile, sizeof(*profile));
            changed = profile->current_uid != KSU_APP_PROFILE_PRESERVE_UID &&
                      strcmp(profile->key, "$") && strcmp(profile->key, "#") &&
                      !uid_policy_equal(&p->profile, profile);
            list_replace_rcu(&p->list, &np->list);
            kfree_rcu(p, rcu);
            goto out;
        }
    }

    if (unlikely(count == U16_MAX)) {
        pr_err("too many app profile\n");
        result = -E2BIG;
        goto out_unlock;
    }

    // not found, alloc a new node!
    p = (struct perm_data *)kzalloc(sizeof(struct perm_data), GFP_KERNEL);
    if (!p) {
        pr_err("ksu_set_app_profile alloc failed\n");
        result = -ENOMEM;
        goto out_unlock;
    }

    memcpy(&p->profile, profile, sizeof(*profile));
    if (profile->allow_su) {
        pr_info("set root profile, key: %s, uid: %d, gid: %d, context: %s\n",
                profile->key, profile->current_uid,
                profile->rp_config.profile.gid,
                profile->rp_config.profile.selinux_domain);
    } else {
        pr_info("set app profile, key: %s, uid: %d, umount modules: %d\n",
                profile->key, profile->current_uid,
                profile->nrp_config.profile.umount_modules);
    }

    list_add_tail_rcu(&p->list, &allow_list);
    changed = profile->current_uid != KSU_APP_PROFILE_PRESERVE_UID &&
              strcmp(profile->key, "$") && strcmp(profile->key, "#");

out:
    result = 0;

    // check if the default profiles is changed, cache it to a single struct to accelerate access.
    if (unlikely(!strcmp(profile->key, "$"))) {
#ifndef CONFIG_KSU_DISABLE_POLICY
        // set default non root profile
        bool old_umount = default_uid_policy_umount();
        memcpy(&default_non_root_profile, &profile->nrp_config.profile, sizeof(default_non_root_profile));
        changed = old_umount != default_uid_policy_umount();
#endif
    } else if (unlikely(!strcmp(profile->key, "#"))) {
#ifndef CONFIG_KSU_DISABLE_POLICY
        // set default root profile
        // TODO: Do we really need this?
        memcpy(&default_root_profile, &profile->rp_config.profile, sizeof(default_root_profile));
#endif
    } else if (profile->current_uid <= BITMAP_UID_MAX) {
        if (profile->allow_su)
            allow_list_bitmap[profile->current_uid / BITS_PER_BYTE] |=
                1 << (profile->current_uid % BITS_PER_BYTE);
        else
            allow_list_bitmap[profile->current_uid / BITS_PER_BYTE] &=
                ~(1 << (profile->current_uid % BITS_PER_BYTE));
    } else {
        if (profile->allow_su) {
            add_uid_to_arr(profile->current_uid);
        } else {
            remove_uid_from_arr(profile->current_uid);
        }
    }

    if (changed)
        ksu_uid_policy_changed();

out_unlock:
    mutex_unlock(&ksu_uid_policy_mutex);
    if (changed)
        ksu_uid_policy_notify();
    return result;
}

static void migrate_profile(u32 version, struct app_profile *profile)
{
    char *domain;
    static const size_t domain_len = sizeof(profile->rp_config.profile.selinux_domain);

    switch (version) {
    case 2:
        if (profile->allow_su) {
            domain = profile->rp_config.profile.selinux_domain;
            if (strncmp(domain, "u:r:su:s0", domain_len) == 0) {
                strscpy(domain, KSU_DEFAULT_SELINUX_DOMAIN, domain_len);
                /* 手动填充剩余字节为 0 */
                size_t len = strlen(KSU_DEFAULT_SELINUX_DOMAIN);
                if (len < domain_len)
                    memset(domain + len, 0, domain_len - len);
                pr_info("migrated domain of profile: %s\n", profile->key);
            }
        }
        // no fallthrough here temporarily
    case 3:
        if (profile->allow_su) {
            profile->rp_config.profile.flags = FLAG_KSU_NO_NEW_PRIVS;
        }
        break;
    }

    profile->version = KSU_APP_PROFILE_VER;
}

bool __ksu_is_allow_uid(uid_t uid)
{
	int i;

	if (forbid_system_uid(uid)) {
		// do not bother going through the list if it's system
		return false;
	}

	if (unlikely(is_uid_manager(uid))) {
		// manager is always allowed!
		return true;
	}

	if (likely(uid <= BITMAP_UID_MAX)) {
		return !!(allow_list_bitmap[uid / BITS_PER_BYTE] &
				(1 << (uid % BITS_PER_BYTE)));
	} else {
		unsigned long flags;
		bool allowed = false;

		spin_lock_irqsave(&allow_list_arr_lock, flags);
		for (i = 0; i < allow_list_pointer; i++) {
			if (allow_list_arr[i] == (int)uid) {
				allowed = true;
				break;
			}
		}
		spin_unlock_irqrestore(&allow_list_arr_lock, flags);
		return allowed;
	}

	return false;
}

bool ksu_is_uid_granted_root(uid_t uid)
{
	if (unlikely(uid == 0)) {
		// already root, but only allow our domain.
		return is_ksu_domain();
	}
	return __ksu_is_allow_uid(uid);
}

bool __ksu_is_allow_uid_for_current(uid_t uid)
{
    if (unlikely(uid == SHELL_UID) && !ksu_shell_su_allowed_for_current()) {
        return false;
    }
    return ksu_is_uid_granted_root(uid);
}

bool ksu_uid_should_umount(uid_t uid)
{
#ifndef CONFIG_KSU_DISABLE_POLICY
    struct app_profile profile = { .current_uid = uid };
#endif
    if (unlikely(is_uid_manager(uid))) {
        // we should not umount on manager!
        return false;
    }
    if (unlikely(uid == WEBVIEW_ZYGOTE_UID)) {
        // we should not umount for webview zygote
        return false;
    }
#ifdef CONFIG_KSU_DISABLE_POLICY
    return !__ksu_is_allow_uid(uid);
#else
    bool found = ksu_get_app_profile(&profile);
    if (!found) {
        // no app profile found, it must be non root app
        return default_non_root_profile.umount_modules;
    }
    if (profile.allow_su) {
        // if found and it is granted to su, we shouldn't umount for it
        return false;
    } else {
        // found an app profile
        if (profile.nrp_config.use_default) {
            return default_non_root_profile.umount_modules;
        } else {
            return profile.nrp_config.profile.umount_modules;
        }
    }
#endif
}

int ksu_get_uid_policy_snapshot(struct ksu_get_uid_policy_snapshot_cmd *cmd, struct ksu_uid_policy *entries)
{
    struct perm_data *p;
    u32 count = 0;

    mutex_lock(&ksu_uid_policy_mutex);
    list_for_each_entry (p, &allow_list, list) {
        uid_t uid = p->profile.current_uid;

        if (uid == KSU_APP_PROFILE_PRESERVE_UID ||
            !strcmp(p->profile.key, "$") || !strcmp(p->profile.key, "#"))
            continue;
        if (count < cmd->capacity) {
            entries[count] = (struct ksu_uid_policy){
                .uid = uid,
                .allow_su = uid_policy_allow_su(uid, &p->profile),
                .umount_modules = uid_policy_should_umount(uid, &p->profile),
            };
        }
        count++;
    }
    cmd->generation = ksu_uid_policy_generation();
    cmd->count = count;
    cmd->manager_appid = ksu_get_manager_appid();
    cmd->default_umount_modules = default_uid_policy_umount();
    mutex_unlock(&ksu_uid_policy_mutex);

    return count > cmd->capacity ? -ENOSPC : 0;
}

void ksu_get_root_profile(uid_t uid, struct root_profile *profile)
{
#ifdef CONFIG_KSU_DISABLE_POLICY
    (void)uid;
    memcpy(profile, &default_root_profile, sizeof(*profile));
    return;
#else
    struct perm_data *p = NULL;

    if (is_uid_manager(uid)) {
        goto use_default;
    }

    if (!__ksu_is_allow_uid(uid)) {
        goto use_default;
    }

    rcu_read_lock();
    list_for_each_entry_rcu (p, &allow_list, list) {
        if (uid == p->profile.current_uid && p->profile.allow_su) {
            if (!p->profile.rp_config.use_default) {
                memcpy(profile, &p->profile.rp_config.profile,
                       sizeof(*profile));
                rcu_read_unlock();
                return;
            }
        }
    }
    rcu_read_unlock();

use_default:
    // use default profile
    memcpy(profile, &default_root_profile, sizeof(*profile));
#endif
}

bool ksu_get_allow_list(int *array, u16 length, u16 *out_length, u16 *out_total,
                        bool allow)
{
    struct perm_data *p = NULL;
    u16 i = 0, j = 0;
    rcu_read_lock();
    list_for_each_entry_rcu (p, &allow_list, list) {
        // pr_info("get_allow_list uid: %d allow: %d\n", p->uid, p->allow);
        if (p->profile.allow_su == allow &&
            !is_uid_manager(p->profile.current_uid)) {
            if (j < length) {
                array[j++] = p->profile.current_uid;
            }
            ++i;
        }
    }
    rcu_read_unlock();
    if (out_length) {
        *out_length = j;
    }
    if (out_total) {
        *out_total = i;
    }

	return true;
}

static struct work_struct ksu_save_allow_list_work;

static void do_persistent_allow_list(struct work_struct *work)
{
    u32 magic = FILE_MAGIC;
    u32 version = FILE_FORMAT_VERSION;
    struct perm_data *p = NULL;
    loff_t off = 0;

    const struct cred *saved = override_creds(ksu_cred);
    struct file *fp =
        ksu_filp_open_compat(KERNEL_SU_ALLOWLIST, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (IS_ERR(fp)) {
        pr_err("save_allow_list create file failed: %ld\n", PTR_ERR(fp));
        goto out;
    }

	// store magic and version
	if (ksu_kernel_write_compat(fp, &magic, sizeof(magic), &off) != sizeof(magic)) {
		pr_err("save_allow_list write magic failed.\n");
		goto close_file;
	}

	if (ksu_kernel_write_compat(fp, &version, sizeof(version), &off) != sizeof(version)) {
		pr_err("save_allow_list write version failed.\n");
		goto close_file;
	}

    mutex_lock(&ksu_uid_policy_mutex);
    list_for_each_entry (p, &allow_list, list) {
        pr_info("save allow list, name: %s uid :%d, allow: %d\n",
                p->profile.key, p->profile.current_uid, p->profile.allow_su);

        ksu_kernel_write_compat(fp, &p->profile, sizeof(p->profile), &off);
    }
    mutex_unlock(&ksu_uid_policy_mutex);

close_file:
    filp_close(fp, 0);
out:
    revert_creds(saved);
}

void ksu_persistent_allow_list(void)
{
    schedule_work(&ksu_save_allow_list_work);
}

void ksu_load_allow_list()
{
#ifdef CONFIG_KSU_DISABLE_POLICY
	pr_info("allowlist load skipped because policy is disabled\n");
	return;
#endif
	loff_t off = 0;
	ssize_t ret = 0;
	struct file *fp = NULL;
	u32 magic;
	u32 version;
    size_t app_profile_size;

#ifdef CONFIG_KSU_DEBUG
	// always allow adb shell by default
	ksu_grant_root_to_shell();
#endif

	// load allowlist now!
	fp = ksu_filp_open_compat(KERNEL_SU_ALLOWLIST, O_RDONLY, 0);
	if (IS_ERR(fp)) {
		pr_err("load_allow_list open file failed: %ld\n", PTR_ERR(fp));
		return;
	}

	// verify magic
	if (ksu_kernel_read_compat(fp, &magic, sizeof(magic), &off) != sizeof(magic) ||
	    magic != FILE_MAGIC) {
		pr_err("allowlist file invalid: %d!\n", magic);
		goto exit;
	}

	if (ksu_kernel_read_compat(fp, &version, sizeof(version), &off) != sizeof(version)) {
		pr_err("allowlist read version: %d failed\n", version);
		goto exit;
	}

    if (version < 2 || version > KSU_APP_PROFILE_VER) {
		pr_err("invalid allowlist version: %d\n", version);
		goto exit;
	}

	pr_info("allowlist version: %d\n", version);


	static const size_t kAppProfileSizePreV4 = 776;
	app_profile_size = version < KSU_APP_PROFILE_VER ? kAppProfileSizePreV4 : sizeof(struct app_profile);

	while (true) {
		struct app_profile profile;
		memset(&profile, 0, sizeof(profile));

		ret = ksu_kernel_read_compat(fp, &profile, app_profile_size, &off);

		if (ret != app_profile_size) {
			if (ret != 0)
				pr_info("load_allow_list read err: %zd\n", ret);
			break;
		}

        migrate_profile(version, &profile);

        pr_info("load_allow_uid, name: %s, uid: %d, allow: %d\n", profile.key,
                profile.current_uid, profile.allow_su);
        ksu_set_app_profile(&profile);
    }

	ksu_show_allow_list();
	filp_close(fp, 0);
	if (version < KSU_APP_PROFILE_VER)
		ksu_persistent_allow_list();
	return;

exit:
	ksu_show_allow_list();
	filp_close(fp, 0);
}

void ksu_prune_allowlist(bool (*is_uid_valid)(uid_t, char *, void *),
				void *data)
{
	struct perm_data *np = NULL;
	struct perm_data *n = NULL;

    if (!ksu_boot_completed) {
        pr_info("boot not completed, skip prune\n");
        return;
    }

    bool modified = false;
    mutex_lock(&ksu_uid_policy_mutex);
    list_for_each_entry_safe (np, n, &allow_list, list) {
        uid_t uid = np->profile.current_uid;
        char *package = np->profile.key;
        // we use this uid for special cases, don't prune it!
        bool is_preserved_uid = uid == KSU_APP_PROFILE_PRESERVE_UID;
        if (!is_preserved_uid && !is_uid_valid(uid, package, data)) {
            modified = true;
            pr_info("prune uid: %d, package: %s\n", uid, package);
            list_del_rcu(&np->list);
            kfree_rcu(np, rcu);
            if (likely(uid <= BITMAP_UID_MAX)) {
                allow_list_bitmap[uid / BITS_PER_BYTE] &=
                    ~(1 << (uid % BITS_PER_BYTE));
            }
            remove_uid_from_arr(uid);
        }
    }
    if (modified)
        ksu_uid_policy_changed();
    mutex_unlock(&ksu_uid_policy_mutex);

    if (modified) {
        ksu_uid_policy_notify();
        smp_mb();
        ksu_persistent_allow_list();
    }
}

void __init ksu_allowlist_init(void)
{
	int i;

	BUILD_BUG_ON(sizeof(allow_list_bitmap) != PAGE_SIZE);
	BUILD_BUG_ON(sizeof(allow_list_arr) != PAGE_SIZE);

	for (i = 0; i < ARRAY_SIZE(allow_list_arr); i++)
		allow_list_arr[i] = -1;

	INIT_LIST_HEAD(&allow_list);

    INIT_WORK(&ksu_save_allow_list_work, do_persistent_allow_list);

	init_default_profiles();
}

void __exit ksu_allowlist_exit(void)
{
	struct perm_data *np = NULL;
	struct perm_data *n = NULL;

    cancel_work_sync(&ksu_save_allow_list_work);

	// free allowlist
	mutex_lock(&ksu_uid_policy_mutex);
	list_for_each_entry_safe (np, n, &allow_list, list) {
		list_del(&np->list);
		kfree(np);
	}
	mutex_unlock(&ksu_uid_policy_mutex);
}
