#include "linux/rcupdate.h"
#include "security.h"
#include <linux/uaccess.h>
#include <linux/types.h>
#include <linux/version.h>
#include <linux/lockdep.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/sched.h>
#include <linux/mutex.h>
#include <linux/stop_machine.h>

#include "uapi/selinux.h"
#include "klog.h" // IWYU pragma: keep
#include "selinux.h"
#include "sepolicy.h"
#include "ss/services.h"
#include "linux/lsm_audit.h" // IWYU pragma: keep
#include "xfrm.h"
#include "compat/kernel_compat.h"
#include "feature/selinux_hide.h"

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)
#define SELINUX_POLICY_INSTEAD_SELINUX_SS
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0) || defined(KSU_COMPAT_HAS_SELINUX_POLICY_STRUCT)
struct selinux_policy *backup_sepolicy = NULL;
#else
struct policydb *backup_policydb = NULL;
struct sidtab *backup_sidtab = NULL;
#endif

extern int policydb_load_isids(struct policydb *p, struct sidtab *s);

#define ALL NULL

static struct policydb *get_policydb(void);

static void ksu_save_backup_policydb(void)
{
	int len = 0;
	struct policydb *policydb_ptr;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0) || defined(KSU_COMPAT_HAS_SELINUX_POLICY_STRUCT)
	if (backup_sepolicy)
		return;
	struct selinux_policy *old_pol = selinux_state.policy;
	backup_sepolicy = ksu_dup_sepolicy(rcu_dereference_protected(old_pol, lockdep_is_held(&selinux_state.policy_mutex)));
	if (backup_sepolicy) {
		backup_sepolicy->sidtab = kzalloc(sizeof(*backup_sepolicy->sidtab), GFP_KERNEL);
		if (backup_sepolicy->sidtab) {
			policydb_load_isids(&backup_sepolicy->policydb, backup_sepolicy->sidtab);
		}
	}
#else
	if (backup_policydb) {
		pr_info("backup_policydb already exists\n");
		return;
	}

	policydb_ptr = get_policydb();
	if (!policydb_ptr)
		return;

	backup_policydb = kzalloc(sizeof(*backup_policydb), GFP_KERNEL);
	if (!backup_policydb) {
		pr_err("failed to alloc backup_policydb\n");
		return;
	}

	len = ksu_dup_policydb(policydb_ptr, backup_policydb);
	pr_info("len of ksu_dup_policydb (backup_db) output: %d\n", len);
	if (len < 0) {
		pr_err("failed to dup backup policydb: %d\n", len);
		kfree(backup_policydb);
		backup_policydb = NULL;
		backup_sidtab = NULL;
		return;
	}

	backup_sidtab = kzalloc(sizeof(*backup_sidtab), GFP_KERNEL);
	if (!backup_sidtab) {
		pr_err("failed to alloc backup sidtab\n");
		ksu_destroy_policydb(backup_policydb);
		kfree(backup_policydb);
		backup_policydb = NULL;
		return;
	}

	sidtab_init(backup_sidtab);
	int ret = policydb_load_isids(backup_policydb, backup_sidtab);
	if (ret) {
		pr_err("failed to load isids for backup sepolicy: %d!\n", ret);
		kfree(backup_sidtab);
		ksu_destroy_policydb(backup_policydb);
		kfree(backup_policydb);
		backup_policydb = NULL;
		backup_sidtab = NULL;
		return;
	}

	pr_info("backup sepolicy success!\n");
#endif
}

static struct policydb *get_policydb(void)
{
    struct policydb *db;
#ifdef KSU_COMPAT_USE_SELINUX_STATE
#ifdef SELINUX_POLICY_INSTEAD_SELINUX_SS
    struct selinux_policy *policy = selinux_state.policy;
    db = &policy->policydb;
#else
    struct selinux_ss *ss = selinux_state.ss;
    db = &ss->policydb;
#endif
#else
    db = &policydb;
#endif
    return db;
}

#if ((!defined(KSU_COMPAT_USE_SELINUX_STATE)) || \
	LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0))
extern int avc_ss_reset(u32 seqno);
#else
extern int avc_ss_reset(struct selinux_avc *avc, u32 seqno);
#endif
// reset avc cache table, otherwise the new rules will not take effect if already denied
static void reset_avc_cache(void)
{
#if ((!defined(KSU_COMPAT_USE_SELINUX_STATE)) || \
	LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0))
    avc_ss_reset(0);
    selnl_notify_policyload(0);
    selinux_status_update_policyload(0);
#else
    struct selinux_avc *avc = selinux_state.avc;
    avc_ss_reset(avc, 0);
    selnl_notify_policyload(0);
    selinux_status_update_policyload(&selinux_state, 0);
#endif
    selinux_xfrm_notify_policyload();
}

#ifndef SELINUX_POLICY_INSTEAD_SELINUX_SS

// rwlock
#if defined(KSU_COMPAT_USE_SELINUX_STATE)
static inline rwlock_t *ksu_get_policy_rwlock(void) { return &selinux_state.ss->policy_rwlock; }
#elif defined(KSU_COMPAT_HAS_EXPORTED_POLICY_RWLOCK)
static inline rwlock_t *ksu_get_policy_rwlock(void) { extern rwlock_t policy_rwlock; return &policy_rwlock; }
#else
static inline rwlock_t *ksu_get_policy_rwlock(void) { return NULL; }
#endif

struct policydb_swap_args {
	struct policydb *live_db;
	struct policydb *new_db;
	struct policydb old_db;
};

static int swap_policydb_fn(void *ptr)
{
	struct policydb_swap_args *args = (struct policydb_swap_args *)ptr;

	memcpy(&args->old_db, args->live_db, sizeof(*args->live_db));
	memcpy(args->live_db, args->new_db, sizeof(*args->live_db));
	return 0;
}

/*
 * Publish a mutated policydb clone under policy_rwlock (or stop_machine) so
 * GFP_KERNEL/cond_resched rule builders never execute in atomic context.
 * Caller holds the policy writer mutex; consumes new_db on success.
 */
static int ksu_publish_policydb(struct policydb *live_db, struct policydb *new_db,
				const char *tag)
{
	struct policydb_swap_args *swap_args;
	rwlock_t *lock;
	int ret = 0;

	lockdep_assert_held(&selinux_policy_mutex);
	swap_args = kzalloc(sizeof(*swap_args), GFP_KERNEL);
	if (!swap_args)
		return -ENOMEM;

	/* Measure len unlocked because ksu_policydb_fixup_len uses vmalloc. */
	ksu_policydb_fixup_len(new_db, tag);

	swap_args->live_db = live_db;
	swap_args->new_db = new_db;
	lock = ksu_get_policy_rwlock();
	if (lock) {
		write_lock_irq(lock);
		swap_policydb_fn(swap_args);
		write_unlock_irq(lock);
	} else {
		ret = stop_machine(swap_policydb_fn, swap_args, NULL);
		if (ret) {
			kfree(swap_args);
			return ret;
		}
	}

	ksu_destroy_policydb(&swap_args->old_db);
	kfree(swap_args);
	kfree(new_db);

	smp_mb();
	reset_avc_cache();
	return 0;
}

#endif // #ifndef SELINUX_POLICY_INSTEAD_SELINUX_SS

static int apply_kernelsu_rules_fn(void *ptr)
{
	struct policydb *db = (struct policydb *)ptr;

    ksu_type(db, KERNEL_SU_DOMAIN, "domain");
    ksu_permissive(db, KERNEL_SU_DOMAIN);
    ksu_typeattribute(db, KERNEL_SU_DOMAIN, "mlstrustedsubject");
    ksu_typeattribute(db, KERNEL_SU_DOMAIN, "netdomain");
    ksu_typeattribute(db, KERNEL_SU_DOMAIN, "bluetoothdomain");

    // Create unconstrained file type
    ksu_type(db, KERNEL_SU_FILE, "file_type");
    ksu_typeattribute(db, KERNEL_SU_FILE, "mlstrustedobject");
    ksu_allow(db, "domain", KERNEL_SU_FILE, ALL, ALL);

    // allow all!
    ksu_allow(db, KERNEL_SU_DOMAIN, ALL, ALL, ALL);

    // allow us do any ioctl
    if (db->policyvers >= POLICYDB_VERSION_XPERMS_IOCTL) {
        ksu_allowxperm(db, KERNEL_SU_DOMAIN, ALL, "blk_file", ALL);
        ksu_allowxperm(db, KERNEL_SU_DOMAIN, ALL, "fifo_file", ALL);
        ksu_allowxperm(db, KERNEL_SU_DOMAIN, ALL, "chr_file", ALL);
        ksu_allowxperm(db, KERNEL_SU_DOMAIN, ALL, "file", ALL);
    }

    // we need to save allowlist in /data/adb/ksu
    ksu_allow(db, "kernel", "adb_data_file", "dir", ALL);
    ksu_allow(db, "kernel", "adb_data_file", "file", ALL);
    // we need to search /data/app
    ksu_allow(db, "kernel", "apk_data_file", "file", "open");
    ksu_allow(db, "kernel", "apk_data_file", "dir", "open");
    ksu_allow(db, "kernel", "apk_data_file", "dir", "read");
    ksu_allow(db, "kernel", "apk_data_file", "dir", "search");
    // we may need to do mount on shell
    ksu_allow(db, "kernel", "shell_data_file", "file", ALL);
    // we need to read /data/system/packages.list
    ksu_allow(db, "kernel", "kernel", "capability", "dac_override");
    // Android 10+:
    // http://aospxref.com/android-12.0.0_r3/xref/system/sepolicy/private/file_contexts#512
    ksu_allow(db, "kernel", "packages_list_file", "file", ALL);
    // Kernel 4.4
    ksu_allow(db, "kernel", "packages_list_file", "dir", ALL);
    // Android 9-:
    // http://aospxref.com/android-9.0.0_r61/xref/system/sepolicy/private/file_contexts#360
    ksu_allow(db, "kernel", "system_data_file", "file", ALL);
    ksu_allow(db, "kernel", "system_data_file", "dir", ALL);
    // our ksud triggered by init
    ksu_allow(db, "init", "adb_data_file", "file", ALL);
    ksu_allow(db, "init", "adb_data_file", "dir", ALL); // #1289
    ksu_allow(db, "init", KERNEL_SU_DOMAIN, ALL, ALL);
    // we need to umount modules in zygote
    ksu_allow(db, "zygote", "adb_data_file", "dir", "search");
#ifdef CONFIG_KSU_SUSFS
    ksu_allow(db, "zygote", "labeledfs", "filesystem", "unmount");
    /* Do NOT call susfs_set_*_sid() here: it triggers a deadlocking */
    /* read_lock(&policy_rwlock) while write_lock is held by caller! */
#endif

    // copied from Magisk rules
    // suRights
    ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "dir", "search");
    ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "dir", "read");
    ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "file", "open");
    ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "file", "read");
    ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "process", "getattr");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "process", "sigchld");

    // allowLog
    ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "dir", "search");
    ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "file", "read");
    ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "file", "open");
    ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "file", "getattr");

    // dumpsys, send fd
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fd", "use");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fifo_file", "write");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fifo_file", "read");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fifo_file", "open");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fifo_file", "getattr");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "read");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "write");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "connectto");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "getopt");
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "getattr");

    // bootctl
    ksu_allow(db, "hwservicemanager", KERNEL_SU_DOMAIN, "dir", "search");
    ksu_allow(db, "hwservicemanager", KERNEL_SU_DOMAIN, "file", "read");
    ksu_allow(db, "hwservicemanager", KERNEL_SU_DOMAIN, "file", "open");
    ksu_allow(db, "hwservicemanager", KERNEL_SU_DOMAIN, "process", "getattr");

    // For mounting loop devices, mirrors, tmpfs
    ksu_allow(db, "kernel", ALL, "file", "read");
    ksu_allow(db, "kernel", ALL, "file", "write");

    // Allow all binder transactions
    ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "binder", ALL);

    // Allow system server kill su process
    ksu_allow(db, "system_server", KERNEL_SU_DOMAIN, "process", "getpgid");
    ksu_allow(db, "system_server", KERNEL_SU_DOMAIN, "process", "sigkill");

    return 0;
}

void apply_kernelsu_rules()
{
	struct policydb *db;

	if (!getenforce()) {
		pr_info("SELinux permissive or disabled, apply rules!\n");
	}

#ifndef SELINUX_POLICY_INSTEAD_SELINUX_SS
	mutex_lock(&selinux_policy_mutex);
#endif
	ksu_save_backup_policydb();
	ksu_selinux_hide_setup_default();

#ifdef SELINUX_POLICY_INSTEAD_SELINUX_SS
	struct selinux_policy *pol, *old_pol = selinux_state.policy;
	mutex_lock(&selinux_state.policy_mutex);
	pol = ksu_dup_sepolicy(rcu_dereference_protected(old_pol, lockdep_is_held(&selinux_state.policy_mutex)));
	if (!pol) {
		pr_err("failed to dup selinux_policy\n");
		goto out_unlock;
	}
	db = &pol->policydb;

	apply_kernelsu_rules_fn((void *)db);

	// Return value ignored: the policy is published either way.
	ksu_policydb_fixup_len(db, "apply_kernelsu_rules");
	rcu_assign_pointer(selinux_state.policy, pol);
	synchronize_rcu();
	ksu_destroy_sepolicy(old_pol);

	reset_avc_cache();
out_unlock:
	mutex_unlock(&selinux_state.policy_mutex);
#else
	struct policydb *new_db;
	int ret;

	db = get_policydb();
	if (!db) {
		pr_err("apply_kernelsu_rules: policydb unavailable\n");
		goto out_unlock;
	}

	new_db = kzalloc(sizeof(*new_db), GFP_KERNEL);
	if (!new_db)
		goto out_unlock;

	ret = ksu_dup_policydb(db, new_db);
	if (ret < 0) {
		pr_err("apply_kernelsu_rules: dup policydb failed: %d\n", ret);
		kfree(new_db);
		goto out_unlock;
	}

	apply_kernelsu_rules_fn((void *)new_db);

	ret = ksu_publish_policydb(db, new_db, "apply_kernelsu_rules");
	if (ret) {
		pr_err("apply_kernelsu_rules: publish policydb failed: %d\n", ret);
		ksu_destroy_policydb(new_db);
		kfree(new_db);
	}

out_unlock:
	mutex_unlock(&selinux_policy_mutex);
#endif
}

#define KSU_SEPOLICY_MAX_BATCH_SIZE (8U * 1024U * 1024U)
#define KSU_SEPOLICY_MAX_ARGS 5

struct sepol_data {
    u32 cmd;
    u32 subcmd;
};

struct sepol_batch_cursor {
    const u8 *cur;
    const u8 *end;
};

static size_t sepol_remaining(const struct sepol_batch_cursor *cursor)
{
    return (size_t)(cursor->end - cursor->cur);
}

static int sepol_read_cmd_header(struct sepol_batch_cursor *cursor,
                                 struct sepol_data *header)
{
    if (sepol_remaining(cursor) < sizeof(*header)) {
        return -EINVAL;
    }

    memcpy(header, cursor->cur, sizeof(*header));
    cursor->cur += sizeof(*header);

    return 0;
}

static int sepol_read_string(struct sepol_batch_cursor *cursor,
                             const char **out)
{
    u32 len;
    const char *str;

    if (sepol_remaining(cursor) < sizeof(len)) {
        return -EINVAL;
    }

    memcpy(&len, cursor->cur, sizeof(len));
    cursor->cur += sizeof(len);

    if (len >= sepol_remaining(cursor)) {
        return -EINVAL;
    }

    str = (const char *)cursor->cur;
    if (memchr(str, '\0', len) != NULL || str[len] != '\0') {
        return -EINVAL;
    }

    cursor->cur += len + 1;
    if (len == 0) {
        *out = ALL;
        return 0;
    }

    *out = str;
    return 0;
}

static int sepol_require_not_all(const char *value, const char *name)
{
    if (value != ALL) {
        return 0;
    }

    pr_err("sepol: %s cannot be ALL.\n", name);
    return -EINVAL;
}

static int sepol_expected_argc(u32 cmd)
{
    switch (cmd) {
    case KSU_SEPOLICY_CMD_NORMAL_PERM:
        return 4;
    case KSU_SEPOLICY_CMD_XPERM:
        return 5;
    case KSU_SEPOLICY_CMD_TYPE_STATE:
        return 1;
    case KSU_SEPOLICY_CMD_TYPE:
    case KSU_SEPOLICY_CMD_TYPE_ATTR:
        return 2;
    case KSU_SEPOLICY_CMD_ATTR:
        return 1;
    case KSU_SEPOLICY_CMD_TYPE_TRANSITION:
        return 5;
    case KSU_SEPOLICY_CMD_TYPE_CHANGE:
        return 4;
    case KSU_SEPOLICY_CMD_GENFSCON:
        return 3;
    default:
        return -EINVAL;
    }
}

static int apply_one_sepolicy_cmd(struct policydb *db,
                                  const struct sepol_data *header,
                                  const char **args)
{
    bool success = false;
    int ret;

    switch (header->cmd) {
    case KSU_SEPOLICY_CMD_NORMAL_PERM:
        if (header->subcmd == KSU_SEPOLICY_SUBCMD_NORMAL_PERM_ALLOW) {
            success = ksu_allow(db, args[0], args[1], args[2], args[3]);
        } else if (header->subcmd == KSU_SEPOLICY_SUBCMD_NORMAL_PERM_DENY) {
            success = ksu_deny(db, args[0], args[1], args[2], args[3]);
        } else if (header->subcmd == KSU_SEPOLICY_SUBCMD_NORMAL_PERM_AUDITALLOW) {
            success = ksu_auditallow(db, args[0], args[1], args[2], args[3]);
        } else if (header->subcmd == KSU_SEPOLICY_SUBCMD_NORMAL_PERM_DONTAUDIT) {
            success = ksu_dontaudit(db, args[0], args[1], args[2], args[3]);
        } else {
            pr_err("sepol: unknown subcmd: %d\n", header->subcmd);
        }
        return success ? 0 : -EINVAL;

    case KSU_SEPOLICY_CMD_XPERM:
        ret = sepol_require_not_all(args[3], "operation");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[4], "perm_set");
        if (ret < 0) {
            return ret;
        }

        if (header->subcmd == KSU_SEPOLICY_SUBCMD_XPERM_ALLOW) {
            success = ksu_allowxperm(db, args[0], args[1], args[2], args[4]);
        } else if (header->subcmd == KSU_SEPOLICY_SUBCMD_XPERM_AUDITALLOW) {
            success =
                ksu_auditallowxperm(db, args[0], args[1], args[2], args[4]);
        } else if (header->subcmd == KSU_SEPOLICY_SUBCMD_XPERM_DONTAUDIT) {
            success =
                ksu_dontauditxperm(db, args[0], args[1], args[2], args[4]);
        } else {
            pr_err("sepol: unknown subcmd: %d\n", header->subcmd);
        }
        return success ? 0 : -EINVAL;

    case KSU_SEPOLICY_CMD_TYPE_STATE:
        ret = sepol_require_not_all(args[0], "type");
        if (ret < 0) {
            return ret;
        }

        if (header->subcmd == KSU_SEPOLICY_SUBCMD_TYPE_STATE_PERMISSIVE) {
            success = ksu_permissive(db, args[0]);
        } else if (header->subcmd == KSU_SEPOLICY_SUBCMD_TYPE_STATE_ENFORCE) {
            success = ksu_enforce(db, args[0]);
        } else {
            pr_err("sepol: unknown subcmd: %d\n", header->subcmd);
        }
        return success ? 0 : -EINVAL;

    case KSU_SEPOLICY_CMD_TYPE:
    case KSU_SEPOLICY_CMD_TYPE_ATTR:
        ret = sepol_require_not_all(args[0], "type");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[1], "attribute");
        if (ret < 0) {
            return ret;
        }

        if (header->cmd == KSU_SEPOLICY_CMD_TYPE) {
            success = ksu_type(db, args[0], args[1]);
        } else {
            success = ksu_typeattribute(db, args[0], args[1]);
        }
        if (!success) {
            pr_err("sepol: %d failed.\n", header->cmd);
            return -EINVAL;
        }
        return 0;

    case KSU_SEPOLICY_CMD_ATTR:
        ret = sepol_require_not_all(args[0], "attribute");
        if (ret < 0) {
            return ret;
        }

        if (!ksu_attribute(db, args[0])) {
            pr_err("sepol: %d failed.\n", header->cmd);
            return -EINVAL;
        }
        return 0;

    case KSU_SEPOLICY_CMD_TYPE_TRANSITION: {
        const char *object = ALL;

        ret = sepol_require_not_all(args[0], "src");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[1], "tgt");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[2], "cls");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[3], "default_type");
        if (ret < 0) {
            return ret;
        }

        object = args[4];

        success =
            ksu_type_transition(db, args[0], args[1], args[2], args[3], object);
        return success ? 0 : -EINVAL;
    }

    case KSU_SEPOLICY_CMD_TYPE_CHANGE:
        ret = sepol_require_not_all(args[0], "src");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[1], "tgt");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[2], "cls");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[3], "default_type");
        if (ret < 0) {
            return ret;
        }

        if (header->subcmd == KSU_SEPOLICY_SUBCMD_TYPE_CHANGE_CHANGE) {
            success = ksu_type_change(db, args[0], args[1], args[2], args[3]);
        } else if (header->subcmd == KSU_SEPOLICY_SUBCMD_TYPE_CHANGE_MEMBER) {
            success = ksu_type_member(db, args[0], args[1], args[2], args[3]);
        } else {
            pr_err("sepol: unknown subcmd: %d\n", header->subcmd);
        }
        return success ? 0 : -EINVAL;

    case KSU_SEPOLICY_CMD_GENFSCON:
        ret = sepol_require_not_all(args[0], "name");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[1], "path");
        if (ret < 0) {
            return ret;
        }
        ret = sepol_require_not_all(args[2], "context");
        if (ret < 0) {
            return ret;
        }

        if (!ksu_genfscon(db, args[0], args[1], args[2])) {
            pr_err("sepol: %d failed.\n", header->cmd);
            return -EINVAL;
        }
        return 0;

    default:
        pr_err("sepol: unknown cmd: %d\n", header->cmd);
        return -EINVAL;
    }
}

#ifdef SELINUX_POLICY_INSTEAD_SELINUX_SS
int handle_sepolicy(void __user *user_data, u64 data_len)
{
	struct selinux_policy *pol, *old_pol;
	struct policydb *db;
	struct sepol_batch_cursor cursor;
	u8 *payload;
	int ret;
	int success_cmd_count;
	u32 cmd_index;

	if (!user_data || !data_len) {
		return -EINVAL;
	}

	if (data_len > KSU_SEPOLICY_MAX_BATCH_SIZE) {
		return -E2BIG;
	}

	payload = kvmalloc((size_t)data_len, GFP_KERNEL);
	if (!payload) {
		return -ENOMEM;
	}

	if (copy_from_user(payload, user_data, (size_t)data_len)) {
		ret = -EFAULT;
		goto out_free;
	}

	if (!getenforce()) {
		pr_info("SELinux permissive or disabled when handle policy!\n");
	}

	mutex_lock(&selinux_state.policy_mutex);

	old_pol = selinux_state.policy;
	pol = ksu_dup_sepolicy(rcu_dereference_protected(
		old_pol, lockdep_is_held(&selinux_state.policy_mutex)));
	if (!pol) {
		ret = -ENOMEM;
		goto out_unlock;
	}
	db = &pol->policydb;

	cursor.cur = payload;
	cursor.end = payload + (size_t)data_len;

	ret = 0;
	success_cmd_count = 0;
	cmd_index = 0;
	while (cursor.cur < cursor.end) {
		struct sepol_data header;
		const char *args[KSU_SEPOLICY_MAX_ARGS] = { 0 };
		int expected_argc;
		u32 arg_index;

		ret = sepol_read_cmd_header(&cursor, &header);
		if (ret < 0) {
			pr_err("sepol: failed to read cmd header #%u.\n", cmd_index);
			goto out_drop_new_policy;
		}

		expected_argc = sepol_expected_argc(header.cmd);
		if (expected_argc < 0 || expected_argc > KSU_SEPOLICY_MAX_ARGS) {
			ret = -EINVAL;
			pr_err("sepol: invalid cmd header #%u.\n", cmd_index);
			goto out_drop_new_policy;
		}

		for (arg_index = 0; arg_index < (u32)expected_argc; arg_index++) {
			ret = sepol_read_string(&cursor, &args[arg_index]);
			if (ret < 0) {
				pr_err("sepol: failed to read cmd #%u arg #%u.\n", cmd_index, arg_index);
				goto out_drop_new_policy;
			}
		}

		ret = apply_one_sepolicy_cmd(db, &header, args);
		if (ret < 0) {
			pr_err("sepol: cmd #%u failed, cmd=%u subcmd=%u.\n", cmd_index, header.cmd, header.subcmd);
		} else {
			success_cmd_count++;
		}
		cmd_index++;
	}

	// Return value ignored: the policy is published either way.
	ksu_policydb_fixup_len(db, "handle_sepolicy");
	rcu_assign_pointer(selinux_state.policy, pol);
	synchronize_rcu();
	ksu_destroy_sepolicy(old_pol);

	reset_avc_cache();
	ret = success_cmd_count;
	goto out_unlock;

out_drop_new_policy:
	ksu_destroy_sepolicy(pol);
out_unlock:
	mutex_unlock(&selinux_state.policy_mutex);
out_free:
	kvfree(payload);

	return ret;
}
#else

static int apply_sepolicy_batch(struct policydb *db, const u8 *payload,
				u64 data_len, int *out_success_count)
{
	struct sepol_batch_cursor cursor;
	int ret = 0;
	u32 cmd_index = 0;
	int success_cmd_count = 0;

	cursor.cur = payload;
	cursor.end = payload + (size_t)data_len;

	while (cursor.cur < cursor.end) {
		struct sepol_data header;
		const char *args[KSU_SEPOLICY_MAX_ARGS] = { 0 };
		int expected_argc;
		u32 arg_index;

		ret = sepol_read_cmd_header(&cursor, &header);
		if (ret < 0) {
			pr_err("sepol: failed to read cmd header #%u.\n", cmd_index);
			return ret;
		}

		expected_argc = sepol_expected_argc(header.cmd);
		if (expected_argc < 0 || expected_argc > KSU_SEPOLICY_MAX_ARGS) {
			pr_err("sepol: invalid cmd header #%u.\n", cmd_index);
			return -EINVAL;
		}

		for (arg_index = 0; arg_index < (u32)expected_argc; arg_index++) {
			ret = sepol_read_string(&cursor, &args[arg_index]);
			if (ret < 0) {
				pr_err("sepol: failed to read cmd #%u arg #%u.\n", cmd_index, arg_index);
				return ret;
			}
		}

		ret = apply_one_sepolicy_cmd(db, &header, args);
		if (ret < 0)
			pr_err("sepol: cmd #%u failed, cmd=%u subcmd=%u.\n", cmd_index, header.cmd, header.subcmd);
		else
			success_cmd_count++;

		cmd_index++;
	}

	*out_success_count = success_cmd_count;
	return 0;
}

int handle_sepolicy(void __user *user_data, u64 data_len)
{
	u8 *payload;
	struct policydb *live_db;
	struct policydb *new_db;
	int ret = 0;
	int success_cmd_count = 0;

	if (!user_data || !data_len)
		return -EINVAL;

	if (data_len > KSU_SEPOLICY_MAX_BATCH_SIZE)
		return -E2BIG;

	payload = kvmalloc((size_t)data_len, GFP_KERNEL);
	if (!payload)
		return -ENOMEM;

	if (copy_from_user(payload, user_data, (size_t)data_len)) {
		ret = -EFAULT;
		goto out_free;
	}

	if (!getenforce()) {
		pr_info("SELinux permissive or disabled when handle policy!\n");
	}

	mutex_lock(&selinux_policy_mutex);
	live_db = get_policydb();
	if (!live_db) {
		ret = -ENODEV;
		goto out_unlock;
	}

	new_db = kzalloc(sizeof(*new_db), GFP_KERNEL);
	if (!new_db) {
		ret = -ENOMEM;
		goto out_unlock;
	}

	ret = ksu_dup_policydb(live_db, new_db);
	if (ret < 0) {
		kfree(new_db);
		goto out_unlock;
	}

	ret = apply_sepolicy_batch(new_db, payload, data_len, &success_cmd_count);
	if (ret) {
		ksu_destroy_policydb(new_db);
		kfree(new_db);
		goto out_unlock;
	}

	ret = ksu_publish_policydb(live_db, new_db, "handle_sepolicy");
	if (ret) {
		ksu_destroy_policydb(new_db);
		kfree(new_db);
		goto out_unlock;
	}

	ret = success_cmd_count;

out_unlock:
	mutex_unlock(&selinux_policy_mutex);
out_free:
	kvfree(payload);

	return ret;
}
#endif // SELINUX_POLICY_INSTEAD_SELINUX_SS
