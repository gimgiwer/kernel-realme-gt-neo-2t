/***********************************************************
** Copyright (C), 2008-2019, Mobile Comm Corp., Ltd.
** File: hans.c
** Description: Add for hans freeze manager
**
** Version: 1.0
** Date : 2019/09/23
**
** ------------------ Revision History:------------------------
** <author>      <data>      <version >       <desc>
** Kun Zhou    2019/09/23      1.0       OPLUS_ARCH_EXTENDS
** Kun Zhou    2020/05/27      1.1       OPLUS_FEATURE_HANS_FREEZE
****************************************************************/

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/netlink.h>
#include <linux/skbuff.h>
#include <net/genetlink.h>
#include <net/sock.h>
#include <linux/hans.h>

#define NETLINK_PORT_HANS        (0x15356)
#define HANS_GENL_NAME           "oplus_hans"
#define HANS_GENL_VERSION        1

enum {
	HANS_CMD_UNSPEC,
	HANS_CMD_GENL,
	__HANS_CMD_MAX,
};

enum {
	HANS_ATTR_UNSPEC,
	HANS_ATTR_MSG,
	__HANS_ATTR_MAX,
};
#define HANS_ATTR_MAX (__HANS_ATTR_MAX - 1)

static struct sock *sock_handle = NULL;
static atomic_t hans_deamon_port;
static atomic_t hans_use_genl;
static struct genl_family hans_genl_family;

/*
 *reuse LOOPBACK and FROZEN_TRANS channel to notify framework whether kernel support cgroupv2 or not
 */
static void hans_kern_support_cgrpv2(void)
{
	/*notify framework that kernel support cgroupv2*/
	hans_report(PKG, -1, -1, -1, -1, "PKG", HANS_USE_CGRPV2);
	printk(KERN_ERR "%s: hans support cgroupv2\n", __func__);
}

static void hans_fill_message(struct hans_message *data, enum message_type type,
			      int caller_pid, int caller_uid, int target_pid,
			      int target_uid, const char *rpc_name, int code)
{
	memset(data, 0, sizeof(*data));
	data->type = type;
	data->port = NETLINK_PORT_HANS;
	data->caller_pid = caller_pid;
	data->caller_uid = caller_uid;
	data->target_pid = target_pid;
	data->target_uid = target_uid;
	data->pkg_cmd = -1; //invalid package cmd
	data->code = code;
	strlcpy(data->rpc_name, rpc_name, INTERFACETOKEN_BUFF_SIZE);
}

static int hans_report_genl(enum message_type type, int caller_pid,
			    int caller_uid, int target_pid, int target_uid,
			    const char *rpc_name, int code)
{
	struct hans_message msg;
	struct sk_buff *skb;
	void *hdr;
	int ret;

	skb = genlmsg_new(nla_total_size(sizeof(msg)), GFP_ATOMIC);
	if (!skb) {
		pr_err("%s: type = %d, genlmsg_new failed!\n", __func__, type);
		return HANS_ERROR;
	}

	hdr = genlmsg_put(skb, 0, 0, &hans_genl_family, 0, HANS_CMD_GENL);
	if (!hdr) {
		pr_err("%s: type = %d, genlmsg_put failed!\n", __func__, type);
		nlmsg_free(skb);
		return HANS_ERROR;
	}

	hans_fill_message(&msg, type, caller_pid, caller_uid,
			  target_pid, target_uid, rpc_name, code);
	if (nla_put(skb, HANS_ATTR_MSG, sizeof(msg), &msg)) {
		pr_err("%s: type = %d, nla_put failed!\n", __func__, type);
		genlmsg_cancel(skb, hdr);
		nlmsg_free(skb);
		return HANS_ERROR;
	}

	genlmsg_end(skb, hdr);

	ret = genlmsg_unicast(&init_net, skb, (u32)atomic_read(&hans_deamon_port));
	if (ret < 0) {
		pr_err("%s: genlmsg_unicast failed! err = %d\n", __func__, ret);
		return HANS_ERROR;
	}

	return HANS_NOERROR;
}

/*
 * netlink report function to tell HANS native deamon unfreeze process info
 * if the parameters is empty, fill it with (pid/uid with -1)
 */
int hans_report(enum message_type type, int caller_pid, int caller_uid, int target_pid, int target_uid, const char *rpc_name, int code)
{
	int len = 0;
	int ret = 0;
	struct hans_message *data = NULL;
	struct sk_buff *skb = NULL;
	struct nlmsghdr *nlh = NULL;

	if (atomic_read(&hans_deamon_port) == -1)
		return HANS_NOERROR;

	if (type >= TYPE_MAX) {
		pr_err("%s: type = %d invalid!\n", __func__, type);
		return HANS_ERROR;
	}

	if (atomic_read(&hans_use_genl))
		return hans_report_genl(type, caller_pid, caller_uid,
					target_pid, target_uid, rpc_name, code);

	if (sock_handle == NULL) {
		pr_err("%s: sock_handle invalid!\n", __func__);
		return HANS_ERROR;
	}

	len = sizeof(struct hans_message);
	skb = nlmsg_new(len, GFP_ATOMIC);
	if (skb == NULL) {
		pr_err("%s: type =%d, nlmsg_new failed!\n", __func__, type);
		return HANS_ERROR;
	}

	nlh = nlmsg_put(skb, 0, 0, 0, len, 0);
	if (nlh == NULL) {
		pr_err("%s: type =%d, nlmsg_put failed!\n", __func__, type);
		kfree_skb(skb);
		return HANS_ERROR;
	}

	data = nlmsg_data(nlh);
	if (data == NULL) {
		pr_err("%s: type =%d, nlmsg_data failed!\n", __func__, type);
		kfree_skb(skb);
		return HANS_ERROR;
	}
	hans_fill_message(data, type, caller_pid, caller_uid,
			  target_pid, target_uid, rpc_name, code);
	nlmsg_end(skb, nlh);

	if ((ret = nlmsg_unicast(sock_handle, skb, (u32)atomic_read(&hans_deamon_port))) < 0) {
		pr_err("%s: nlmsg_unicast failed! err = %d\n", __func__, ret);
		return HANS_ERROR;
	}

	return HANS_NOERROR;
}

static void hans_dispatch_message(const struct hans_message *data, u32 portid, int use_genl)
{
	int port = use_genl ? (int)portid : data->port;

	if (port < 0) {
		pr_err("%s: portid = %d invalid!\n", __func__, port);
		return;
	}
	if (data->type >= TYPE_MAX) {
		pr_err("%s: type = %d invalid!\n", __func__, data->type);
		return;
	}
	if (atomic_read(&hans_deamon_port) == -1 && data->type != LOOP_BACK) {
		pr_err("%s: handshake not setup, type = %d!\n", __func__, data->type);
		return;
	}

	switch (data->type) {
	case LOOP_BACK:  /*Loop back message, only for native deamon and kernel handshake*/
		atomic_set(&hans_use_genl, use_genl);
		atomic_set(&hans_deamon_port, port);
		hans_report(LOOP_BACK, -1, -1, -1, -1, "loop back", CPUCTL_VERSION);
		printk(KERN_ERR "%s: --> LOOP_BACK, port = %d, genl = %d\n",
		       __func__, port, use_genl);
		hans_kern_support_cgrpv2();
		break;
	case PKG:
		printk(KERN_ERR "%s: --> PKG, uid = %d, pkg_cmd = %d\n",
		       __func__, data->target_uid, data->pkg_cmd);
		hans_network_cmd_parse(data->target_uid, data->pkg_cmd);
		break;
	case FROZEN_TRANS:
	case CPUCTL_TRANS:
		if (CHECK_KERN_SUPPORT_CGRPV2 == data->target_uid) {
			hans_kern_support_cgrpv2();
		} else {
			printk(KERN_ERR "%s: --> FROZEN_TRANS, uid = %d\n",
			       __func__, data->target_uid);
			hans_check_frozen_transcation(data->target_uid, data->type);
		}
		break;

	default:
		pr_err("%s: hans_messag type invalid %d\n", __func__, data->type);
		break;
	}
}

// HANS kernel module handle the message from HANS native deamon (raw netlink)
static void hans_handler(struct sk_buff *skb)
{
	struct hans_message *data = NULL;
	struct nlmsghdr *nlh = NULL;
	unsigned int len  = 0;
	int uid = -1;

	if (!skb) {
		pr_err("%s: recv skb NULL!\n", __func__);
		return;
	}

	/*safety check*/
	uid = (*NETLINK_CREDS(skb)).uid.val;
	/*only allow native deamon talk with HANS kernel.*/
	if (uid != HANS_SYSTEM_UID) {
		pr_err("%s: uid: %d, permission denied\n", __func__, uid);
		return;
	}
	if (skb->len >= NLMSG_SPACE(0)) {
		nlh = nlmsg_hdr(skb);
		len = NLMSG_PAYLOAD(nlh, 0);
		data = (struct hans_message *)NLMSG_DATA(nlh);

		if (len < sizeof(struct hans_message)) {
			pr_err("%s: hans_message len check faied! len = %d  min_expected_len = %lu!\n",
			       __func__, len, sizeof(struct hans_message));
			return;
		}

		hans_dispatch_message(data, 0, 0);
	}
}

/* ColorOS 17 /system_ext/bin/hans pads HANS_ATTR_MSG to sizeof(hans_message) + 1 (177B). */
static const struct nla_policy hans_genl_policy[HANS_ATTR_MAX + 1] = {
	[HANS_ATTR_MSG] = { .type = NLA_UNSPEC },
};

static int hans_genl_doit(struct sk_buff *skb, struct genl_info *info)
{
	struct nlattr *attr;
	uid_t uid;

	uid = from_kuid(&init_user_ns, current_uid());
	if (uid != HANS_SYSTEM_UID) {
		pr_err("%s: uid: %u, permission denied\n", __func__, uid);
		return -EPERM;
	}

	attr = info->attrs[HANS_ATTR_MSG];
	if (!attr || nla_len(attr) < sizeof(struct hans_message)) {
		pr_err("%s: invalid HANS_ATTR_MSG len = %d, min = %zu\n",
		       __func__, attr ? nla_len(attr) : -1, sizeof(struct hans_message));
		return -EINVAL;
	}

	hans_dispatch_message((const struct hans_message *)nla_data(attr),
			      info->snd_portid, 1);
	return 0;
}

static const struct genl_ops hans_genl_ops[] = {
	{
		.cmd = HANS_CMD_GENL,
		.policy = hans_genl_policy,
		.doit = hans_genl_doit,
	},
};

static struct genl_family hans_genl_family = {
	.name = HANS_GENL_NAME,
	.version = HANS_GENL_VERSION,
	.maxattr = HANS_ATTR_MAX,
	.module = THIS_MODULE,
	.ops = hans_genl_ops,
	.n_ops = ARRAY_SIZE(hans_genl_ops),
};

static int __init hans_core_init(void)
{
	struct netlink_kernel_cfg cfg = {
		.input = hans_handler,
	};
	int ret;

	atomic_set(&hans_deamon_port, -1);
	atomic_set(&hans_use_genl, 0);

	sock_handle = netlink_kernel_create(&init_net, NETLINK_OPLUS_HANS, &cfg);
	if (sock_handle == NULL) {
		pr_err("%s: create netlink socket failed!\n", __func__);
		return HANS_ERROR;
	}

	ret = genl_register_family(&hans_genl_family);
	if (ret < 0) {
		pr_err("%s: genl_register_family failed! err = %d\n", __func__, ret);
		netlink_kernel_release(sock_handle);
		sock_handle = NULL;
		return HANS_ERROR;
	}

	if (hans_netfilter_init() == HANS_ERROR) {
		pr_err("%s: netfilter init failed!\n", __func__);
		genl_unregister_family(&hans_genl_family);
		netlink_kernel_release(sock_handle);  //release socket
		sock_handle = NULL;
		return HANS_ERROR;
	}

	printk(KERN_INFO "%s: -\n", __func__);
	return HANS_NOERROR;
}

static void __exit hans_core_exit(void)
{
	genl_unregister_family(&hans_genl_family);

	if (sock_handle) {
		netlink_kernel_release(sock_handle);
		sock_handle = NULL;
	}

	hans_netfilter_deinit();
	printk(KERN_INFO "%s: -\n", __func__);

}

module_init(hans_core_init);
module_exit(hans_core_exit);

MODULE_LICENSE("GPL");
