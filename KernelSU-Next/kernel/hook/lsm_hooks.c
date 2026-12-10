#include <linux/lsm_hooks.h>
#include <linux/uidgid.h>
#include <linux/version.h>
#include <linux/binfmts.h>
#include <linux/err.h>
#include <linux/atomic.h>
#include <linux/fs.h>
#include <linux/dcache.h>
#include <linux/sched.h>
#include <linux/signal.h>
#include <linux/cred.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 11, 0)
#include <linux/sched/signal.h>
#endif

#include "klog.h" // IWYU pragma: keep
#include "runtime/ksud_boot.h"
#include "compat/kernel_compat.h"
#include "setuid_hook.h"
#include "manager/throne_tracker.h"

#ifndef KSU_KPROBES_HOOK

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 10, 0) ||                           \
	defined(CONFIG_IS_HW_HISI) || defined(CONFIG_KSU_ALLOWLIST_WORKAROUND)
struct key *init_session_keyring = NULL;

static int ksu_key_permission(key_ref_t key_ref, const struct cred *cred,
			      unsigned perm)
{
	if (init_session_keyring != NULL) {
		return 0;
	}
	if (strcmp(current->comm, "init")) {
		// we are only interested in `init` process
		return 0;
	}
	init_session_keyring = cred->session_keyring;
	pr_info("kernel_compat: got init_session_keyring\n");
	return 0;
}
#endif

static inline bool is_ksud_dentry(struct dentry *dentry)
{
	struct name_snapshot sname;
	char path[128];
	char *buf;
	bool match;

	if (!dentry)
		return false;

	/* Snapshot name so concurrent rename in file_permission() cannot free qstr. */
	take_dentry_name_snapshot(&sname, dentry);
	match = !strcmp(sname.name, "ksud");
	release_dentry_name_snapshot(&sname);
	if (!match)
		return false;

	buf = dentry_path_raw(dentry, path, sizeof(path));
	if (IS_ERR(buf))
		return false;

	return (!strcmp(buf, "/data/adb/ksud") || !strcmp(buf, "/adb/ksud"));
}

static inline bool is_ksud_protected_dir(struct dentry *dentry)
{
	struct name_snapshot sname;
	char path[128];
	char *buf;
	bool match;

	if (!dentry)
		return false;

	take_dentry_name_snapshot(&sname, dentry);
	match = !strcmp(sname.name, "adb") || !strcmp(sname.name, "ksu");
	release_dentry_name_snapshot(&sname);
	if (!match)
		return false;

	buf = dentry_path_raw(dentry, path, sizeof(path));
	if (IS_ERR(buf))
		return false;

	if (!strcmp(buf, "/data/adb") || !strcmp(buf, "/adb"))
		return true;

	if (!strcmp(buf, "/data/adb/ksu") || !strcmp(buf, "/adb/ksu"))
		return true;

	return false;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
static int ksu_inode_rename(struct mnt_idmap *idmap, struct inode *old_dir, struct dentry *old_dentry,
			    struct inode *new_dir, struct dentry *new_dentry)
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
static int ksu_inode_rename(struct user_namespace *mnt_userns, struct inode *old_dir, struct dentry *old_dentry,
			    struct inode *new_dir, struct dentry *new_dentry)
#else
static int ksu_inode_rename(struct inode *old_dir, struct dentry *old_dentry,
			    struct inode *new_dir, struct dentry *new_dentry)
#endif
{
	// skip kernel threads
	if (!current->mm) {
		return 0;
	}

	if (current_uid().val != 0) {
		if (is_ksud_dentry(old_dentry) || is_ksud_dentry(new_dentry) ||
		    is_ksud_protected_dir(old_dentry) || is_ksud_protected_dir(new_dentry)) {
			pr_warn("ksu: blocked unauthorized rename involving ksud by uid %d (comm: %s)\n",
				current_uid().val, current->comm);
			return -EPERM;
		}
	}

	// skip non system uid
	if (current_uid().val != 1000) {
		return 0;
	}

	if (!old_dentry || !new_dentry) {
		return 0;
	}

	// Use d_name.name instead of the dangerous d_iname 
	// which can cause OOPS when the dentry is in an inconsistent state during rename
	if (strcmp(new_dentry->d_name.name, "packages.list")) {
		return 0;
	}

	char path[128];
	char *buf = dentry_path_raw(new_dentry, path, sizeof(path));
	if (IS_ERR(buf)) {
		pr_err("dentry_path_raw failed.\n");
		return 0;
	}

	if (!strstr(buf, "/system/packages.list")) {
		return 0;
	}

	// Do not track anything until the system has fully booted.
	// Parsing files during early boot from an LSM hook can causes VFS deadlocks
	if (!ksu_boot_completed) {
		return 0;
	}

	pr_debug("renameat: %s -> %s, new path: %s\n", old_dentry->d_name.name,
		new_dentry->d_name.name, buf);

	// Thread-safe execution using atomic operations to prevent race conditions
	// if system_server threads execute this hook concurrently.
	static atomic_t first_time = ATOMIC_INIT(1);

	// atomic_xchg swaps the value to 0 and returns the old value.
	// If the old value was 1, we are the first thread to reach here.
	if (atomic_xchg(&first_time, 0) == 1) {
		track_throne(true);
	} else {
		track_throne(false);
	}

	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
static int ksu_inode_unlink(struct mnt_idmap *idmap, struct inode *dir, struct dentry *dentry)
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
static int ksu_inode_unlink(struct user_namespace *mnt_userns, struct inode *dir, struct dentry *dentry)
#else
static int ksu_inode_unlink(struct inode *dir, struct dentry *dentry)
#endif
{
	if (!current->mm || current_uid().val == 0)
		return 0;

	if (is_ksud_dentry(dentry)) {
		pr_warn("ksu: blocked unauthorized unlink of ksud by uid %d (comm: %s)\n",
			current_uid().val, current->comm);
		return -EPERM;
	}

	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
static int ksu_inode_rmdir(struct mnt_idmap *idmap, struct inode *dir, struct dentry *dentry)
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
static int ksu_inode_rmdir(struct user_namespace *mnt_userns, struct inode *dir, struct dentry *dentry)
#else
static int ksu_inode_rmdir(struct inode *dir, struct dentry *dentry)
#endif
{
	if (!current->mm || current_uid().val == 0)
		return 0;

	if (is_ksud_protected_dir(dentry)) {
		pr_warn("ksu: blocked unauthorized rmdir of %s by uid %d (comm: %s)\n",
			dentry->d_name.name, current_uid().val, current->comm);
		return -EPERM;
	}

	return 0;
}

static int ksu_file_permission(struct file *file, int mask)
{
	if (!current->mm || current_uid().val == 0)
		return 0;

	if (!(mask & (MAY_WRITE | MAY_APPEND)))
		return 0;

	if (!file)
		return 0;

	if (is_ksud_dentry(file->f_path.dentry)) {
		pr_warn("ksu: blocked unauthorized write/truncate of ksud by uid %d (comm: %s)\n",
			current_uid().val, current->comm);
		return -EPERM;
	}

	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)
static int ksu_task_kill(struct task_struct *p, struct kernel_siginfo *info,
			 int sig, const struct cred *cred)
#else
static int ksu_task_kill(struct task_struct *p, struct siginfo *info,
			 int sig, const struct cred *cred)
#endif
{
	uid_t caller_uid;

	if (!p)
		return 0;

	if (sig != SIGKILL && sig != SIGTERM && sig != SIGSTOP)
		return 0;

	caller_uid = cred ? cred->uid.val : current_uid().val;
	if (caller_uid == 0)
		return 0;

	if (task_uid(p).val == 0 && !strcmp(p->comm, "ksud")) {
		pr_warn("ksu: blocked signal %d to ksud (pid %d) from uid %d (comm: %s)\n",
			sig, p->pid, caller_uid, current->comm);
		return -EPERM;
	}

	return 0;
}

static int ksu_task_fix_setuid(struct cred *new, const struct cred *old,
			       int flags)
{
	kuid_t new_uid = new->uid;
	kuid_t new_euid = new->euid;

	return ksu_handle_setresuid((uid_t)new_uid.val, (uid_t)new_euid.val,
				    (uid_t)new_uid.val);
}

static struct security_hook_list ksu_hooks[] = {
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 10, 0) ||                           \
	defined(CONFIG_IS_HW_HISI) || defined(CONFIG_KSU_ALLOWLIST_WORKAROUND)
	LSM_HOOK_INIT(key_permission, ksu_key_permission),
#endif
	LSM_HOOK_INIT(inode_rename, ksu_inode_rename),
	LSM_HOOK_INIT(inode_unlink, ksu_inode_unlink),
	LSM_HOOK_INIT(inode_rmdir, ksu_inode_rmdir),
	LSM_HOOK_INIT(file_permission, ksu_file_permission),
	LSM_HOOK_INIT(task_kill, ksu_task_kill),
	LSM_HOOK_INIT(task_fix_setuid, ksu_task_fix_setuid)
};

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 8, 0)
static const struct lsm_id ksu_lsmid = {
	.name = "ksu",
	.id = 912,
};
#endif

void __init ksu_lsm_hook_init(void)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 8, 0)
	security_add_hooks(ksu_hooks, ARRAY_SIZE(ksu_hooks), &ksu_lsmid);
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(4, 11, 0)
	security_add_hooks(ksu_hooks, ARRAY_SIZE(ksu_hooks), "ksu");
#else
	// https://elixir.bootlin.com/linux/v4.10.17/source/include/linux/lsm_hooks.h#L1892
	security_add_hooks(ksu_hooks, ARRAY_SIZE(ksu_hooks));
#endif
	pr_info("LSM hooks initialized.\n");
}
#else
void __init ksu_lsm_hook_init(void)
{
	return;
}
#endif
