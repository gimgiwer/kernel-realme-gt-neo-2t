// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2020 MediaTek Inc.
 */

#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/rbtree.h>
#include <linux/preempt.h>
#include <linux/proc_fs.h>
#include <linux/vmalloc.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/overflow.h>
#include <linux/sched/clock.h>
#include <linux/cpumask.h>
#include <linux/sched/task.h>
#include <linux/sched/cputime.h>
#include <linux/bitops.h>

#include <mt-plat/fpsgo_common.h>

#include <trace/events/fpsgo.h>
#include <trace/events/sched.h>
#include <trace/events/ipi.h>
#include <trace/events/irq.h>
#include <trace/events/timer.h>

#include "xgf.h"
#include "fpsgo_base.h"
#include "fpsgo_sysfs.h"

static DEFINE_MUTEX(xgf_main_lock);
static int xgf_enable;
static int xgf_ko_ready;
static struct kobject *xgf_kobj;
static unsigned long long last_check2recycle_ts;
static atomic_t xgf_atomic_val_0 = ATOMIC_INIT(0);
static atomic_t xgf_atomic_val_1 = ATOMIC_INIT(0);
static unsigned long long last_update2spid_ts;
static char *xgf_sp_name = SP_ALLOW_NAME;
static int xgf_extra_sub;
static int xgf_force_no_extra_sub;
static int cur_xgf_extra_sub;
static int xgf_dep_frames = XGF_DEP_FRAMES_MIN;
static int xgf_prev_dep_frames = XGF_DEP_FRAMES_MIN;
static int xgf_spid_sub = XGF_DO_SP_SUB;
static int xgf_ema_dividend = EMA_DIVIDEND;
static int xgf_spid_ck_period = NSEC_PER_SEC;
static int xgf_sp_name_id;
static int xgf_uboost = XGF_UBOOST;
static int xgf_stddev_multi = XGF_UBOOST_STDDEV_M;
static int xgf_spid_list_length;
static int xgf_wspid_list_length;
static int xgf_cfg_spid;
int fstb_frame_num;
EXPORT_SYMBOL(fstb_frame_num);
int fstb_no_stable_thr;
EXPORT_SYMBOL(fstb_no_stable_thr);
int fstb_no_stable_multiple;
EXPORT_SYMBOL(fstb_no_stable_multiple);
int fstb_no_stable_multiple_eara;
EXPORT_SYMBOL(fstb_no_stable_multiple_eara);
int fstb_is_eara_active;
EXPORT_SYMBOL(fstb_is_eara_active);
int fstb_can_update_thr;
EXPORT_SYMBOL(fstb_can_update_thr);
int fstb_target_fps_margin_low_fps;
EXPORT_SYMBOL(fstb_target_fps_margin_low_fps);
int fstb_target_fps_margin_high_fps;
EXPORT_SYMBOL(fstb_target_fps_margin_high_fps);
int fstb_separate_runtime_enable;
EXPORT_SYMBOL(fstb_separate_runtime_enable);
int fstb_fps_num;
EXPORT_SYMBOL(fstb_fps_num);
int fstb_fps_choice[10] = {20, 25, 30, 40, 45, 60, 90, 120, 144, 240};
EXPORT_SYMBOL(fstb_fps_choice);

module_param(xgf_sp_name, charp, 0644);
module_param(xgf_extra_sub, int, 0644);
module_param(xgf_force_no_extra_sub, int, 0644);
module_param(xgf_dep_frames, int, 0644);
module_param(xgf_spid_sub, int, 0644);
module_param(xgf_ema_dividend, int, 0644);
module_param(xgf_spid_ck_period, int, 0644);
module_param(xgf_sp_name_id, int, 0644);
module_param(xgf_uboost, int, 0644);
module_param(xgf_stddev_multi, int, 0644);
module_param(xgf_cfg_spid, int, 0644);

HLIST_HEAD(xgf_renders);
HLIST_HEAD(xgf_hw_events);
HLIST_HEAD(xgf_spid_list);
HLIST_HEAD(xgf_wspid_list);

int (*xgf_est_runtime_fp)(
	pid_t r_pid,
	struct xgf_render *render,
	unsigned long long *runtime,
	unsigned long long ts
	);
EXPORT_SYMBOL(xgf_est_runtime_fp);

int (*fpsgo_xgf2ko_calculate_target_fps_fp)(
	int pid,
	unsigned long long bufID,
	int *target_fps_margin,
	unsigned long long cur_dequeue_start_ts,
	unsigned long long cur_queue_end_ts
	);
EXPORT_SYMBOL(fpsgo_xgf2ko_calculate_target_fps_fp);

void (*fpsgo_xgf2ko_do_recycle_fp)(
	int pid,
	unsigned long long bufID
	);
EXPORT_SYMBOL(fpsgo_xgf2ko_do_recycle_fp);

static int (*xgf_stat_xchg_fp)(int enable);

int (*xgff_est_runtime_fp)(
	pid_t r_pid,
	struct xgf_render *render,
	unsigned long long *runtime,
	unsigned long long ts
	);
EXPORT_SYMBOL(xgff_est_runtime_fp);
int (*xgff_update_start_prev_index_fp)(struct xgf_render *render);
EXPORT_SYMBOL(xgff_update_start_prev_index_fp);

long long (*xgf_ema2_predict_fp)(struct xgf_ema2_predictor *pt, long long X);
EXPORT_SYMBOL(xgf_ema2_predict_fp);
void (*xgf_ema2_init_fp)(struct xgf_ema2_predictor *pt);
EXPORT_SYMBOL(xgf_ema2_init_fp);

static inline void xgf_lock(const char *tag)
{
	mutex_lock(&xgf_main_lock);
}

static inline void xgf_unlock(const char *tag)
{
	mutex_unlock(&xgf_main_lock);
}

void xgf_lockprove(const char *tag)
{
	WARN_ON(!mutex_is_locked(&xgf_main_lock));
}
EXPORT_SYMBOL(xgf_lockprove);

static int xgf_tracepoint_probe_register(struct tracepoint *tp,
					void *probe,
					void *data)
{
	return tracepoint_probe_register(tp, probe, data);
}

static int xgf_tracepoint_probe_unregister(struct tracepoint *tp,
					void *probe,
					void *data)
{
	return tracepoint_probe_unregister(tp, probe, data);
}

void xgf_trace(const char *fmt, ...)
{
	char log[256];
	va_list args;
	int len;


	va_start(args, fmt);
	len = vsnprintf(log, sizeof(log), fmt, args);

	if (unlikely(len == 256))
		log[255] = '\0';
	va_end(args);
	trace_xgf_log(log);
}
EXPORT_SYMBOL(xgf_trace);

void *xgf_alloc(int i32Size)
{
	void *pvBuf;

	if (i32Size <= PAGE_SIZE)
		pvBuf = kzalloc(i32Size, GFP_ATOMIC);
	else
		pvBuf = vzalloc(i32Size);

	return pvBuf;
}
EXPORT_SYMBOL(xgf_alloc);

void xgf_free(void *pvBuf)
{
	kvfree(pvBuf);
}
EXPORT_SYMBOL(xgf_free);

void *xgf_atomic_val_assign(int select)
{
	if (!select)
		return (void *)(&xgf_atomic_val_0);
	else
		return (void *)(&xgf_atomic_val_1);
}
EXPORT_SYMBOL(xgf_atomic_val_assign);

int *xgf_extra_sub_assign(void)
{
	return (int *)(&cur_xgf_extra_sub);
}
EXPORT_SYMBOL(xgf_extra_sub_assign);

int *xgf_spid_sub_assign(void)
{
	return (int *)(&xgf_spid_sub);
}
EXPORT_SYMBOL(xgf_spid_sub_assign);

int xgf_atomic_read(atomic_t *val)
{
	return atomic_read(val);
}
EXPORT_SYMBOL(xgf_atomic_read);

int xgf_atomic_inc_return(atomic_t *val)
{
	return atomic_inc_return(val);
}
EXPORT_SYMBOL(xgf_atomic_inc_return);

void xgf_atomic_set(atomic_t *val, int i)
{
	atomic_set(val, i);
}
EXPORT_SYMBOL(xgf_atomic_set);

unsigned int xgf_cpumask_next(int cpu,  const struct cpumask *srcp)
{
	return cpumask_next(cpu, srcp);
}
EXPORT_SYMBOL(xgf_cpumask_next);

int xgf_num_possible_cpus(void)
{
	return num_possible_cpus();
}
EXPORT_SYMBOL(xgf_num_possible_cpus);

int xgf_get_task_wake_cpu(struct task_struct *t)
{
	return t->wake_cpu;
}
EXPORT_SYMBOL(xgf_get_task_wake_cpu);

int xgf_get_task_pid(struct task_struct *t)
{
	return t->pid;
}
EXPORT_SYMBOL(xgf_get_task_pid);

long xgf_get_task_state(struct task_struct *t)
{
	return t->state;
}
EXPORT_SYMBOL(xgf_get_task_state);

static inline int xgf_ko_is_ready(void)
{
	xgf_lockprove(__func__);

	return xgf_ko_ready;
}

static inline int xgf_is_enable(void)
{
	xgf_lockprove(__func__);

	return xgf_enable;
}

unsigned long long xgf_get_time(void)
{
	unsigned long long temp;

	preempt_disable();
	temp = cpu_clock(smp_processor_id());
	preempt_enable();
	return temp;
}
EXPORT_SYMBOL(xgf_get_time);

int set_xgf_spid_list(char *proc_name,
		char *thrd_name, int action)
{
	struct xgf_spid *new_xgf_spid;
	int retval = 0;

	xgf_lock(__func__);

	if (!strncmp("0", proc_name, 1) &&
			!strncmp("0", thrd_name, 1)) {

		struct xgf_spid *iter;
		struct hlist_node *t;

		hlist_for_each_entry_safe(iter, t, &xgf_spid_list, hlist) {
			hlist_del(&iter->hlist);
			xgf_free(iter);
		}

		xgf_spid_list_length = 0;
		goto out;
	}

	if (xgf_spid_list_length >= XGF_MAX_SPID_LIST_LENGTH) {
		retval = -ENOMEM;
		goto out;
	}

	new_xgf_spid = xgf_alloc(sizeof(*new_xgf_spid));
	if (!new_xgf_spid) {
		retval = -ENOMEM;
		goto out;
	}

	if (!strncpy(new_xgf_spid->process_name, proc_name, 16)) {
		xgf_free(new_xgf_spid);
		retval = -ENOMEM;
		goto out;
	}
	new_xgf_spid->process_name[15] = '\0';

	if (!strncpy(new_xgf_spid->thread_name,	thrd_name, 16)) {
		xgf_free(new_xgf_spid);
		retval = -ENOMEM;
		goto out;
	}
	new_xgf_spid->thread_name[15] = '\0';

	new_xgf_spid->pid = 0;
	new_xgf_spid->rpid = 0;
	new_xgf_spid->tid = 0;
	new_xgf_spid->bufID = 0;
	new_xgf_spid->action = action;

	hlist_add_head(&new_xgf_spid->hlist, &xgf_spid_list);

	xgf_spid_list_length++;

out:
	xgf_unlock(__func__);

	return retval;
}

static ssize_t xgf_spid_list_show(struct kobject *kobj,
	struct kobj_attribute *attr, char *buf)
{
	struct xgf_spid *xgf_spid_iter = NULL;
	char temp[FPSGO_SYSFS_MAX_BUFF_SIZE] = "";
	int pos = 0;
	int length;

	length = scnprintf(temp + pos, FPSGO_SYSFS_MAX_BUFF_SIZE - pos,
		"%s\t%s\t%s\n",
		"process_name",
		"thread_name",
		"action");
	pos += length;

	hlist_for_each_entry(xgf_spid_iter, &xgf_spid_list, hlist) {
		length = scnprintf(temp + pos, FPSGO_SYSFS_MAX_BUFF_SIZE - pos,
			"%s\t%s\t%d\n",
			xgf_spid_iter->process_name,
			xgf_spid_iter->thread_name,
			xgf_spid_iter->action);
		pos += length;
	}

	length = scnprintf(temp + pos, FPSGO_SYSFS_MAX_BUFF_SIZE - pos,
		"\n%s\t%s\t%s\t%s\t%s\t%s\n",
		"process_name",
		"thread_name",
		"render",
		"pid",
		"tid",
		"action");
	pos += length;

	hlist_for_each_entry(xgf_spid_iter, &xgf_wspid_list, hlist) {
		length = scnprintf(temp + pos, FPSGO_SYSFS_MAX_BUFF_SIZE - pos,
			"%s\t%s\t%d\t%d\t%d\n",
			xgf_spid_iter->process_name,
			xgf_spid_iter->thread_name,
			xgf_spid_iter->rpid,
			xgf_spid_iter->pid,
			xgf_spid_iter->tid,
			xgf_spid_iter->action);
		pos += length;
	}

	return scnprintf(buf, PAGE_SIZE, "%s", temp);
}

static ssize_t xgf_spid_list_store(struct kobject *kobj,
	struct kobj_attribute *attr, const char *buf, size_t count)
{
	char acBuffer[FPSGO_SYSFS_MAX_BUFF_SIZE];
	int ret = count;
	char proc_name[16], thrd_name[16];
	int action;

	if ((count > 0) && (count < FPSGO_SYSFS_MAX_BUFF_SIZE)) {
		if (scnprintf(acBuffer, FPSGO_SYSFS_MAX_BUFF_SIZE, "%s", buf)) {
			acBuffer[count] = '\0';
			if (sscanf(acBuffer, "%15s %15s %d",
				proc_name, thrd_name, &action) != 3)
				goto err;

			if (set_xgf_spid_list(proc_name, thrd_name, action))
				goto err;
		}
	}

err:
	return ret;
}

static KOBJ_ATTR_RW(xgf_spid_list);

static void xgf_reset_wspid_list(void)
{
	struct xgf_spid *xgf_spid_iter;
	struct hlist_node *t;

	xgf_lockprove(__func__);

	hlist_for_each_entry_safe(xgf_spid_iter, t, &xgf_wspid_list, hlist) {
		hlist_del(&xgf_spid_iter->hlist);
		xgf_free(xgf_spid_iter);
		xgf_wspid_list_length--;
	}
}

static void xgf_render_reset_wspid_list(struct xgf_render *render)
{
	struct xgf_spid *xgf_spid_iter;
	struct hlist_node *t;

	hlist_for_each_entry_safe(xgf_spid_iter, t, &xgf_wspid_list, hlist) {
		if (xgf_spid_iter->rpid == render->render
			&& xgf_spid_iter->bufID == render->bufID) {
			hlist_del(&xgf_spid_iter->hlist);
			xgf_free(xgf_spid_iter);
			xgf_wspid_list_length--;
		}
	}
}

static int xgf_render_setup_wspid_list(struct xgf_render *render)
{
	int ret = 1;
	struct xgf_spid *xgf_spid_iter;
	struct task_struct *gtsk, *sib;
	struct xgf_spid *new_xgf_spid;
	int tlen = 0;

	rcu_read_lock();
	gtsk = find_task_by_vpid(render->parent);
	if (gtsk) {
		get_task_struct(gtsk);
		list_for_each_entry(sib, &gtsk->thread_group, thread_group) {

			get_task_struct(sib);

			hlist_for_each_entry(xgf_spid_iter, &xgf_spid_list, hlist) {
				if (strncmp(gtsk->comm, xgf_spid_iter->process_name, 16))
					continue;

				tlen = strlen(xgf_spid_iter->thread_name);

				if (!strncmp(sib->comm, xgf_spid_iter->thread_name, tlen)) {
					new_xgf_spid = xgf_alloc(sizeof(*new_xgf_spid));
					if (!new_xgf_spid) {
						ret = -ENOMEM;
						put_task_struct(sib);
						goto out;
					}

					if (!strncpy(new_xgf_spid->process_name,
							xgf_spid_iter->process_name, 16)) {
						xgf_free(new_xgf_spid);
						ret = -ENOMEM;
						put_task_struct(sib);
						goto out;
					}
					new_xgf_spid->process_name[15] = '\0';

					if (!strncpy(new_xgf_spid->thread_name,
							xgf_spid_iter->thread_name, 16)) {
						xgf_free(new_xgf_spid);
						ret = -ENOMEM;
						put_task_struct(sib);
						goto out;
					}
					new_xgf_spid->thread_name[15] = '\0';

					new_xgf_spid->pid = gtsk->pid;
					new_xgf_spid->rpid = render->render;
					new_xgf_spid->tid = sib->pid;
					new_xgf_spid->bufID = render->bufID;
					new_xgf_spid->action = xgf_spid_iter->action;
					hlist_add_head(&new_xgf_spid->hlist, &xgf_wspid_list);
					xgf_wspid_list_length++;
				}
			}
			put_task_struct(sib);
		}
out:
		put_task_struct(gtsk);
	}
	rcu_read_unlock();
	return ret;
}

static void xgf_reset_render_sector(struct xgf_render *render)
{
	struct hlist_node *s, *p;
	struct xgf_render_sector *sect_iter;
	struct xgf_pid_rec *pids_iter;

	xgf_lockprove(__func__);

	hlist_for_each_entry_safe(sect_iter, s, &render->sector_head, hlist) {
		hlist_for_each_entry_safe(pids_iter, p,
				&sect_iter->path_head, hlist) {
			hlist_del(&pids_iter->hlist);
			xgf_free(pids_iter);
		}
		INIT_HLIST_HEAD(&sect_iter->path_head);

		hlist_del(&sect_iter->hlist);
		xgf_free(sect_iter);
	}
	INIT_HLIST_HEAD(&render->sector_head);
	render->sector_nr = 0;
}

static void xgf_reset_render_hw_list(struct xgf_render *render)
{
	struct hlist_node *h;
	struct xgf_hw_rec *hw_iter;

	xgf_lockprove(__func__);

	hlist_for_each_entry_safe(hw_iter, h, &render->hw_head, hlist) {
		hlist_del(&hw_iter->hlist);
		xgf_free(hw_iter);
	}
	INIT_HLIST_HEAD(&render->hw_head);
}

static void xgf_clean_hw_events(void)
{
	struct xgf_hw_event *iter;
	struct hlist_node *t;

	xgf_lockprove(__func__);

	hlist_for_each_entry_safe(iter, t, &xgf_hw_events, hlist) {
		hlist_del(&iter->hlist);
		xgf_free(iter);
	}
}

void xgf_clean_deps_list(struct xgf_render *render, int pos)
{
	struct xgf_dep *iter;

	xgf_lockprove(__func__);

	if (pos == INNER_DEPS) {
		while (!RB_EMPTY_ROOT(&render->deps_list)) {
			iter = rb_entry(render->deps_list.rb_node,
						struct xgf_dep, rb_node);
			rb_erase(&iter->rb_node, &render->deps_list);
			xgf_free(iter);
		}
	}

	if (pos == OUTER_DEPS) {
		while (!RB_EMPTY_ROOT(&render->out_deps_list)) {
			iter = rb_entry(render->out_deps_list.rb_node,
						struct xgf_dep, rb_node);
			rb_erase(&iter->rb_node, &render->out_deps_list);
			xgf_free(iter);
		}
	}

	if (pos == PREVI_DEPS) {
		while (!RB_EMPTY_ROOT(&render->prev_deps_list)) {
			iter = rb_entry(render->prev_deps_list.rb_node,
						struct xgf_dep, rb_node);
			rb_erase(&iter->rb_node, &render->prev_deps_list);
			xgf_free(iter);
		}
	}
}
EXPORT_SYMBOL(xgf_clean_deps_list);

int xgf_dep_frames_mod(struct xgf_render *render, int pos)
{
	int ret = 0;
	int pre_dep_frames;

	xgf_lockprove(__func__);

	pre_dep_frames = render->dep_frames - 1;

	if (pos == PREVI_DEPS) {
		if (render->frame_count == 0)
			ret = INT_MAX%pre_dep_frames;
		else
			ret = (render->frame_count - 1)%pre_dep_frames;
	} else
		ret = render->frame_count%pre_dep_frames;

	return ret;
}
EXPORT_SYMBOL(xgf_dep_frames_mod);

struct xgf_dep *xgf_get_dep(
	pid_t tid, struct xgf_render *render, int pos, int force)
{
	struct rb_root *r = NULL;
	struct rb_node **p = NULL;
	struct rb_node *parent = NULL;
	struct xgf_dep *xd = NULL;
	pid_t tp;

	xgf_lockprove(__func__);

	switch (pos) {
	case INNER_DEPS:
		p = &render->deps_list.rb_node;
		r = &render->deps_list;
		break;

	case OUTER_DEPS:
		p = &render->out_deps_list.rb_node;
		r = &render->out_deps_list;
		break;

	case PREVI_DEPS:
		p = &render->prev_deps_list.rb_node;
		r = &render->prev_deps_list;
		break;

	default:
		return NULL;
	}

	while (*p) {
		parent = *p;
		xd = rb_entry(parent, struct xgf_dep, rb_node);

		tp = xd->tid;
		if (tid < tp)
			p = &(*p)->rb_left;
		else if (tid > tp)
			p = &(*p)->rb_right;
		else
			return xd;
	}

	if (!force)
		return NULL;

	xd = xgf_alloc(sizeof(*xd));

	if (!xd)
		return NULL;

	xd->tid = tid;
	xd->render_dep = 1;
	xd->frame_idx = xgf_dep_frames_mod(render, pos);

	rb_link_node(&xd->rb_node, parent, p);
	rb_insert_color(&xd->rb_node, r);

	return xd;
}
EXPORT_SYMBOL(xgf_get_dep);

static struct xgf_hw_rec *xgf_get_hw_rec(int event_type,
	unsigned long long mid, struct xgf_render *render, int force)
{
	struct xgf_hw_rec *iter;
	struct xgf_hw_rec *xhr = NULL;

	xgf_lockprove(__func__);

	hlist_for_each_entry(iter, &render->hw_head, hlist) {
		if (iter->event_type != event_type)
			continue;

		if (iter->mid != mid)
			continue;

		if (iter)
			xhr = iter;

		return xhr;
	}

	if (!force)
		return NULL;

	xhr = xgf_alloc(sizeof(*xhr));

	if (!xhr)
		return NULL;

	xhr->event_type = event_type;
	xhr->hw_type = PER_FRAME;
	xhr->mid = mid;

	hlist_add_head(&xhr->hlist, &render->hw_head);

	return xhr;
}

static void xgf_hw_event_update(unsigned long long max_ts,
	unsigned long long min_ts, int rpid, struct xgf_render *render)
{
	struct xgf_hw_event *iter;
	struct hlist_node *t;
	struct xgf_dep *xd;
	struct xgf_hw_rec *xhr;

	xgf_lockprove(__func__);

	hlist_for_each_entry_safe(iter, t, &xgf_hw_events, hlist) {
		if (!iter->tail_ts || iter->tail_ts > max_ts
				|| iter->tail_ts < min_ts)
			continue;

		xd = xgf_get_dep(iter->tid, render, INNER_DEPS, 0);
		if (!xd)
			continue;

		iter->render = rpid;
		iter->valid = 1;

		iter->event_index = render->frame_count;

		xhr = xgf_get_hw_rec(iter->event_type, iter->mid, render, 1);
	}
}

static int xgf_valid_hw_index(int check_index, int current_index)
{
	int ret = 0;
	int lower_bound = current_index - HW_MONITER_WINDOW + 1;
	int invert_bound;

	if (check_index < 0 || current_index < 0)
		return ret;

	if (unlikely(lower_bound < 0)) {
		if (check_index >= 0 && check_index <= current_index)
			ret = 1;

		invert_bound = INT_MAX + lower_bound;
		if (check_index > invert_bound)
			ret = 1;
	} else {
		if (check_index <= current_index && check_index >= lower_bound)
			ret = 1;
	}

	return ret;
}

static int xgf_is_valid_hw_event(int rpid, int event_type,
				int index, struct xgf_hw_event *event)
{
	if (event->event_index == -1 || event->event_type != event_type)
		return 0;

	if (event->render != rpid || !event->valid)
		return 0;

	if (!xgf_valid_hw_index(event->event_index, index))
		return 0;

	return 1;
}

static int xgf_hw_index_distance(int input_index, int current_index)
{
	int ret = 0;
	int lower_bound = current_index - HW_MONITER_WINDOW + 1;
	int invert_bound;

	if (input_index < 0 || current_index < 0)
		return ret;

	if (unlikely(lower_bound < 0)) {
		invert_bound = INT_MAX + lower_bound;

		if (input_index <= current_index)
			ret = current_index - input_index + 1;
		else if (input_index >= invert_bound)
			ret = (INT_MAX - input_index + 1) + (current_index + 1);
	} else
		ret = current_index - input_index + 1;

	return ret;
}

static int xgf_hw_type(int rpid, struct xgf_render *render)
{
	int event, curr_index, stored_count, valid_count, t_count;
	int level;
	struct xgf_hw_rec *hr_iter;
	struct hlist_node *hr;
	struct xgf_hw_event *he_iter;
	struct hlist_node *he;

	xgf_lockprove(__func__);

	for (event = 0; event < HW_EVENT_NUM; event++) {
		curr_index = render->frame_count;

		hlist_for_each_entry_safe(hr_iter, hr,
						&render->hw_head, hlist) {

			if (hr_iter->event_type != event)
				continue;

			valid_count = 0;
			stored_count = 0;
			level = 0;

			hlist_for_each_entry_safe(he_iter, he,
							&xgf_hw_events, hlist) {

				if (hr_iter->mid != he_iter->mid)
					continue;

				if (!xgf_is_valid_hw_event(rpid,
						event, curr_index, he_iter))
					continue;

				t_count = xgf_hw_index_distance(
					he_iter->event_index, curr_index);

				if (t_count > stored_count)
					stored_count = t_count;

				valid_count++;
			}
			xgf_trace("xgf hw type valid_count:%d stored_count:%d",
						valid_count, stored_count);

			if (valid_count > 0 && stored_count > 0) {
				level = (valid_count*10)/stored_count;
				if (level >= HW_MONITER_LEVEL)
					hr_iter->hw_type = PER_FRAME;
				else
					hr_iter->hw_type = CRO_FRAME;
			} else {
				if (stored_count > 0)
					hr_iter->hw_type = BACKGROUND;
				else {
					hlist_del(&hr_iter->hlist);
					xgf_free(hr_iter);
				}
			}
		}
	}

	return 1;
}

int xgf_hw_events_update(int rpid, struct xgf_render *render)
{
	int ret = 0;
	unsigned long long min_ts, max_ts;
	struct xgf_hw_event *iter;
	struct hlist_node *t, *p, *s;
	struct xgf_pid_rec *pids_iter;
	struct xgf_render_sector *xrs;
	struct xgf_hw_rec *xhr;

	xgf_lockprove(__func__);

	max_ts = render->curr_ts;
	min_ts = render->prev_ts;

	xgf_hw_event_update(max_ts, min_ts, rpid, render);

	ret = xgf_hw_type(rpid, render);

	/* ignore run time calculate when cross frame */
	hlist_for_each_entry_safe(iter, t, &xgf_hw_events, hlist) {
		if (!iter->tail_ts || !iter->valid
			|| iter->tail_ts > max_ts || iter->tail_ts < min_ts)
			continue;

		hlist_for_each_entry_safe(xrs, s, &render->sector_head, hlist) {
			if (iter->tail_ts > xrs->tail_ts
				|| iter->tail_ts < xrs->head_ts)
				continue;

			hlist_for_each_entry_safe(pids_iter, p,
				&xrs->path_head, hlist) {
				if (pids_iter->pid == iter->tid) {
					xhr = xgf_get_hw_rec(iter->event_type,
					iter->mid, render, 0);
					if (!xhr)
						continue;

					if (xhr->hw_type == CRO_FRAME)
						xrs->counted = 0;
				}
			}
		}
	}

	return ret;
}
EXPORT_SYMBOL(xgf_hw_events_update);

static void xgf_hw_event_begin(int event_type, int tid,
				unsigned long long mid)
{
	struct xgf_hw_event *event;
	unsigned long long now_ts = xgf_get_time();

	xgf_lockprove(__func__);

	event = xgf_alloc(sizeof(*event));

	if (event == NULL)
		return;

	event->event_index = -1;
	event->render = 0;
	event->valid = 0;
	event->event_type = event_type;
	event->head_ts = now_ts;
	event->tid = tid;
	event->mid = mid;
	event->tail_ts = 0;

	hlist_add_head(&event->hlist, &xgf_hw_events);
}

static int xgf_hw_event_end(int event_type, int tid,
				unsigned long long mid)
{
	struct xgf_hw_event *event;
	struct xgf_hw_rec *xhr;
	struct xgf_render *r_iter;
	struct hlist_node *tmp, *r_tmp;
	unsigned long long now_ts = xgf_get_time();
	int ret = PER_FRAME;

	xgf_lockprove(__func__);

	hlist_for_each_entry_safe(event, tmp, &xgf_hw_events, hlist) {
		if (event->tid != tid || event->tail_ts)
			continue;

		event->tail_ts = now_ts;
	}

	hlist_for_each_entry_safe(r_iter, r_tmp, &xgf_renders, hlist) {
		xhr = xgf_get_hw_rec(event_type, mid, r_iter, 0);

		if (xhr) {
			ret = xhr->hw_type;
			break;
		}
	}

	return ret;
}

static int xgf_hw_event_collect(int event_type, int tid,
				unsigned long long mid, int cmd)
{
	int ret = PER_FRAME;

	xgf_lock(__func__);

	if (!xgf_is_enable()) {
		xgf_unlock(__func__);
		return ret;
	}

	switch (cmd) {
	case 1:
		xgf_hw_event_begin(event_type, tid, mid);
		break;

	case 0:
	default:
		ret = xgf_hw_event_end(event_type, tid, mid);
		break;
	}

	xgf_unlock(__func__);

	return ret;
}

static int xgf_get_render(pid_t rpid, unsigned long long bufID,
	struct xgf_render **ret, int force, int hwui_flag)
{
	struct xgf_render *iter;

	xgf_lockprove(__func__);

	hlist_for_each_entry(iter, &xgf_renders, hlist) {
		if (iter->render != rpid)
			continue;

		if (iter->bufID != bufID)
			continue;

		if (ret)
			*ret = iter;
		return 0;
	}

	if (!force)
		return -EINVAL;

	iter = xgf_alloc(sizeof(*iter));

	if (!iter)
		return -ENOMEM;

	{
		struct task_struct *tsk;

		rcu_read_lock();
		tsk = find_task_by_vpid(rpid);
		if (tsk)
			get_task_struct(tsk);
		rcu_read_unlock();

		if (!tsk) {
			xgf_free(iter);
			return -EINVAL;
		}

		iter->parent = tsk->tgid;
		iter->render = rpid;
		put_task_struct(tsk);

		iter->bufID = bufID;
		iter->sector_nr = 0;
		iter->curr_index = 0;
		iter->curr_ts = 0;
		iter->prev_index = 0;
		iter->prev_ts = 0;
		iter->event_count = 0;
		iter->frame_count = 0;
		iter->u_wake_r = 0;
		iter->u_wake_r_count = 0;
		iter->queue.start_ts = 0;
		iter->queue.end_ts = 0;
		iter->deque.start_ts = 0;
		iter->deque.end_ts = 0;
		iter->ema_runtime = 0;
		iter->pre_u_runtime = 0;
		iter->u_avg_runtime = 0;
		iter->u_runtime_sd = 0;
		iter->u_runtime_idx = 0;
		iter->spid = 0;
		iter->dep_frames = xgf_prev_dep_frames;
		iter->hwui_flag = hwui_flag;
	}

	INIT_HLIST_HEAD(&iter->sector_head);
	INIT_HLIST_HEAD(&iter->hw_head);
	if (!xgf_get_dep(rpid, iter, OUTER_DEPS, 1)) {
		xgf_free(iter);
		return -ENOMEM;
	}
	hlist_add_head(&iter->hlist, &xgf_renders);

	if (ret)
		*ret = iter;
	return 0;
}

static inline int xgf_ull_multi_overflow(
	unsigned long long multiplicand, int multiplier)
{
	int ret = 0;
	unsigned long long div_after_multi;

	div_after_multi = div_u64((multiplicand*multiplier), multiplier);
	if (multiplicand != div_after_multi)
		ret = 1;

	return ret;
}

static inline unsigned long long xgf_runtime_pro_rata(
	unsigned long long val, int dividend, int divisor)
{
	unsigned long long ret = 0;

	if (xgf_ull_multi_overflow(val, dividend))
		ret = div_u64(ULLONG_MAX, divisor);
	else
		ret = div_u64((val*dividend), divisor);

	return ret;
}

static inline unsigned long long xgf_ema_cal(
	unsigned long long curr, unsigned long long prev)
{
	unsigned long long ret = 0;
	unsigned long long curr_new, prev_new;
	int dividend = READ_ONCE(xgf_ema_dividend);

	if (!prev) {
		ret = curr;
		return ret;
	}

	if (dividend >= EMA_DIVISOR || dividend < 1)
		dividend = EMA_DIVIDEND;

	curr_new = xgf_runtime_pro_rata(curr, dividend, EMA_DIVISOR);
	prev_new =
		xgf_runtime_pro_rata(prev, EMA_DIVISOR - dividend, EMA_DIVISOR);

	if (prev_new > (ULLONG_MAX - curr_new))
		ret = ULLONG_MAX; /* overflow */
	else
		ret = curr_new + prev_new;

	return ret;
}

static void xgf_add_pid2prev_dep(struct xgf_render *render, int tid);
static int xgf_tid_overlap(int tid, int rpid, int uboost);

struct xgf_runtime_snapshot {
	int count;
	struct {
		pid_t pid;
		u64 start_time;
		u64 runtime;
	} tasks[256];
};

static u64 xgf_runtime_delta(struct task_struct *t, pid_t pid,
			     const struct xgf_runtime_snapshot *prev,
			     struct xgf_runtime_snapshot *next)
{
	u64 runtime = READ_ONCE(t->se.sum_exec_runtime);
	u64 start_time = READ_ONCE(t->start_time);
	int i;

	if (next->count == ARRAY_SIZE(next->tasks))
		return 0;

	i = next->count++;
	next->tasks[i].pid = pid;
	next->tasks[i].start_time = start_time;
	next->tasks[i].runtime = runtime;

	for (i = 0; i < prev->count; i++) {
		if (prev->tasks[i].pid == pid &&
		    prev->tasks[i].start_time == start_time) {
			if (runtime < prev->tasks[i].runtime)
				return 0;
			return runtime - prev->tasks[i].runtime;
		}
	}
	return 0;
}

static void xgf_add_sibling_deps(struct xgf_render *render,
				 const struct xgf_runtime_snapshot *prev,
				 struct xgf_runtime_snapshot *next)
{
	struct task_struct *leader, *t;
	struct xgf_render *iter;
	pid_t top_tids[4] = { 0 };
	u64 top_deltas[4] = { 0 };
	int i;

	rcu_read_lock();
	leader = find_task_by_vpid(render->parent);
	if (leader) {
		for_each_thread (leader, t) {
			pid_t tid = READ_ONCE(t->pid);
			u64 delta;

			if (tid == render->render ||
			    xgf_tid_overlap(tid, render->render, 0))
				continue;

			delta = xgf_runtime_delta(t, tid, prev, next);
			if (delta <= NSEC_PER_MSEC)
				continue;

			for (i = 0; i < ARRAY_SIZE(top_tids); i++) {
				if (delta > top_deltas[i]) {
					swap(delta, top_deltas[i]);
					swap(tid, top_tids[i]);
				}
			}
		}
	}
	rcu_read_unlock();

	iter = render;
	hlist_for_each_entry_from (iter, hlist) {
		if (iter->parent != render->parent)
			continue;
		for (i = 0; i < ARRAY_SIZE(top_tids) && top_deltas[i]; i++)
			xgf_get_dep(top_tids[i], iter, OUTER_DEPS, 1);
	}
}

void fpsgo_create_render_dep(void)
{
	static struct xgf_runtime_snapshot snapshots[2];
	static int slot;
	struct xgf_render *render, *iter;

	xgf_lock(__func__);
	snapshots[slot ^ 1].count = 0;
	hlist_for_each_entry (render, &xgf_renders, hlist) {
		xgf_clean_deps_list(render, OUTER_DEPS);
		xgf_get_dep(render->render, render, OUTER_DEPS, 1);
		if (render->parent > 0)
			xgf_add_pid2prev_dep(render, render->parent);
		if (render->spid > 0)
			xgf_add_pid2prev_dep(render, render->spid);
	}

	/* All renders in a group must use the same sampling interval. */
	hlist_for_each_entry (render, &xgf_renders, hlist) {
		hlist_for_each_entry (iter, &xgf_renders, hlist) {
			if (iter->parent == render->parent)
				break;
		}
		if (iter == render && render->parent > 0)
			xgf_add_sibling_deps(render, &snapshots[slot],
					     &snapshots[slot ^ 1]);
	}
	slot ^= 1;
	xgf_unlock(__func__);
}

void fpsgo_update_render_dep(struct task_struct *p)
{
	struct xgf_render *render;
	struct xgf_dep *dep;
	struct hlist_node *node;

	if (!p || p->pid <= 0)
		return;

	xgf_lock(__func__);
	hlist_for_each_entry_safe(render, node, &xgf_renders, hlist) {
		if (render->parent != p->tgid || render->render == p->pid)
			continue;
		dep = xgf_get_dep(p->pid, render, INNER_DEPS, 1);
		if (dep)
			dep->frame_idx = xgf_dep_frames_mod(render, INNER_DEPS);
	}
	xgf_unlock(__func__);
}


void xgf_igather_timer(const void * const timer, int fire) {}

void xgf_epoll_igather_timer(
	const void * const timer, ktime_t *expires, int fire)
{}

int xgf_uboost_case(struct xgf_render *render)
{
	int quarter, ret = 0, shift = 2;

	quarter = render->frame_count >> shift;
	if (quarter < render->u_wake_r_count)
		ret = 1;

	return ret;
}

static void xgf_add_pid2prev_dep(struct xgf_render *render, int tid)
{
	struct xgf_dep *xd;
	int curr_frame_index;

	if (!tid || !render || tid < 0)
		return;

	curr_frame_index = xgf_dep_frames_mod(render, PREVI_DEPS);
	xd = xgf_get_dep(tid, render, PREVI_DEPS, 0);
	if (xd)
		xd->frame_idx = curr_frame_index;
	else
		xd = xgf_get_dep(tid, render, PREVI_DEPS, 1);
}

static void xgf_wspid_list_add2prev(struct xgf_render *render)
{
	struct xgf_spid *xgf_spid_iter;
	struct hlist_node *t;

	xgf_lockprove(__func__);

	hlist_for_each_entry_safe(xgf_spid_iter, t, &xgf_wspid_list, hlist) {
		if (xgf_spid_iter->rpid == render->render
			&& xgf_spid_iter->bufID == render->bufID)
			xgf_add_pid2prev_dep(render, xgf_spid_iter->tid);
	}
}

int uboost2xgf_get_info(int pid, unsigned long long bufID,
	unsigned long long *timer_period, int *frame_idx)
{
	int ret = 0;
	int multiplier = READ_ONCE(xgf_stddev_multi);
	unsigned long long adjustment;
	struct xgf_render *render_iter;
	struct hlist_node *n;

	if (!xgf_uboost || !pid)
		goto out;

	xgf_lock(__func__);

	hlist_for_each_entry_safe(render_iter, n, &xgf_renders, hlist) {
		if (render_iter->render != pid)
			continue;

		if (render_iter->bufID != bufID)
			continue;

		if (!xgf_uboost_case(render_iter))
			continue;

		*frame_idx = render_iter->frame_count;

		fpsgo_systrace_c_xgf(render_iter->render,
			render_iter->bufID, render_iter->u_avg_runtime, "ub_avg");
		fpsgo_systrace_c_xgf(render_iter->render,
			render_iter->bufID, render_iter->u_runtime_sd, "ub_stddev");

		if (multiplier < 0 ||
		    check_mul_overflow(render_iter->u_runtime_sd,
				       (unsigned long long)multiplier,
				       &adjustment) ||
		    check_add_overflow(render_iter->u_avg_runtime, adjustment,
				       timer_period))
			*timer_period = 0;
		else
			ret = 1;
	}

	xgf_unlock(__func__);

out:
	return ret;
}

static int xgf_tid_overlap(int tid, int rpid, int uboost)
{
	int ret = 0;
	struct xgf_render *render_iter;
	struct hlist_node *n;

	if (tid <= 0 || tid == rpid || uboost)
		goto out;

	hlist_for_each_entry_safe(render_iter, n, &xgf_renders, hlist) {
		if (render_iter->render == rpid)
			continue;

		if (render_iter->render == tid || render_iter->parent == tid) {
			ret = 1;
			goto out;
		}
	}
out:
	return ret;
}

int has_xgf_dep(pid_t tid)
{
	struct xgf_dep *out_xd, *prev_xd;
	struct xgf_render *render_iter;
	struct hlist_node *n;
	pid_t query_tid;
	int ret = 0;

	xgf_lock(__func__);

	query_tid = tid;

	hlist_for_each_entry_safe(render_iter, n, &xgf_renders, hlist) {

		/* prevent minitop release ceil at sp sub condition */
		if (xgf_spid_sub && READ_ONCE(xgf_sp_name_id) == 1 &&
		    query_tid && query_tid == render_iter->spid) {
			ret = 1;
			break;
		}

		out_xd = xgf_get_dep(query_tid, render_iter, OUTER_DEPS, 0);
		prev_xd = xgf_get_dep(query_tid, render_iter, PREVI_DEPS, 0);

		if (!out_xd && !prev_xd)
			continue;

		if ((out_xd && out_xd->render_dep)
			|| (prev_xd && prev_xd->render_dep))
			ret = 1;

		if (ret)
			break;
	}

	xgf_unlock(__func__);
	return ret;
}

int gbe2xgf_get_dep_list_num(int pid, unsigned long long bufID)
{
	struct xgf_render *render_iter;
	struct hlist_node *n;
	struct rb_node *out_rbn;
	struct rb_node *pre_rbn;
	struct xgf_dep *out_iter;
	struct xgf_dep *pre_iter;
	int counts = 0;
	int xgf_r_uboost = 0;

	if (!pid)
		goto out;

	xgf_lock(__func__);

	hlist_for_each_entry_safe(render_iter, n, &xgf_renders, hlist) {
		xgf_r_uboost = 0;

		if (render_iter->render != pid)
			continue;

		if (render_iter->bufID != bufID)
			continue;

		xgf_r_uboost = xgf_uboost_case(render_iter);
		if (xgf_r_uboost && xgf_uboost)
			xgf_add_pid2prev_dep(render_iter, render_iter->parent);

		if (render_iter->spid)
			xgf_add_pid2prev_dep(render_iter, render_iter->spid);

		if (xgf_cfg_spid)
			xgf_wspid_list_add2prev(render_iter);

		out_rbn = rb_first(&render_iter->out_deps_list);
		pre_rbn = rb_first(&render_iter->prev_deps_list);

		while (out_rbn != NULL && pre_rbn != NULL) {
			out_iter = rb_entry(out_rbn, struct xgf_dep, rb_node);
			pre_iter = rb_entry(pre_rbn, struct xgf_dep, rb_node);

			if (out_iter->tid < pre_iter->tid) {
				if (out_iter->render_dep
					&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost))
					counts++;
				out_rbn = rb_next(out_rbn);
			} else if (out_iter->tid > pre_iter->tid) {
				if (pre_iter->render_dep
					&& !xgf_tid_overlap(pre_iter->tid, pid, xgf_r_uboost))
					counts++;
				pre_rbn = rb_next(pre_rbn);
			} else {
				if ((out_iter->render_dep || pre_iter->render_dep)
					&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost))
					counts++;
				out_rbn = rb_next(out_rbn);
				pre_rbn = rb_next(pre_rbn);
			}
		}

		while (out_rbn != NULL) {
			out_iter = rb_entry(out_rbn, struct xgf_dep, rb_node);
			if (out_iter->render_dep
				&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost))
				counts++;
			out_rbn = rb_next(out_rbn);
		}

		while (pre_rbn != NULL) {
			pre_iter = rb_entry(pre_rbn, struct xgf_dep, rb_node);
			if (pre_iter->render_dep
				&& !xgf_tid_overlap(pre_iter->tid, pid, xgf_r_uboost))
				counts++;
			pre_rbn = rb_next(pre_rbn);
		}
	}

	xgf_unlock(__func__);

out:
	return counts;
}


int fpsgo_fbt2xgf_get_dep_list_num(int pid, unsigned long long bufID)
{
	struct xgf_render *render_iter;
	struct hlist_node *n;
	struct rb_node *out_rbn;
	struct rb_node *pre_rbn;
	struct xgf_dep *out_iter;
	struct xgf_dep *pre_iter;
	int counts = 0;
	int xgf_r_uboost = 0;

	if (!pid)
		goto out;

	xgf_lock(__func__);

	hlist_for_each_entry_safe(render_iter, n, &xgf_renders, hlist) {
		xgf_r_uboost = 0;

		if (render_iter->render != pid)
			continue;

		if (render_iter->bufID != bufID)
			continue;

		xgf_r_uboost = xgf_uboost_case(render_iter);
		if (xgf_r_uboost && xgf_uboost)
			xgf_add_pid2prev_dep(render_iter, render_iter->parent);

		if (render_iter->spid)
			xgf_add_pid2prev_dep(render_iter, render_iter->spid);

		if (xgf_cfg_spid)
			xgf_wspid_list_add2prev(render_iter);

		out_rbn = rb_first(&render_iter->out_deps_list);
		pre_rbn = rb_first(&render_iter->prev_deps_list);

		while (out_rbn != NULL && pre_rbn != NULL) {
			out_iter = rb_entry(out_rbn, struct xgf_dep, rb_node);
			pre_iter = rb_entry(pre_rbn, struct xgf_dep, rb_node);

			if (out_iter->tid < pre_iter->tid) {
				if (out_iter->render_dep
					&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost))
					counts++;
				out_rbn = rb_next(out_rbn);
			} else if (out_iter->tid > pre_iter->tid) {
				if (pre_iter->render_dep
					&& !xgf_tid_overlap(pre_iter->tid, pid, xgf_r_uboost))
					counts++;
				pre_rbn = rb_next(pre_rbn);
			} else {
				if ((out_iter->render_dep || pre_iter->render_dep)
					&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost))
					counts++;
				out_rbn = rb_next(out_rbn);
				pre_rbn = rb_next(pre_rbn);
			}
		}

		while (out_rbn != NULL) {
			out_iter = rb_entry(out_rbn, struct xgf_dep, rb_node);
			if (out_iter->render_dep
				&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost))
				counts++;
			out_rbn = rb_next(out_rbn);
		}

		while (pre_rbn != NULL) {
			pre_iter = rb_entry(pre_rbn, struct xgf_dep, rb_node);
			if (pre_iter->render_dep
				&& !xgf_tid_overlap(pre_iter->tid, pid, xgf_r_uboost))
				counts++;
			pre_rbn = rb_next(pre_rbn);
		}
	}

	xgf_unlock(__func__);

out:
	return counts;
}

int gbe2xgf_get_dep_list(int pid, int count,
	struct gbe_runtime *arr, unsigned long long bufID)
{
	struct xgf_render *render_iter;
	struct hlist_node *n;
	struct rb_node *out_rbn;
	struct rb_node *pre_rbn;
	struct xgf_dep *out_iter;
	struct xgf_dep *pre_iter;
	int index = 0;
	int xgf_r_uboost = 0;

	if (!pid || !count)
		return 0;

	xgf_lock(__func__);

	hlist_for_each_entry_safe(render_iter, n, &xgf_renders, hlist) {
		xgf_r_uboost = 0;

		if (render_iter->render != pid)
			continue;

		if (render_iter->bufID != bufID)
			continue;

		xgf_r_uboost = xgf_uboost_case(render_iter);
		if (xgf_r_uboost && xgf_uboost)
			xgf_add_pid2prev_dep(render_iter, render_iter->parent);

		if (render_iter->spid)
			xgf_add_pid2prev_dep(render_iter, render_iter->spid);

		if (xgf_cfg_spid)
			xgf_wspid_list_add2prev(render_iter);

		out_rbn = rb_first(&render_iter->out_deps_list);
		pre_rbn = rb_first(&render_iter->prev_deps_list);

		while (out_rbn != NULL && pre_rbn != NULL) {
			out_iter = rb_entry(out_rbn, struct xgf_dep, rb_node);
			pre_iter = rb_entry(pre_rbn, struct xgf_dep, rb_node);

			if (out_iter->tid < pre_iter->tid) {
				if (out_iter->render_dep && index < count
					&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost)) {
					arr[index].pid = out_iter->tid;
					index++;
				}
				out_rbn = rb_next(out_rbn);
			} else if (out_iter->tid > pre_iter->tid) {
				if (pre_iter->render_dep && index < count
					&& !xgf_tid_overlap(pre_iter->tid, pid, xgf_r_uboost)) {
					arr[index].pid = pre_iter->tid;
					index++;
				}
				pre_rbn = rb_next(pre_rbn);
			} else {
				if ((out_iter->render_dep || pre_iter->render_dep)
					&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost)
					&& index < count) {
					arr[index].pid = out_iter->tid;
					index++;
				}
				out_rbn = rb_next(out_rbn);
				pre_rbn = rb_next(pre_rbn);
			}
		}

		while (out_rbn != NULL) {
			out_iter = rb_entry(out_rbn, struct xgf_dep, rb_node);
			if (out_iter->render_dep && index < count
				&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost)) {
				arr[index].pid = out_iter->tid;
				index++;
			}
			out_rbn = rb_next(out_rbn);
		}

		while (pre_rbn != NULL) {
			pre_iter = rb_entry(pre_rbn, struct xgf_dep, rb_node);
			if (pre_iter->render_dep && index < count
				&& !xgf_tid_overlap(pre_iter->tid, pid, xgf_r_uboost)) {
				arr[index].pid = pre_iter->tid;
				index++;
			}
			pre_rbn = rb_next(pre_rbn);
		}
	}

	xgf_unlock(__func__);

	return index;
}


int fpsgo_fbt2xgf_get_dep_list(int pid, int count,
	struct fpsgo_loading *arr, unsigned long long bufID)
{
	struct xgf_render *render_iter;
	struct hlist_node *n;
	struct rb_node *out_rbn;
	struct rb_node *pre_rbn;
	struct xgf_dep *out_iter;
	struct xgf_dep *pre_iter;
	int index = 0;
	int xgf_r_uboost = 0;

	if (!pid || !count)
		return 0;

	xgf_lock(__func__);

	hlist_for_each_entry_safe(render_iter, n, &xgf_renders, hlist) {
		xgf_r_uboost = 0;

		if (render_iter->render != pid)
			continue;

		if (render_iter->bufID != bufID)
			continue;

		xgf_r_uboost = xgf_uboost_case(render_iter);
		if (xgf_r_uboost && xgf_uboost)
			xgf_add_pid2prev_dep(render_iter, render_iter->parent);

		if (render_iter->spid)
			xgf_add_pid2prev_dep(render_iter, render_iter->spid);

		if (xgf_cfg_spid)
			xgf_wspid_list_add2prev(render_iter);

		out_rbn = rb_first(&render_iter->out_deps_list);
		pre_rbn = rb_first(&render_iter->prev_deps_list);

		while (out_rbn != NULL && pre_rbn != NULL) {
			out_iter = rb_entry(out_rbn, struct xgf_dep, rb_node);
			pre_iter = rb_entry(pre_rbn, struct xgf_dep, rb_node);

			if (out_iter->tid < pre_iter->tid) {
				if (out_iter->render_dep && index < count
					&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost)) {
					arr[index].pid = out_iter->tid;
					index++;
				}
				out_rbn = rb_next(out_rbn);
			} else if (out_iter->tid > pre_iter->tid) {
				if (pre_iter->render_dep && index < count
					&& !xgf_tid_overlap(pre_iter->tid, pid, xgf_r_uboost)) {
					arr[index].pid = pre_iter->tid;
					index++;
				}
				pre_rbn = rb_next(pre_rbn);
			} else {
				if ((out_iter->render_dep || pre_iter->render_dep)
					&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost)
					&& index < count) {
					arr[index].pid = out_iter->tid;
					index++;
				}
				out_rbn = rb_next(out_rbn);
				pre_rbn = rb_next(pre_rbn);
			}
		}

		while (out_rbn != NULL) {
			out_iter = rb_entry(out_rbn, struct xgf_dep, rb_node);
			if (out_iter->render_dep && index < count
				&& !xgf_tid_overlap(out_iter->tid, pid, xgf_r_uboost)) {
				arr[index].pid = out_iter->tid;
				index++;
			}
			out_rbn = rb_next(out_rbn);
		}

		while (pre_rbn != NULL) {
			pre_iter = rb_entry(pre_rbn, struct xgf_dep, rb_node);
			if (pre_iter->render_dep && index < count
				&& !xgf_tid_overlap(pre_iter->tid, pid, xgf_r_uboost)) {
				arr[index].pid = pre_iter->tid;
				index++;
			}
			pre_rbn = rb_next(pre_rbn);
		}
	}

	xgf_unlock(__func__);

	return index;
}

static void xgf_free_render(struct xgf_render *render)
{
	xgf_clean_deps_list(render, INNER_DEPS);
	xgf_clean_deps_list(render, OUTER_DEPS);
	xgf_clean_deps_list(render, PREVI_DEPS);
	xgf_reset_render_sector(render);
	xgf_reset_render_hw_list(render);
	xgf_render_reset_wspid_list(render);
	hlist_del(&render->hlist);
	xgf_free(render);
}

void xgf_reset_renders(void)
{
	struct xgf_render *r_iter;
	struct hlist_node *r_tmp;

	xgf_lockprove(__func__);

	xgf_reset_wspid_list();
	hlist_for_each_entry_safe (r_iter, r_tmp, &xgf_renders, hlist)
		xgf_free_render(r_iter);
	xgf_clean_hw_events();
}

void xgf_recycle_render(pid_t rpid, unsigned long long bufID)
{
	struct xgf_render *render;

	xgf_lock(__func__);
	if (!xgf_get_render(rpid, bufID, &render, 0, 0))
		xgf_free_render(render);
	xgf_unlock(__func__);
}
EXPORT_SYMBOL(xgf_recycle_render);

int xgf_open_target_lookup(pid_t pid, unsigned long long bufID,
			   unsigned long long queue_end_ts, int display_rate,
			   int *target_fps, int *target_fps_margin)
{
	struct xgf_render *render;
	struct hlist_node *node;
	int ret = -ENOENT;

	xgf_lock(__func__);
	hlist_for_each_entry_safe(render, node, &xgf_renders, hlist) {
		if (render->render != pid || render->bufID != bufID)
			continue;
		ret = xgf_open_target_state(render, queue_end_ts, display_rate,
					    target_fps, target_fps_margin);
		break;
	}
	xgf_unlock(__func__);
	return ret;
}
EXPORT_SYMBOL(xgf_open_target_lookup);

void fpsgo_ctrl2xgf_nn_job_begin(unsigned int tid, unsigned long long mid)
{
	xgf_hw_event_collect(HW_AI, tid, mid, 1);
}

int fpsgo_ctrl2xgf_nn_job_end(unsigned int tid, unsigned long long mid)
{
	int hw_type = PER_FRAME;

	hw_type = xgf_hw_event_collect(HW_AI, tid, mid, 0);

	return hw_type;
}

static void xgf_enter_state_xchg(int enable)
{
	int ret = 0;

	if (enable != 0 && enable != 1) {
		ret = -1;
		goto out;
	}

	WARN_ON(!xgf_stat_xchg_fp);

	if (xgf_stat_xchg_fp)
		ret = xgf_stat_xchg_fp(enable);

out:
	xgf_trace("xgf k2ko xchg ret:%d enable:%d", ret, enable);
}

void notify_xgf_ko_ready(void)
{
	xgf_lock(__func__);

	xgf_ko_ready = 1;

	if (xgf_is_enable())
		xgf_enter_state_xchg(xgf_enable);

	xgf_unlock(__func__);
}
EXPORT_SYMBOL(notify_xgf_ko_ready);

void fpsgo_ctrl2xgf_switch_xgf(int val)
{
	xgf_lock(__func__);
	if (val != xgf_enable) {
		xgf_enable = val;

		xgf_reset_renders();

		if (xgf_ko_is_ready())
			xgf_enter_state_xchg(xgf_enable);
	}

	xgf_unlock(__func__);
}

void fpsgo_fstb2xgf_do_recycle(int fstb_active)
{
	unsigned long long now_ts = xgf_get_time();
	long long diff, check_period;
	int dep_frames;
	struct xgf_render *render;
	struct hlist_node *node;
	struct xgf_hw_event *hw_iter;
	struct hlist_node *hw_t;

	/* over 1 seconds since last check2recycle */
	check_period = NSEC_PER_SEC;
	diff = (long long)now_ts - (long long)last_check2recycle_ts;

	xgf_trace("xgf_do_recycle now:%llu last_check:%llu fstb_act:%d",
		now_ts, last_check2recycle_ts, fstb_active);

	xgf_lock(__func__);

	if (!fstb_active) {
		xgf_reset_renders();
		goto out;
	}

	/* Each new render uses dep_frames - 1 as a divisor. */
	dep_frames = READ_ONCE(xgf_dep_frames);
	if (dep_frames < XGF_DEP_FRAMES_MIN || dep_frames > XGF_DEP_FRAMES_MAX)
		dep_frames = XGF_DEP_FRAMES_MIN;
	if (xgf_prev_dep_frames != dep_frames) {
		xgf_prev_dep_frames = dep_frames;
		xgf_reset_renders();
		goto out;
	}

	if (diff < 0LL || diff < check_period)
		goto done;

	/* Match the base render timeout even while other clients stay active. */
	hlist_for_each_entry_safe (render, node, &xgf_renders, hlist) {
		diff = (long long)now_ts - (long long)render->queue.end_ts;
		if (diff > check_period)
			xgf_free_render(render);
	}

	hlist_for_each_entry_safe(hw_iter, hw_t, &xgf_hw_events, hlist) {
		diff = (long long)now_ts - (long long)hw_iter->head_ts;
		if (diff < check_period)
			continue;

		hlist_del(&hw_iter->hlist);
		xgf_free(hw_iter);
	}

out:
	last_check2recycle_ts = now_ts;
done:
	xgf_unlock(__func__);
}

static char *xgf_strcat(char *dest, const char *src,
	size_t buffersize, int *overflow)
{
	int i, j;
	int bufferbound = buffersize - 1;

	for (i = 0; dest[i] != '\0'; i++)
		;
	for (j = 0; src[j] != '\0'; j++) {
		if ((i+j) < bufferbound)
			dest[i+j] = src[j];

		if ((i+j) == bufferbound) {
			*overflow = 1;
			break;
		}
	}

	if (*overflow)
		dest[bufferbound] = '\0';
	else
		dest[i+j] = '\0';

	return dest;
}

static void xgf_log_trace(const char *fmt, ...)
{
	char log[1024];
	va_list args;
	int len;

	va_start(args, fmt);
	len = vsnprintf(log, sizeof(log), fmt, args);

	if (unlikely(len == 1024))
		log[1023] = '\0';
	va_end(args);
	trace_xgf_log(log);
}

static void xgf_print_debug_log(int rpid,
	struct xgf_render *render, unsigned long long runtime)
{
	char total_pid_list[1024] = {"\0"};
	char pid[20] = {"\0"};
	int overflow = 0;
	int len = 0;

	struct xgf_render_sector *xrs;
	struct hlist_node *s, *p;
	struct xgf_pid_rec *pids_iter;

	xgf_lockprove(__func__);

	hlist_for_each_entry_safe(xrs, s, &render->sector_head, hlist) {
		if (strlen(total_pid_list) == 0)
			len = snprintf(pid, sizeof(pid), "%d", xrs->sector_id);
		else
			len = snprintf(pid, sizeof(pid), "-%d", xrs->sector_id);

		if (len < 0 || len >= sizeof(pid))
			goto error;

		overflow = 0;
		xgf_strcat(total_pid_list, pid,
			sizeof(total_pid_list), &overflow);

		if (overflow)
			goto out;

		hlist_for_each_entry_safe(pids_iter, p,
			&xrs->path_head, hlist) {
			len = snprintf(pid, sizeof(pid), ",%d", pids_iter->pid);

			if (len < 0 || len >= sizeof(pid))
				goto error;

			overflow = 0;
			xgf_strcat(total_pid_list, pid,
				sizeof(total_pid_list), &overflow);
			if (overflow)
				goto out;
		}
	}

out:
	if (overflow)
		xgf_log_trace("xgf_debug_log(of) r:%d runtime:%llu pid_list:%s",
		rpid, runtime, total_pid_list);
	else
		xgf_log_trace("xgf_debug_log r:%d runtime:%llu pid_list:%s",
		rpid, runtime, total_pid_list);

	return;

error:
	xgf_log_trace("xgf_debug_log(pid of) r:%d runtime:%llu",
		rpid, runtime);
}

static int xgf_enter_est_runtime(int rpid, struct xgf_render *render,
	unsigned long long *runtime, unsigned long long ts)
{
	typeof(xgf_est_runtime_fp) estimate = READ_ONCE(xgf_est_runtime_fp);

	if (!estimate) {
		pr_warn_once("fpsgo: XGF runtime estimator unavailable\n");
		return -ENOENT;
	}

	return estimate(rpid, render, runtime, ts);
}

static void xgf_get_runtime(pid_t tid, u64 *runtime)
{
	struct task_struct *p;

	if (unlikely(!tid))
		return;

	rcu_read_lock();
	p = find_task_by_vpid(tid);
	if (!p) {
		xgf_trace(" %5d not found to erase", tid);
		rcu_read_unlock();
		return;
	}
	get_task_struct(p);
	rcu_read_unlock();

	*runtime = (u64)task_sched_runtime(p);
	put_task_struct(p);
}

static int xgf_get_spid(struct xgf_render *render)
{
	struct rb_root *r;
	struct rb_node *rbn;
	struct xgf_dep *iter;
	const char *name;
	bool by_runtime;
	int ret = 0;
	unsigned long long now_ts = xgf_get_time();
	long long diff, scan_period;
	unsigned long long spid_runtime, t_spid_runtime;

	xgf_lockprove(__func__);

	scan_period = READ_ONCE(xgf_spid_ck_period);
	if (scan_period > NSEC_PER_SEC || scan_period < 0)
		scan_period = NSEC_PER_SEC;

	diff = (long long)now_ts - (long long)last_update2spid_ts;

	if (diff < 0LL || diff < scan_period)
		return -1;

	/* reset and build spid list*/
	if (xgf_cfg_spid) {
		xgf_render_reset_wspid_list(render);
		xgf_render_setup_wspid_list(render);
	}

	/* The charp parameter owns its storage across scans. */
	by_runtime = READ_ONCE(xgf_sp_name_id) == 1;
	name = by_runtime ? SP_ALLOW_NAME2 : SP_ALLOW_NAME;

	spid_runtime = 0;

	if (render->spid && by_runtime)
		xgf_get_runtime(render->spid, &spid_runtime);

	r = &render->deps_list;
	for (rbn = rb_first(r); rbn != NULL; rbn = rb_next(rbn)) {
		struct task_struct *tsk;

		iter = rb_entry(rbn, struct xgf_dep, rb_node);

		rcu_read_lock();
		tsk = find_task_by_vpid(iter->tid);
		if (tsk)
			get_task_struct(tsk);
		rcu_read_unlock();

		if (tsk) {
			if ((tsk->tgid != render->parent)
				|| (task_pid_nr(tsk) == render->render))
				goto tsk_out;

			if (!strncmp(tsk->comm, name, strlen(name))) {
				if (by_runtime) {
					t_spid_runtime = (u64)task_sched_runtime(tsk);
					if (t_spid_runtime > spid_runtime)
						ret = task_pid_nr(tsk);
				} else
					ret = task_pid_nr(tsk);

				put_task_struct(tsk);
				goto out;
			}
tsk_out:
			put_task_struct(tsk);
		}
	}
out:
	last_update2spid_ts = now_ts;

	if (!ret && render->spid && by_runtime && spid_runtime)
		ret = render->spid;

	return ret;
}

static void xgf_update_u_runtime_list(struct xgf_render *render,
	unsigned long long prev_qe_ts, unsigned long long qe_ts,
	unsigned long long pprev_u_runtime, unsigned long long prev_u_runtime)
{
	unsigned long long u_runtime;
	unsigned long long q2q_time;
	unsigned long long normal_u_runtime;

	if ((qe_ts <= prev_qe_ts) ||
		(prev_u_runtime <= pprev_u_runtime) || !pprev_u_runtime)
		goto out;

	if (render->frame_count < UB_SKIP_FRAME)
		goto out;

	u_runtime = prev_u_runtime - pprev_u_runtime;
	q2q_time = qe_ts - prev_qe_ts;

	if (u_runtime > q2q_time)
		goto out;

	render->u_runtime[render->u_runtime_idx] = u_runtime;

	/* handle u_runtime extreme value */
	normal_u_runtime = render->u_avg_runtime + 2*render->u_runtime_sd;
	if (u_runtime > normal_u_runtime &&
		render->u_avg_runtime && render->u_runtime_sd)
		render->u_runtime[render->u_runtime_idx] = normal_u_runtime;

	render->u_runtime_idx++;

	if (render->u_runtime_idx == XGF_MAX_UFRMAES)
		render->u_runtime_idx = 0;

out:
	return;
}

static unsigned long long xgf_sqrt(unsigned long long x)
{
	unsigned long long b, m, y = 0;

	if (x <= 1)
		return x;

	m = 1ULL << (__fls(x) & ~1ULL);
	while (m != 0) {
		b = y + m;
		y >>= 1;

		if (x >= b) {
			x -= b;
			y += m;
		}
		m >>= 2;
	}

	return y;
}

static void xgf_calculate_u_avg2sd(struct xgf_render *render)
{
	int i, interval;
	unsigned long long diff, total, avg, stddev, square;

	if (render->frame_count < 2)
		return;

	/* First calculate the average */
	total = 0;
	if (render->frame_count <= XGF_MAX_UFRMAES)
		interval = render->frame_count - 1;
	else
		interval = XGF_MAX_UFRMAES;

	for (i = 0; i < interval; i++) {
		if (check_add_overflow(total, render->u_runtime[i], &total)) {
			total = ULLONG_MAX;
			break;
		}
	}
	avg = div_u64(total, interval);
	render->u_avg_runtime = avg;

	/* Then try to determine standard deviation */
	stddev = 0;
	for (i = 0; i < interval; i++) {
		if (render->u_runtime[i] > avg)
			diff = render->u_runtime[i] - avg;
		else
			diff = avg - render->u_runtime[i];

		if (check_mul_overflow(diff, diff, &square) ||
		    check_add_overflow(stddev, square, &stddev)) {
			stddev = ULLONG_MAX;
			break;
		}
	}
	render->u_runtime_sd = xgf_sqrt(div_u64(stddev, interval));
}

int fpsgo_comp2xgf_qudeq_notify(int rpid, unsigned long long bufID, int cmd,
	unsigned long long *run_time, unsigned long long *mid,
	unsigned long long ts, int hwui_flag)
{
	int ret = XGF_NOTIFY_OK;
	struct xgf_render *r, **rrender;
	struct xgf_hw_rec *hr_iter;
	struct hlist_node *hr;
	unsigned long long raw_runtime = 0;
	unsigned long long u_runtime = 0;
	int new_spid;
	unsigned long long t_dequeue_time = 0;
	int do_extra_sub = 0;
	unsigned long long q2q_time = 0;

	if (rpid <= 0 || ts == 0)
		return XGF_PARAM_ERR;

	xgf_lock(__func__);
	if (!xgf_is_enable()) {
		xgf_unlock(__func__);
		return XGF_DISABLE;
	}

	switch (cmd) {

	case XGF_QUEUE_START:
		rrender = &r;
		if (xgf_get_render(rpid, bufID, rrender, 0, hwui_flag)) {
			ret = XGF_THREAD_NOT_FOUND;
			goto qudeq_notify_err;
		}
		r->queue.start_ts = ts;
		xgf_reset_render_sector(r);
		break;

	case XGF_QUEUE_END:
		rrender = &r;
		if (xgf_get_render(rpid, bufID, rrender, 1, hwui_flag)) {
			ret = XGF_THREAD_NOT_FOUND;
			goto qudeq_notify_err;
		}
		if (ts <= r->queue.end_ts) {
			ret = XGF_PARAM_ERR;
			break;
		}
		if (xgf_uboost) {
			xgf_get_runtime(r->parent, &u_runtime);
			/* store pre-frmae u runtime */
			xgf_update_u_runtime_list(r, r->queue.end_ts,
				ts, r->pre_u_runtime, u_runtime);
			xgf_calculate_u_avg2sd(r);
			r->pre_u_runtime = u_runtime;
		}
		if (r->queue.end_ts)
			q2q_time = ts - r->queue.end_ts;
		r->queue.end_ts = ts;
		cur_xgf_extra_sub = xgf_extra_sub;

		new_spid = xgf_get_spid(r);
		if (new_spid != -1) {
			xgf_trace("xgf spid:%d => %d", r->spid, new_spid);
			r->spid = new_spid;
			fpsgo_systrace_c_fbt(rpid, bufID, new_spid, "spid");
		}

		t_dequeue_time = r->deque.end_ts - r->deque.start_ts;
		if (r->deque.start_ts && r->deque.end_ts
			&& (r->deque.end_ts > r->deque.start_ts)
			&& (t_dequeue_time > 2500000)
			&& !cur_xgf_extra_sub && !xgf_force_no_extra_sub) {
			do_extra_sub = 1;
			cur_xgf_extra_sub = 1;
			xgf_trace("xgf extra_sub:%d => %llu", rpid, t_dequeue_time);
		}

		ret = xgf_enter_est_runtime(rpid, r, &raw_runtime, ts);

		if (do_extra_sub)
			cur_xgf_extra_sub = 0;

		if (ret == -ESRCH) {
			*run_time = 0;
			xgf_free_render(r);
			break;
		}

		if (!raw_runtime)
			*run_time = raw_runtime;
		else {
			xgf_trace("xgf raw_runtime:%llu q2qtime:%llu", raw_runtime, q2q_time);
			/* error handling for raw_t_cpu */
			if (q2q_time && raw_runtime > q2q_time)
				raw_runtime = q2q_time;

			r->ema_runtime =
				xgf_ema_cal(raw_runtime, r->ema_runtime);

			*run_time = r->ema_runtime;
		}

		fpsgo_systrace_c_fbt(rpid, bufID, raw_runtime, "raw_t_cpu");

		/* hw event for fbt */
		hlist_for_each_entry_safe(hr_iter, hr, &r->hw_head, hlist) {
			if (hr_iter->hw_type == PER_FRAME)
				*mid = hr_iter->mid;
			xgf_trace("xgf hw mid:%llu event_type:%d hw_type:%d",
			hr_iter->mid, hr_iter->event_type, hr_iter->hw_type);
		}

		xgf_print_debug_log(rpid, r, raw_runtime);
		break;

	case XGF_DEQUEUE_START:
		rrender = &r;
		if (xgf_get_render(rpid, bufID, rrender, 0, hwui_flag)) {
			ret = XGF_THREAD_NOT_FOUND;
			goto qudeq_notify_err;
		}
		r->deque.start_ts = ts;
		break;

	case XGF_DEQUEUE_END:
		rrender = &r;
		if (xgf_get_render(rpid, bufID, rrender, 0, hwui_flag)) {
			ret = XGF_THREAD_NOT_FOUND;
			goto qudeq_notify_err;
		}
		r->deque.end_ts = ts;
		break;

	default:
		ret = XGF_PARAM_ERR;
		break;
	}

qudeq_notify_err:
	xgf_trace("xgf result:%d at rpid:%d cmd:%d", ret, rpid, cmd);
	xgf_unlock(__func__);
	return ret;
}

void xgf_set_logical_render_runtime(int pid, unsigned long long bufID,
				    unsigned long long l_runtime,
				    unsigned long long r_runtime)
{
	struct xgf_render *render;
	struct hlist_node *node;

	xgf_lock(__func__);
	hlist_for_each_entry_safe(render, node, &xgf_renders, hlist) {
		if (render->render != pid || render->bufID != bufID)
			continue;
		render->open_logical_runtime = l_runtime;
		render->open_render_runtime = r_runtime;
		render->open_logical_valid = 1;
		break;
	}
	xgf_unlock(__func__);
}
EXPORT_SYMBOL(xgf_set_logical_render_runtime);

static int xgf_logical_pid_present(int pid, int *l_arr, int l_num, int *r_arr,
				   int r_num)
{
	int i;

	if (l_arr)
		for (i = 0; i < l_num; i++)
			if (l_arr[i] == pid)
				return 1;
	if (r_arr)
		for (i = 0; i < r_num; i++)
			if (r_arr[i] == pid)
				return 1;
	return 0;
}

static void xgf_drop_stale_logical_deps(struct xgf_render *render, int *l_arr,
					int l_num, int *r_arr, int r_num)
{
	struct rb_node *node = rb_first(&render->deps_list);

	while (node) {
		struct rb_node *next = rb_next(node);
		struct xgf_dep *dep = rb_entry(node, struct xgf_dep, rb_node);

		if (dep->open_logical_owned &&
		    !xgf_logical_pid_present(dep->tid, l_arr, l_num, r_arr,
					     r_num)) {
			rb_erase(node, &render->deps_list);
			xgf_free(dep);
		}
		node = next;
	}
}

void xgf_set_logical_render_info(int pid, unsigned long long bufID, int *l_arr,
				 int l_num, int *r_arr, int r_num,
	unsigned long long l_start_ts,
	unsigned long long f_start_ts)
{
	struct xgf_render *render;
	struct hlist_node *node;
	int i;

	if (l_num < 0 || r_num < 0 || l_num > 64 || r_num > 64)
		return;

	xgf_lock(__func__);
	hlist_for_each_entry_safe(render, node, &xgf_renders, hlist) {
		if (render->render != pid || render->bufID != bufID)
			continue;

		render->open_logical_start_ts = l_start_ts;
		render->open_frame_start_ts = f_start_ts;
		render->open_logical_valid = 1;
		xgf_drop_stale_logical_deps(render, l_arr, l_num, r_arr, r_num);
		for (i = 0; i < l_num; i++) {
			struct xgf_dep *dep;

			if (!l_arr || l_arr[i] <= 0)
				continue;
			dep = xgf_get_dep(l_arr[i], render, INNER_DEPS, 0);
			if (!dep) {
				dep = xgf_get_dep(l_arr[i], render, INNER_DEPS,
						  1);
				if (dep)
					dep->open_logical_owned = 1;
			}
		}
		for (i = 0; i < r_num; i++) {
			struct xgf_dep *dep;

			if (!r_arr || r_arr[i] <= 0)
				continue;
			dep = xgf_get_dep(r_arr[i], render, INNER_DEPS, 0);
			if (!dep) {
				dep = xgf_get_dep(r_arr[i], render, INNER_DEPS,
						  1);
				if (dep)
					dep->open_logical_owned = 1;
			}
		}
		break;
	}
	xgf_unlock(__func__);
}
EXPORT_SYMBOL(xgf_set_logical_render_info);

void xgf_set_timer_info(int pid, unsigned long long bufID, int hrtimer_pid,
			int hrtimer_flag, unsigned long long hrtimer_ts,
			unsigned long long prev_queue_end_ts)
{
	struct xgf_render *render;
	struct hlist_node *node;

	xgf_lock(__func__);
	hlist_for_each_entry_safe(render, node, &xgf_renders, hlist) {
		if (render->render != pid || render->bufID != bufID)
			continue;
		render->open_timer_pid = hrtimer_pid;
		render->open_timer_flag = hrtimer_flag;
		render->open_timer_ts = hrtimer_ts;
		render->open_prev_queue_end_ts = prev_queue_end_ts;
		break;
	}
	xgf_unlock(__func__);
}
EXPORT_SYMBOL(xgf_set_timer_info);

static ssize_t deplist_show(struct kobject *kobj,
		struct kobj_attribute *attr,
		char *buf)
{
	struct xgf_render *r_iter;
	struct hlist_node *r_tmp;
	struct rb_root *r;
	struct xgf_dep *iter;
	struct rb_node *n;
	char temp[FPSGO_SYSFS_MAX_BUFF_SIZE] = "";
	int pos = 0;
	int length;

	xgf_lock(__func__);

	hlist_for_each_entry_safe(r_iter, r_tmp, &xgf_renders, hlist) {
		r = &r_iter->deps_list;
		for (n = rb_first(r); n != NULL; n = rb_next(n)) {
			iter = rb_entry(n, struct xgf_dep, rb_node);
			length = scnprintf(temp + pos,
				FPSGO_SYSFS_MAX_BUFF_SIZE - pos,
				"rtid:%d bid:0x%llx itid:%d idx:%d\n",
				r_iter->render, r_iter->bufID,
				iter->tid, iter->frame_idx);
			pos += length;
		}

		r = &r_iter->out_deps_list;
		for (n = rb_first(r); n != NULL; n = rb_next(n)) {
			iter = rb_entry(n, struct xgf_dep, rb_node);

			length = scnprintf(temp + pos,
				FPSGO_SYSFS_MAX_BUFF_SIZE - pos,
				"rtid:%d bid:0x%llx otid:%d idx:%d\n",
				 r_iter->render, r_iter->bufID,
				 iter->tid, iter->frame_idx);
			pos += length;
		}

		r = &r_iter->prev_deps_list;
		for (n = rb_first(r); n != NULL; n = rb_next(n)) {
			iter = rb_entry(n, struct xgf_dep, rb_node);
			length = scnprintf(temp + pos,
				FPSGO_SYSFS_MAX_BUFF_SIZE - pos,
				"rtid:%d bid:0x%llx ptid:%d idx:%d\n",
				 r_iter->render, r_iter->bufID,
				 iter->tid, iter->frame_idx);
			pos += length;
		}
	}

	xgf_unlock(__func__);
	return scnprintf(buf, PAGE_SIZE, "%s", temp);
}

struct xgf_trace_event *xgf_event_data;
EXPORT_SYMBOL(xgf_event_data);

static int xgf_nr_cpus __read_mostly;

void *xgf_event_index;
EXPORT_SYMBOL(xgf_event_index);
void *xgf_ko_enabled;
EXPORT_SYMBOL(xgf_ko_enabled);
int xgf_max_events;
EXPORT_SYMBOL(xgf_max_events);

struct fstb_trace_event *fstb_event_data;
EXPORT_SYMBOL(fstb_event_data);
atomic_t fstb_event_data_idx;
EXPORT_SYMBOL(fstb_event_data_idx);
int fstb_event_buffer_size;
EXPORT_SYMBOL(fstb_event_buffer_size);

#define MAX_XGF_EVENTS (xgf_max_events)
#define MAX_EVENT_NUM fstb_event_buffer_size

static void xgf_fstb_buffer_update(int cpu, int event, int data, int note,
				   unsigned long long ts)
{
	int index;
	struct fstb_trace_event *fte;
	int max_events = READ_ONCE(fstb_event_buffer_size);

	if (!fstb_event_data || max_events <= 0)
		return;

Reget:
	index = atomic_inc_return(&fstb_event_data_idx);
	if (unlikely(index <= 0 || index > max_events + (xgf_nr_cpus << 1))) {
		atomic_set(&fstb_event_data_idx, 0);
		return;
	}
	if (unlikely(index == max_events))
		atomic_set(&fstb_event_data_idx, 0);
	else if (unlikely(index > max_events))
		goto Reget;

	index--;
	fte = &fstb_event_data[index];
	fte->ts = ts;
	fte->cpu = cpu;
	fte->event = event;
	fte->note = note;
	fte->state = event == SCHED_SWITCH ? note : 0;
	if (event == SCHED_WAKING || event == SCHED_SWITCH)
		fte->pid = data;
	else
		fte->pid = note;
}

static void xgf_buffer_update(int cpu, int event, int data, int note,
				unsigned long long ts)
{
	int index;
	struct xgf_trace_event *xte;

	if (!xgf_atomic_read(xgf_ko_enabled))
		return;
	xgf_fstb_buffer_update(cpu, event, data, note, ts);

Reget:
	index = xgf_atomic_inc_return(xgf_event_index);

	/* protection for if xgf_nr_cpus in error condition */
	if (unlikely(index < 0)) {
		xgf_atomic_set(xgf_event_index, 0);
		return;
	}

	/* prevent the thread that supposed to set */
	/* xgf_event_index to zero is preempted and then cases HWT */
	if (unlikely(index > (MAX_XGF_EVENTS + (xgf_nr_cpus << 1)))) {
		xgf_atomic_set(xgf_event_index, 0);
		return;
	}

	if (unlikely(index == MAX_XGF_EVENTS))
		xgf_atomic_set(xgf_event_index, 0);
	else if (unlikely(index > MAX_XGF_EVENTS))
		goto Reget;

	index -= 1;

	xte = &xgf_event_data[index];
	xte->ts = ts;
	xte->cpu = cpu;
	xte->event = event;
	xte->note = note;
	switch (event) {
	case SCHED_SWITCH:
		xte->prev_pid = data;
		break;

	case SCHED_WAKEUP:
		xte->pid = data;
		break;

	case IPI_RAISE:
		xte->target_cpu = data;
		break;

	case IRQ_ENTRY:
	case IRQ_EXIT:
	case SOFTIRQ_ENTRY:
	case SOFTIRQ_EXIT:
		xte->irqnr = data;
		break;

	default: // IPI_ENTRY, IPI_EXIT
		xte->none = 0;
		break;
	}
}

static void xgf_irq_handler_entry_tracer(void *ignore,
					int irqnr,
					struct irqaction *irq_action)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);

	xgf_buffer_update(c_wake_cpu, IRQ_ENTRY, irqnr, c_pid, ts);
}

static void xgf_irq_handler_exit_tracer(void *ignore,
					int irqnr,
					struct irqaction *irq_action,
					int ret)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);

	xgf_buffer_update(c_wake_cpu, IRQ_EXIT, irqnr, c_pid, ts);
}

static void xgf_softirq_entry_tracer(void *ignore, unsigned int vec_nr)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);

	xgf_buffer_update(c_wake_cpu, SOFTIRQ_ENTRY, vec_nr, c_pid, ts);
}

static void xgf_softirq_exit_tracer(void *ignore, unsigned int vec_nr)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);

	xgf_buffer_update(c_wake_cpu, SOFTIRQ_EXIT, vec_nr, c_pid, ts);
}

static void xgf_ipi_raise_tracer(void *ignore, const struct cpumask *mask,
				const char *reason)
{
	unsigned int i;
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);

	if (xgf_nr_cpus == 1)
		xgf_buffer_update(c_wake_cpu, IPI_RAISE, 0, c_pid, ts);
	else {
		for (i = -1; i = xgf_cpumask_next(i, mask), i < xgf_nr_cpus;)
			xgf_buffer_update(c_wake_cpu, IPI_RAISE, i, c_pid, ts);
	}
}

static void xgf_ipi_entry_tracer(void *ignore, const char *reason)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);

	xgf_buffer_update(c_wake_cpu, IPI_ENTRY, 0, c_pid, ts);
}

static void xgf_ipi_exit_tracer(void *ignore, const char *reason)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);

	xgf_buffer_update(c_wake_cpu, IPI_EXIT, 0, c_pid, ts);
}

static void xgf_sched_wakeup_tracer(void *ignore, struct task_struct *p)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);
	int p_pid = xgf_get_task_pid(p);

	xgf_buffer_update(c_wake_cpu, SCHED_WAKEUP, p_pid, c_pid, ts);
}

static void xgf_sched_wakeup_new_tracer(void *ignore, struct task_struct *p)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);
	int p_pid = xgf_get_task_pid(p);

	xgf_buffer_update(c_wake_cpu, SCHED_WAKEUP, p_pid, c_pid, ts);
}

static inline long xgf_trace_sched_switch_state(bool preempt,
				struct task_struct *p)
{
	long state = xgf_get_task_state(p);

	if (preempt)
		state = TASK_RUNNING | TASK_STATE_MAX;

	return state;
}

static void xgf_sched_switch_tracer(void *ignore,
				bool preempt,
				struct task_struct *prev,
				struct task_struct *next)
{
	long prev_state;
	long temp_state;
	int skip = 0;
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int prev_pid = xgf_get_task_pid(prev);

	prev_state = xgf_trace_sched_switch_state(preempt, prev);
	temp_state = prev_state & (TASK_STATE_MAX-1);

	if (!temp_state)
		skip = 1;

	xgf_buffer_update(c_wake_cpu, SCHED_SWITCH, prev_pid, skip, ts);
}

static void xgf_sched_waking_tracer(void *ignore, struct task_struct *p)
{
	unsigned long long ts = xgf_get_time();
	int c_wake_cpu = xgf_get_task_wake_cpu(current);
	int c_pid = xgf_get_task_pid(current);
	int p_pid = xgf_get_task_pid(p);

	xgf_buffer_update(c_wake_cpu, SCHED_WAKING, p_pid, c_pid, ts);
}

static void xgf_hrtimer_expire_entry_tracer(void *ignore,
					    struct hrtimer *hrtimer,
					    ktime_t *now)
{
	unsigned long long ts = xgf_get_time();
	int cpu = xgf_get_task_wake_cpu(current);
	int pid = xgf_get_task_pid(current);

	(void)hrtimer;
	(void)now;
	xgf_buffer_update(cpu, HRTIMER_ENTRY, 0, pid, ts);
}

static void xgf_hrtimer_expire_exit_tracer(void *ignore,
					   struct hrtimer *hrtimer)
{
	unsigned long long ts = xgf_get_time();
	int cpu = xgf_get_task_wake_cpu(current);
	int pid = xgf_get_task_pid(current);

	(void)hrtimer;
	xgf_buffer_update(cpu, HRTIMER_EXIT, 0, pid, ts);
}

struct tracepoints_table {
	const char *name;
	void *func;
	struct tracepoint *tp;
	bool registered;
};

static struct tracepoints_table xgf_tracepoints[] = {
	{.name = "irq_handler_entry", .func = xgf_irq_handler_entry_tracer},
	{.name = "irq_handler_exit", .func = xgf_irq_handler_exit_tracer},
	{.name = "softirq_entry", .func = xgf_softirq_entry_tracer},
	{.name = "softirq_exit", .func = xgf_softirq_exit_tracer},
	{.name = "ipi_raise", .func = xgf_ipi_raise_tracer},
	{.name = "ipi_entry", .func = xgf_ipi_entry_tracer},
	{.name = "ipi_exit", .func = xgf_ipi_exit_tracer},
	{.name = "sched_wakeup", .func = xgf_sched_wakeup_tracer},
	{.name = "sched_wakeup_new", .func = xgf_sched_wakeup_new_tracer},
	{.name = "sched_switch", .func = xgf_sched_switch_tracer},
	{.name = "sched_waking", .func = xgf_sched_waking_tracer},
	{.name = "hrtimer_expire_entry", .func = xgf_hrtimer_expire_entry_tracer},
	{.name = "hrtimer_expire_exit", .func = xgf_hrtimer_expire_exit_tracer},
};

#define FOR_EACH_INTEREST_MAX \
	(sizeof(xgf_tracepoints) / sizeof(struct tracepoints_table))

#define FOR_EACH_INTEREST(i) \
	for (i = 0; i < FOR_EACH_INTEREST_MAX; i++)

static void lookup_tracepoints(struct tracepoint *tp, void *ignore)
{
	int i;

	FOR_EACH_INTEREST(i) {
		if (strcmp(xgf_tracepoints[i].name, tp->name) == 0)
			xgf_tracepoints[i].tp = tp;
	}
}

static void xgf_cleanup(void)
{
	int i;

	FOR_EACH_INTEREST(i) {
		if (xgf_tracepoints[i].registered) {
			xgf_tracepoint_probe_unregister(xgf_tracepoints[i].tp,
						xgf_tracepoints[i].func, NULL);
			xgf_tracepoints[i].registered = false;
		}
	}
}

static void __nocfi xgf_tracing_register(void)
{
	int ret;

	xgf_nr_cpus = xgf_num_possible_cpus();
	xgf_atomic_set(xgf_event_index, 0);
	atomic_set(&fstb_event_data_idx, 0);

	/* xgf_irq_handler_entry_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[0].tp,
						xgf_tracepoints[0].func,  NULL);

	if (ret) {
		pr_info("irq_handler_entry: Couldn't activate tracepoint probe to irq_handler_entry\n");
		goto fail_reg_irq_handler_entry;
	}
	xgf_tracepoints[0].registered = true;

	/* xgf_irq_handler_exit_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[1].tp,
						xgf_tracepoints[1].func,  NULL);

	if (ret) {
		pr_info("irq_handler_exit: Couldn't activate tracepoint probe to irq_handler_exit\n");
		goto fail_reg_irq_handler_exit;
	}
	xgf_tracepoints[1].registered = true;

	/* xgf_softirq_entry_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[2].tp,
						xgf_tracepoints[2].func,  NULL);

	if (ret) {
		pr_info("softirq_entry: Couldn't activate tracepoint probe to softirq_entry\n");
		goto fail_reg_softirq_entry;
	}
	xgf_tracepoints[2].registered = true;

	/* xgf_softirq_exit_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[3].tp,
						xgf_tracepoints[3].func,  NULL);

	if (ret) {
		pr_info("softirq_exit: Couldn't activate tracepoint probe to softirq_exit\n");
		goto fail_reg_softirq_exit;
	}
	xgf_tracepoints[3].registered = true;

	/* xgf_ipi_raise_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[4].tp,
						xgf_tracepoints[4].func,  NULL);

	if (ret) {
		pr_info("ipi_raise: Couldn't activate tracepoint probe to ipi_raise\n");
		goto fail_reg_ipi_raise;
	}
	xgf_tracepoints[4].registered = true;

	/* xgf_ipi_entry_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[5].tp,
						xgf_tracepoints[5].func,  NULL);

	if (ret) {
		pr_info("ipi_entry: Couldn't activate tracepoint probe to ipi_entry\n");
		goto fail_reg_ipi_entry;
	}
	xgf_tracepoints[5].registered = true;

	/* xgf_ipi_exit_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[6].tp,
						xgf_tracepoints[6].func,  NULL);

	if (ret) {
		pr_info("ipi_exit: Couldn't activate tracepoint probe to ipi_exit\n");
		goto fail_reg_ipi_exit;
	}
	xgf_tracepoints[6].registered = true;

	/* xgf_sched_wakeup_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[7].tp,
						xgf_tracepoints[7].func,  NULL);

	if (ret) {
		pr_info("wakeup trace: Couldn't activate tracepoint probe to kernel_sched_wakeup\n");
		goto fail_reg_sched_wakeup;
	}
	xgf_tracepoints[7].registered = true;

	/* xgf_sched_wakeup_new_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[8].tp,
						xgf_tracepoints[8].func,  NULL);

	if (ret) {
		pr_info("wakeup trace: Couldn't activate tracepoint probe to kernel_sched_wakeup_new\n");
		goto fail_reg_sched_wakeup_new;
	}
	xgf_tracepoints[8].registered = true;

	/* xgf_sched_switch_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[9].tp,
						xgf_tracepoints[9].func,  NULL);

	if (ret) {
		pr_info("sched trace: Couldn't activate tracepoint probe to kernel_sched_switch\n");
		goto fail_reg_sched_switch;
	}
	xgf_tracepoints[9].registered = true;

	/* xgf_sched_waking_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[10].tp,
						xgf_tracepoints[10].func,  NULL);

	if (ret) {
		pr_info("sched trace: Couldn't activate tracepoint probe to kernel_sched_waking\n");
		goto fail_reg_sched_waking;
	}
	xgf_tracepoints[10].registered = true;

	/* xgf_hrtimer_expire_entry_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[11].tp,
						xgf_tracepoints[11].func,  NULL);

	if (ret) {
		pr_info("hrtimer_entry trace: Couldn't activate tracepoint probe to kernel_hrtimer_expire_entry\n");
		goto fail_reg_hrtimer_expire_entry;
	}
	xgf_tracepoints[11].registered = true;

	/* xgf_hrtimer_expire_exit_tracer */
	ret = xgf_tracepoint_probe_register(xgf_tracepoints[12].tp,
						xgf_tracepoints[12].func,  NULL);

	if (ret) {
		pr_info("hrtimer_exit trace: Couldn't activate tracepoint probe to kernel_hrtimer_expire_exit\n");
		goto fail_reg_hrtimer_expire_exit;
	}
	xgf_tracepoints[12].registered = true;

	xgf_atomic_set(xgf_event_index, 0);
	atomic_set(&fstb_event_data_idx, 0);
	return; /* successful registered all */

fail_reg_hrtimer_expire_exit:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[12].tp,
					xgf_tracepoints[12].func,  NULL);
fail_reg_hrtimer_expire_entry:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[11].tp,
					xgf_tracepoints[11].func,  NULL);
fail_reg_sched_waking:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[10].tp,
					xgf_tracepoints[10].func,  NULL);
fail_reg_sched_switch:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[9].tp,
					xgf_tracepoints[9].func,  NULL);
	xgf_tracepoints[9].registered = false;
fail_reg_sched_wakeup_new:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[8].tp,
					xgf_tracepoints[8].func,  NULL);
	xgf_tracepoints[8].registered = false;
fail_reg_sched_wakeup:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[7].tp,
					xgf_tracepoints[7].func,  NULL);
	xgf_tracepoints[7].registered = false;
fail_reg_ipi_exit:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[6].tp,
					xgf_tracepoints[6].func,  NULL);
	xgf_tracepoints[6].registered = false;
fail_reg_ipi_entry:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[5].tp,
					xgf_tracepoints[5].func,  NULL);
	xgf_tracepoints[5].registered = false;
fail_reg_ipi_raise:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[4].tp,
					xgf_tracepoints[4].func,  NULL);
	xgf_tracepoints[4].registered = false;
fail_reg_softirq_exit:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[3].tp,
					xgf_tracepoints[3].func,  NULL);
	xgf_tracepoints[3].registered = false;
fail_reg_softirq_entry:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[2].tp,
					xgf_tracepoints[2].func,  NULL);
	xgf_tracepoints[2].registered = false;
fail_reg_irq_handler_exit:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[1].tp,
					xgf_tracepoints[1].func,  NULL);
	xgf_tracepoints[1].registered = false;
fail_reg_irq_handler_entry:
	xgf_tracepoint_probe_unregister(xgf_tracepoints[0].tp,
					xgf_tracepoints[0].func,  NULL);
	xgf_tracepoints[0].registered = false;

	xgf_atomic_set(xgf_ko_enabled, 0);
	xgf_atomic_set(xgf_event_index, 0);
	atomic_set(&fstb_event_data_idx, 0);
}

static void __nocfi xgf_tracing_unregister(void)
{
	xgf_tracepoint_probe_unregister(xgf_tracepoints[0].tp,
					xgf_tracepoints[0].func,  NULL);
	xgf_tracepoints[0].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[1].tp,
					xgf_tracepoints[1].func,  NULL);
	xgf_tracepoints[1].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[2].tp,
					xgf_tracepoints[2].func,  NULL);
	xgf_tracepoints[2].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[3].tp,
					xgf_tracepoints[3].func,  NULL);
	xgf_tracepoints[3].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[4].tp,
					xgf_tracepoints[4].func,  NULL);
	xgf_tracepoints[4].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[5].tp,
					xgf_tracepoints[5].func,  NULL);
	xgf_tracepoints[5].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[6].tp,
					xgf_tracepoints[6].func,  NULL);
	xgf_tracepoints[6].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[7].tp,
					xgf_tracepoints[7].func,  NULL);
	xgf_tracepoints[7].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[8].tp,
					xgf_tracepoints[8].func,  NULL);
	xgf_tracepoints[8].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[9].tp,
					xgf_tracepoints[9].func,  NULL);
	xgf_tracepoints[9].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[10].tp,
					xgf_tracepoints[10].func,  NULL);
	xgf_tracepoints[10].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[11].tp,
					xgf_tracepoints[11].func,  NULL);
	xgf_tracepoints[11].registered = false;
	xgf_tracepoint_probe_unregister(xgf_tracepoints[12].tp,
					xgf_tracepoints[12].func,  NULL);
	xgf_tracepoints[12].registered = false;
	xgf_atomic_set(xgf_event_index, 0);
	atomic_set(&fstb_event_data_idx, 0);
}

int xgf_stat_xchg(int xgf_enable)
{
	int ret = -1;

	if (xgf_enable) {
		xgf_tracing_register();
		ret = 1;
		xgf_atomic_set(xgf_ko_enabled, 1);
	} else {
		xgf_tracing_unregister();
		ret = 0;
		xgf_atomic_set(xgf_ko_enabled, 0);
	}

	return ret;
}

int __init init_xgf_ko(void)
{
	int i;

	for_each_kernel_tracepoint(lookup_tracepoints, NULL);

	FOR_EACH_INTEREST(i) {
		if (xgf_tracepoints[i].tp == NULL) {
			pr_debug("XGF KO Error, %s not found\n",
					xgf_tracepoints[i].name);
			xgf_cleanup();
			return -1;
		}
	}

	xgf_event_index = xgf_atomic_val_assign(0);
	atomic_set(&fstb_event_data_idx, 0);
	xgf_ko_enabled = xgf_atomic_val_assign(1);

	xgf_stat_xchg_fp = xgf_stat_xchg;

	return 0;
}

static KOBJ_ATTR_RO(deplist);

int __init init_xgf(void)
{
	if (!init_xgf_ko() && !fpsgo_open_xgf_bind())
		notify_xgf_ko_ready();

	if (!fpsgo_sysfs_create_dir(NULL, "xgf", &xgf_kobj)) {
		fpsgo_sysfs_create_file(xgf_kobj, &kobj_attr_deplist);
		fpsgo_sysfs_create_file(xgf_kobj, &kobj_attr_xgf_spid_list);
	}

	return 0;
}
