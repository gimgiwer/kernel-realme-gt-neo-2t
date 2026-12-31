#include <linux/err.h>
#include <linux/fs.h>
#include <linux/list.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/version.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/delay.h>
#include <linux/namei.h>
#include <linux/cred.h>
#include <linux/spinlock.h>

#include "policy/allowlist.h"
#include "policy/uid_policy.h"
#include "apk_sign.h"
#include "klog.h" // IWYU pragma: keep
#include "ksu.h"
#include "manager_identity.h"
#include "throne_tracker.h"
#include "compat/kernel_compat.h"
#include "util.h"

uid_t ksu_manager_appid = KSU_INVALID_APPID;

void ksu_set_manager_appid(uid_t appid)
{
	bool changed;

	mutex_lock(&ksu_uid_policy_mutex);
	changed = ksu_manager_appid != appid;
	if (changed) {
		WRITE_ONCE(ksu_manager_appid, appid);
		ksu_uid_policy_changed();
	}
	mutex_unlock(&ksu_uid_policy_mutex);

	if (changed)
		ksu_uid_policy_notify();
}

bool ksu_is_manager(void)
{
	return is_manager();
}

#define DATA_PATH_LEN 384 // 384 is enough for /data/app/<package>/base.apk

static char cached_manager_apk_path[DATA_PATH_LEN];

#define SYSTEM_PACKAGES_LIST_PATH "/data/system/packages.list"

struct uid_data {
	struct list_head list;
	u32 uid;
	char package[KSU_MAX_PACKAGE_NAME];
};

static void crown_manager(const char *apk, struct list_head *uid_data)
{
	struct list_head *list = (struct list_head *)uid_data;
	struct uid_data *np;
	const char *target_pkg;

#ifdef KSU_MANAGER_PACKAGE
	target_pkg = KSU_MANAGER_PACKAGE;
#else
	char pkg[KSU_MAX_PACKAGE_NAME];
	char dir_path[DATA_PATH_LEN];
	char *last_slash;

	strscpy(dir_path, apk, sizeof(dir_path));
	last_slash = strrchr(dir_path, '/');
	if (last_slash)
		*last_slash = '\0'; // strip /base.apk

	if (get_pkg_from_apk_dir_path(pkg, dir_path) < 0) {
		pr_err("Failed to get package name from apk dir path: %s\n", dir_path);
		return;
	}
	pr_info("manager pkg: %s\n", pkg);
	target_pkg = pkg;
#endif

	list_for_each_entry (np, list, list) {
		if (strncmp(np->package, target_pkg, KSU_MAX_PACKAGE_NAME) == 0) {
			pr_info("Crowning manager: %s(uid=%d)\n", target_pkg, np->uid);
			ksu_set_manager_appid(np->uid);
			break;
		}
	}
}

struct data_path {
	char dirpath[DATA_PATH_LEN];
	int depth;
	struct list_head list;
};

struct my_dir_context {
	struct dir_context ctx;
	struct list_head *data_path_list;
	char *parent_dir;
	void *private_data;
	int depth;
};
// https://docs.kernel.org/filesystems/porting.html
// filldir_t (readdir callbacks) calling conventions have changed. Instead of returning 0 or -E... it returns bool now. false means "no more" (as -E... used to) and true - "keep going" (as 0 in old calling conventions). Rationale: callers never looked at specific -E... values anyway. -> iterate_shared() instances require no changes at all, all filldir_t ones in the tree converted.
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 1, 0)
#define FILLDIR_RETURN_TYPE bool
#define FILLDIR_ACTOR_CONTINUE true
#define FILLDIR_ACTOR_STOP false
#else
#define FILLDIR_RETURN_TYPE int
#define FILLDIR_ACTOR_CONTINUE 0
#define FILLDIR_ACTOR_STOP -EINVAL
#endif

static bool maybe_manager_apk_dir(const char *path)
{
#ifdef KSU_MANAGER_PACKAGE
	_Static_assert(sizeof(KSU_MANAGER_PACKAGE) < KSU_MAX_PACKAGE_NAME, "KSU_MANAGER_PACKAGE too long!");
	char pkg[KSU_MAX_PACKAGE_NAME];
	if (get_pkg_from_apk_dir_path(pkg, path) < 0) {
		pr_err("Failed to get package name from apk dir path: %s\n", path);
		return false;
	}

	// pkg is `<real package>`
	return strncmp(pkg, KSU_MANAGER_PACKAGE, sizeof(KSU_MANAGER_PACKAGE)) == 0;
#else
	return true;
#endif
}

struct apk_candidates {
	char paths[2][DATA_PATH_LEN];
	int count;
};

extern bool is_manager_apk(char *path);
FILLDIR_RETURN_TYPE my_actor(struct dir_context *ctx, const char *name,
							int namelen, loff_t off, u64 ino,
							unsigned int d_type)
{
	struct my_dir_context *my_ctx =
		container_of(ctx, struct my_dir_context, ctx);
	struct apk_candidates *cands;

	char dirpath[DATA_PATH_LEN];

	if (!my_ctx) {
		pr_err("Invalid context\n");
		return FILLDIR_ACTOR_STOP;
	}

	cands = (struct apk_candidates *)my_ctx->private_data;

	if (!strncmp(name, "..", namelen) || !strncmp(name, ".", namelen))
		return FILLDIR_ACTOR_CONTINUE; // Skip "." and ".."

	if ((d_type == DT_DIR || d_type == DT_UNKNOWN) && namelen >= 8 && !strncmp(name, "vmdl", 4) &&
		!strncmp(name + namelen - 4, ".tmp", 4)) {
		pr_info("Skipping directory: %.*s\n", namelen, name);
		return FILLDIR_ACTOR_CONTINUE; // Skip staging package
	}

	if (snprintf(dirpath, DATA_PATH_LEN, "%s/%.*s", my_ctx->parent_dir, namelen,
				name) >= DATA_PATH_LEN) {
		pr_err("Path too long: %s/%.*s\n", my_ctx->parent_dir, namelen, name);
		return FILLDIR_ACTOR_CONTINUE;
	}

	if ((d_type == DT_DIR || d_type == DT_UNKNOWN) && my_ctx->depth > 0) {
		struct data_path *data = kzalloc(sizeof(struct data_path), GFP_KERNEL);

		if (!data) {
			pr_err("Failed to allocate memory for %s\n", dirpath);
			return FILLDIR_ACTOR_CONTINUE;
		}

		strscpy(data->dirpath, dirpath, DATA_PATH_LEN);
		data->depth = my_ctx->depth - 1;
		list_add_tail(&data->list, my_ctx->data_path_list);

		return FILLDIR_ACTOR_CONTINUE;
	}

	/* Collect all candidate APKs in this directory; signature check runs after iterate_dir(). */
	if ((d_type == DT_REG || d_type == DT_UNKNOWN) &&
	    ((namelen == 8 && !memcmp(name, "base.apk", 8)) ||
	     (namelen == 12 && !memcmp(name, "KernelSU.apk", 12)))) {
		if (cands && cands->count < ARRAY_SIZE(cands->paths) &&
		    maybe_manager_apk_dir(my_ctx->parent_dir)) {
			if (snprintf(cands->paths[cands->count], DATA_PATH_LEN,
				     "%s/%.*s", my_ctx->parent_dir, namelen, name) < DATA_PATH_LEN)
				cands->count++;
		}
	}

	return FILLDIR_ACTOR_CONTINUE;
}

void search_manager(const char *path, int depth, struct list_head *uid_data)
{
	int i, stop = 0;
	struct list_head data_path_list;
	INIT_LIST_HEAD(&data_path_list);

	unsigned long data_app_magic = 0;

	// First depth
	struct data_path data;
	strscpy(data.dirpath, path, DATA_PATH_LEN);
	data.depth = depth;
	list_add_tail(&data.list, &data_path_list);

	struct apk_candidates candidates;

	for (i = depth; i >= 0; i--) {
		struct data_path *pos, *n;

		list_for_each_entry_safe (pos, n, &data_path_list, list) {
			if (stop)
				goto skip_iterate;
			struct my_dir_context ctx = { .ctx.actor = my_actor,
										.data_path_list = &data_path_list,
										.parent_dir = pos->dirpath,
										.private_data = &candidates,
										.depth = pos->depth };
			struct file *file = ksu_filp_open_nonotify(pos->dirpath, O_RDONLY | O_NOFOLLOW | O_NOATIME | O_DIRECTORY);
			if (IS_ERR(file)) {
				pr_err("Failed to open directory: %s, err: %ld\n", pos->dirpath, PTR_ERR(file));
				goto skip_iterate;
			}

			// grab magic on first folder, which is /data/app
			if (!data_app_magic) {
				if (file->f_inode->i_sb->s_magic) {
					data_app_magic = file->f_inode->i_sb->s_magic;
					pr_info("%s: dir: %s got magic! 0x%lx\n", __func__, pos->dirpath, data_app_magic);
				} else {
					filp_close(file, NULL);
					goto skip_iterate;
				}
			}

			if (file->f_inode->i_sb->s_magic != data_app_magic) {
				pr_info("%s: skip: %s magic: 0x%lx expected: 0x%lx\n", __func__, pos->dirpath,
					file->f_inode->i_sb->s_magic, data_app_magic);
				filp_close(file, NULL);
				goto skip_iterate;
			}

			candidates.count = 0;
			iterate_dir(file, &ctx.ctx);
			filp_close(file, NULL);

			for (int c = 0; c < candidates.count; c++) {
				bool is_manager = is_manager_apk(candidates.paths[c]);
				pr_info("Found manager base.apk at path: %s, is_manager: %d\n",
					candidates.paths[c], is_manager);

				if (is_manager) {
					strscpy(cached_manager_apk_path, candidates.paths[c],
						sizeof(cached_manager_apk_path));
					stop = 1;
					crown_manager(candidates.paths[c], uid_data);
					break;
				}
			}

		skip_iterate:
			list_del(&pos->list);
			if (pos != &data)
				kfree(pos);
		}
	}
}

static bool is_uid_exist(uid_t uid, char *package, void *data)
{
	struct list_head *list = (struct list_head *)data;
	struct uid_data *np;

	bool exist = false;
	list_for_each_entry (np, list, list) {
		if (np->uid == uid % PER_USER_RANGE &&
			strncmp(np->package, package, KSU_MAX_PACKAGE_NAME) == 0) {
			exist = true;
			break;
		}
	}
	return exist;
}

// Helper to know if Android is modifying the file
static bool is_lock_held(const char *path) 
{
	struct path kpath;

	if (kern_path(path, 0, &kpath))
		return false;

	if (!kpath.dentry) {
		path_put(&kpath);
		return false;
	}

	// Check the VFS lock (d_lock) without blocking ourselves
	if (!spin_trylock(&kpath.dentry->d_lock)) {
		pr_info("%s: lock held on %s, bail out!\n", __func__, path);
		path_put(&kpath);
		return true;
	}

	spin_unlock(&kpath.dentry->d_lock);
	path_put(&kpath);
	return false;
}

struct ksu_throne_work_data {
	struct delayed_work dwork;
	bool prune_only;
	int retries;
};

static struct ksu_throne_work_data throne_data;
static DEFINE_MUTEX(throne_tracker_mutex);
static DEFINE_SPINLOCK(throne_data_lock);

static bool do_track_throne_core(bool prune_only)
{
	if (is_lock_held(SYSTEM_PACKAGES_LIST_PATH)) {
		return false; // The file is blocked by Android, we ask for a retry
	}

	struct file *fp = ksu_filp_open_compat(SYSTEM_PACKAGES_LIST_PATH, O_RDONLY, 0);
	if (IS_ERR(fp)) {
		pr_info("throne_tracker: %s not ready yet: %ld\n", SYSTEM_PACKAGES_LIST_PATH, PTR_ERR(fp));
		return false; // It does not yet exist or cannot be read, we ask for a retry
	}

	struct list_head uid_list;
	INIT_LIST_HEAD(&uid_list);

	char chr = 0;
	loff_t pos = 0;
	loff_t line_start = 0;
	char buf[KSU_MAX_PACKAGE_NAME];
	for (;;) {
		ssize_t count = ksu_kernel_read_compat(fp, &chr, sizeof(chr), &pos);
		if (count != sizeof(chr))
			break;
		if (chr != '\n')
			continue;

		count = ksu_kernel_read_compat(fp, buf, sizeof(buf) - 1, &line_start);
		if (count <= 0) {
			break;
		}
		buf[count] = '\0';

		struct uid_data *data = kzalloc(sizeof(struct uid_data), GFP_KERNEL);
		if (!data) {
			filp_close(fp, 0);
			goto out;
		}

		char *tmp = buf;
		const char *delim = " ";
		char *package = strsep(&tmp, delim);
		char *uid = strsep(&tmp, delim);
		if (!uid || !package) {
			kfree(data);
			pr_err("update_uid: package or uid is NULL!\n");
			break;
		}

		u32 res;
		if (kstrtou32(uid, 10, &res)) {
			kfree(data);
			pr_err("update_uid: uid parse err\n");
			break;
		}
		data->uid = res;
		strscpy(data->package, package, sizeof(data->package));
		list_add_tail(&data->list, &uid_list);
		// reset line start
		line_start = pos;
	}
	filp_close(fp, 0);

	// now update uid list
	struct uid_data *np;
	struct uid_data *n;

	if (prune_only)
		goto prune;

	// first, check if manager_uid exist!
	uid_t manager_package_uid = KSU_INVALID_APPID;
	bool need_rescan = false;
	list_for_each_entry (np, &uid_list, list) {
#ifdef KSU_MANAGER_PACKAGE
		if (strcmp(np->package, KSU_MANAGER_PACKAGE) == 0) {
			manager_package_uid = np->uid;
			break;
		}
#else
		if (np->uid == ksu_get_manager_appid()) {
			manager_package_uid = np->uid;
			break;
		}
#endif
	}

	if (manager_package_uid == KSU_INVALID_APPID) {
		cached_manager_apk_path[0] = 0;
		if (ksu_is_manager_appid_valid()) {
			pr_info("manager is uninstalled, invalidate it!\n");
			ksu_invalidate_manager_uid();
			/* A single packages.list update can also install its replacement. */
		}
#ifndef KSU_MANAGER_PACKAGE
		// Unpinned: package name unknown; rescan to find it
		need_rescan = true;
#endif
	} else {
		if (!ksu_is_manager_appid_valid()) {
			need_rescan = true;
		} else if (unlikely(np->uid != ksu_get_manager_appid())) {
			// this should not happen in normal android system
			pr_info("manager uid changed, invalidate it!\n");
			cached_manager_apk_path[0] = 0;
			ksu_invalidate_manager_uid();
			need_rescan = true;
		} else {
			// uid unchanged, skip
			pr_info("manager uid unchanged, skip search!\n");
		}
	}

	if (need_rescan) {
		// If the apk path still exists, the verification result won't be changed
		if (cached_manager_apk_path[0]) {
			struct path p;
			int ret = kern_path(cached_manager_apk_path, 0, &p);
			if (ret == 0) {
				// skip search
				pr_info("manager apk path unchanged, skip search!\n");
				path_put(&p);
				goto prune;
			} else if (ret != -ENOENT) {
				pr_err("stat cached manager path failed: %d (path=%s)\n", ret, cached_manager_apk_path);
			}
		}
#ifdef KSU_MANAGER_PACKAGE
		pr_info("Searching manager " KSU_MANAGER_PACKAGE "...\n");
#else
		pr_info("Searching manager...\n");
#endif
		search_manager("/data/app", 2, &uid_list);
		pr_info("Search manager finished\n");
	}

prune:
	// then prune the allowlist
	ksu_prune_allowlist(is_uid_exist, &uid_list);
out:
	// free uid_list
	list_for_each_entry_safe (np, n, &uid_list, list) {
		list_del(&np->list);
		kfree(np);
	}

	return true; // success
}

// kworker
static void ksu_throne_work_fn(struct work_struct *work)
{
	struct ksu_throne_work_data *data = container_of(to_delayed_work(work), struct ksu_throne_work_data, dwork);
	unsigned long flags;
	bool prune_only;
	bool success;
	int retry_count = 0;
	bool give_up = false;

	spin_lock_irqsave(&throne_data_lock, flags);
	prune_only = data->prune_only;
	spin_unlock_irqrestore(&throne_data_lock, flags);

	mutex_lock(&throne_tracker_mutex);

	// Temporarily lend root credentials to the kworker
	const struct cred *saved_cred = override_creds(ksu_cred);

	success = do_track_throne_core(prune_only);

	revert_creds(saved_cred);
	mutex_unlock(&throne_tracker_mutex);

	spin_lock_irqsave(&throne_data_lock, flags);
	if (!success && data->retries < 10) {
		data->retries++;
		retry_count = data->retries;
		schedule_delayed_work(&data->dwork, msecs_to_jiffies(100));
	} else {
		if (!success)
			give_up = true;
		data->retries = 0;
	}
	spin_unlock_irqrestore(&throne_data_lock, flags);

	if (retry_count)
		pr_info("throne_tracker: retrying (%d/10) in 100ms...\n", retry_count);
	else if (give_up)
		pr_warn("throne_tracker: giving up after 10 retries.\n");
}

void track_throne(bool prune_only)
{
	static bool throne_tracker_first_run __read_mostly = true;
	unsigned long flags;

	// First scan must be synchronous to not break FDE/FBEv1 on older kernels
	if (unlikely(READ_ONCE(throne_tracker_first_run))) {
		bool run_sync = false;

		mutex_lock(&throne_tracker_mutex);
		if (throne_tracker_first_run) {
			const struct cred *saved_cred = override_creds(ksu_cred);
			do_track_throne_core(prune_only);
			revert_creds(saved_cred);
			WRITE_ONCE(throne_tracker_first_run, false);
			run_sync = true;
		}
		mutex_unlock(&throne_tracker_mutex);
		if (run_sync)
			return;
	}

	// Never flush/wait here: this is reachable from the pkg_observer
	// fsnotify hook, which runs inside vfs_rename with the parent dir
	// i_rwsem held, while the worker may be blocked in
	// filp_open(packages.list) -> lookup_slow -> down_read on that same
	// i_rwsem -- a sync cancel then deadlocks both sides in D state.
	// Async cancel is sufficient: a mid-run worker finishes with the old
	// prune_only, and the run queued below applies the new state (the
	// worker's own retry reschedule is a no-op against pending work).
	spin_lock_irqsave(&throne_data_lock, flags);
	cancel_delayed_work(&throne_data.dwork);
	throne_data.prune_only = prune_only;
	throne_data.retries = 0;
	schedule_delayed_work(&throne_data.dwork, 0);
	spin_unlock_irqrestore(&throne_data_lock, flags);
}

void __init ksu_throne_tracker_init(void)
{
	INIT_DELAYED_WORK(&throne_data.dwork, ksu_throne_work_fn);
}

void __exit ksu_throne_tracker_exit(void)
{
	cancel_delayed_work_sync(&throne_data.dwork);
}
