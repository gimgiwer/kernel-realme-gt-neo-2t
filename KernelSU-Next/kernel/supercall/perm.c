#include <linux/types.h>
#include <linux/user_namespace.h>

#include "supercall/internal.h"
#include "manager/manager_identity.h"
#include <linux/version.h>
#include "policy/allowlist.h"
#include "selinux/selinux.h"
#include "avc.h"

// Permission check functions
bool only_manager(void)
{
	return current_user_ns() == &init_user_ns && is_manager();
}

bool only_root(void)
{
	return current_user_ns() == &init_user_ns && current_uid().val == 0;
}

bool require_load_policy_perm(void)
{
	if (current_user_ns() != &init_user_ns)
		return false;
#if defined(KSU_COMPAT_USE_SELINUX_STATE) && \
	LINUX_VERSION_CODE < KERNEL_VERSION(6, 6, 0)
	return avc_has_perm(&selinux_state, current_sid(), SECINITSID_SECURITY,
			    SECCLASS_SECURITY, SECURITY__LOAD_POLICY, NULL) == 0;
#else
	return avc_has_perm(current_sid(), SECINITSID_SECURITY,
			    SECCLASS_SECURITY, SECURITY__LOAD_POLICY, NULL) == 0;
#endif
}

bool manager_or_root(void)
{
	return current_user_ns() == &init_user_ns && (current_uid().val == 0 || is_manager());
}

bool always_allow(void)
{
	return true; // No permission check
}

bool allowed_for_su(void)
{
	if (current_user_ns() != &init_user_ns)
		return false;
	bool is_allowed = is_manager() || ksu_is_allow_uid_for_current(current_uid().val);
	return is_allowed;
}
