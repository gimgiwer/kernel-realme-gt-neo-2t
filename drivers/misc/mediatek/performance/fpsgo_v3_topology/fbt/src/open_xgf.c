// SPDX-License-Identifier: GPL-2.0
/* In-tree XGF implementation for NeoCore. */

#include <linux/kernel.h>
#include <linux/spinlock.h>
#include <linux/math64.h>
#include <linux/overflow.h>
#include <linux/sched.h>
#include <linux/sched/cputime.h>
#include <linux/sched/task.h>
#include <linux/rcupdate.h>

#include "xgf.h"
#include "open_xgf_math.h"

#define OPEN_XGF_DEFAULT_RATE 60
#define OPEN_XGF_MIN_RATE 20
#define OPEN_XGF_MAX_RATE 240
#define OPEN_XGF_MAX_FRAME_NS (NSEC_PER_SEC)
#define OPEN_XGF_MAX_EVENTS 32768
#define OPEN_XGF_FSTB_EVENTS 10000

static unsigned int open_display_rate = OPEN_XGF_DEFAULT_RATE;

#define OPEN_XGF_EMA2_Q 4096LL
#define OPEN_XGF_EMA2_MAX_INPUT 0x1ffffffLL
#define OPEN_XGF_EMA2_HISTORY N

static long long open_ema2_sat_add(long long a, long long b)
{
	long long out;

	if (check_add_overflow(a, b, &out))
		return a < 0 ? LLONG_MIN : LLONG_MAX;
	return out;
}

static long long open_ema2_sat_mul(long long a, long long b)
{
	long long out;

	if (check_mul_overflow(a, b, &out))
		return ((a < 0) ^ (b < 0)) ? LLONG_MIN : LLONG_MAX;
	return out;
}

static long long open_ema2_sat_neg(long long value)
{
	return value == LLONG_MIN ? LLONG_MAX : -value;
}

static long long open_ema2_round_div(long long num, long long den)
{
	long long quotient;
	long long remainder;
	long long abs_remainder;
	long long abs_den;

	if (!den)
		return 0;
	quotient = div64_s64(num, den);
	remainder = num % den;
	abs_remainder =
		remainder < 0 ? open_ema2_sat_neg(remainder) : remainder;
	abs_den = den < 0 ? open_ema2_sat_neg(den) : den;
	if (abs_remainder >= abs_den / 2 + abs_den % 2)
		quotient += ((num < 0) ^ (den < 0)) ? -1 : 1;
	return quotient;
}

static long long open_ema2_shift(long long value, int shift)
{
	long long scale;

	if (shift >= 0) {
		if (shift >= 63)
			return value < 0 ? -1 : 0;
		scale = 1LL << shift;
		return open_ema2_round_div(value, scale);
	}
	if (shift <= -63)
		return value < 0 ? LLONG_MIN : LLONG_MAX;
	scale = 1LL << -shift;
	return open_ema2_sat_mul(value, scale);
}

static void open_ema2_update_gradient(struct xgf_ema2_predictor *pt,
					      long long input)
{
	long long error;
	int i;

	if (pt->skip_grad_update_cnt)
		return;

	error = open_ema2_sat_mul(pt->one - pt->alpha,
				 open_ema2_sat_add(pt->xt_last, -input));
	error = open_ema2_sat_add(error, -pt->mu);
	for (i = 0; i < N; i++) {
		long long lterm;
		long long sample;
		long long gradient;
		long long magnitude;
		long long rms;
		long long denominator;
		unsigned int index;

		index = ((unsigned int)pt->record_idx + N - 1 - i) & (N - 1);
		sample = pt->x_record[index];
		lterm = open_ema2_sat_mul(pt->L[i], pt->alpha);
		lterm = open_ema2_sat_mul(lterm, pt->W[i]);
		lterm = open_ema2_shift(lterm, pt->coeff_shift);
		gradient = open_ema2_sat_add(
			lterm, open_ema2_sat_mul(error, sample));
		gradient = open_ema2_shift(gradient, pt->coeff_shift);
		pt->nabla[i] = gradient;
		magnitude = gradient < 0 ? open_ema2_sat_neg(gradient) : gradient;

		if (!pt->rmsprop_initialized) {
			pt->RMSProp[i] = magnitude;
		} else {
			rms = open_ema2_sat_add(
				open_ema2_sat_mul(pt->RMSProp[i], pt->beta),
				open_ema2_sat_mul(magnitude, pt->one - pt->beta));
			pt->RMSProp[i] = open_ema2_shift(rms, pt->coeff_shift);
		}

		denominator = open_ema2_sat_add(pt->epsilon, pt->RMSProp[i]);
		if (denominator > 0)
			pt->L[i] = open_ema2_sat_add(
				pt->L[i],
				open_ema2_sat_neg(div64_s64(
					open_ema2_sat_mul(pt->nabla[i],
							  pt->alpha),
					denominator)));
	}
	pt->rmsprop_initialized = true;
}

static unsigned int open_ema2_history_index(const struct xgf_ema2_predictor *pt,
					    unsigned int lag)
{
	unsigned int index = (unsigned int)pt->record_idx;

	return (index + OPEN_XGF_EMA2_HISTORY - 1 - lag) &
	       (OPEN_XGF_EMA2_HISTORY - 1);
}

static void open_ema2_reset_accumulator(struct xgf_ema2_predictor *pt)
{
	int i;

	pt->acc_x = 0;
	pt->acc_idx = 0;
	for (i = 0; i <= N; i++)
		pt->acc_xx[i] = 0;
	for (i = 0; i < N; i++)
		pt->x_front[i] = 0;
}

static void open_ema2_fit(struct xgf_ema2_predictor *pt)
{
	long long r[N];
	long long a[N];
	long long next[N];
	long long energy;
	long long mean;
	long long residual;
	long long weighted;
	long long scale;
	long long lambda;
	int n = pt->acc_idx;
	int i;
	int j;

	if (n <= 0)
		return;
	mean = div_s64(pt->acc_x, n);
	for (i = 0; i < N; i++) {
		long long correction = open_ema2_sat_mul(mean, pt->acc_x);
		long long centered = open_ema2_sat_add(
			pt->acc_xx[i], open_ema2_sat_neg(correction));

		r[i] = div_s64(centered, n);
	}
	energy = r[0];
	if (energy <= 0) {
		open_ema2_reset_accumulator(pt);
		return;
	}

	memset(a, 0, sizeof(a));
	residual = energy;
	for (i = 0; i < N; i++) {
		weighted = r[i];
		for (j = 0; j < i; j++)
			weighted = open_ema2_sat_add(
				weighted,
				open_ema2_sat_mul(a[j], r[i - j - 1]) /
					OPEN_XGF_EMA2_Q);
		lambda =
			open_ema2_round_div(open_ema2_sat_neg(open_ema2_sat_mul(
						    weighted, OPEN_XGF_EMA2_Q)),
					    residual);
		if (lambda > OPEN_XGF_EMA2_Q)
			lambda = OPEN_XGF_EMA2_Q;
		if (lambda < -OPEN_XGF_EMA2_Q)
			lambda = -OPEN_XGF_EMA2_Q;
		for (j = 0; j < i; j++)
			next[j] =
				a[j] - open_ema2_sat_mul(lambda, a[i - j - 1]) /
					       OPEN_XGF_EMA2_Q;
		next[i] = lambda;
		for (j = 0; j <= i; j++)
			a[j] = next[j];
		residual = open_ema2_sat_mul(residual,
					     OPEN_XGF_EMA2_Q -
						     open_ema2_sat_mul(lambda,
								       lambda) /
							     OPEN_XGF_EMA2_Q) /
			   OPEN_XGF_EMA2_Q;
		if (residual <= 0)
			break;
	}

	weighted = 0;
	for (i = 0; i < N; i++) {
		pt->rho[i] = a[i];
		weighted = open_ema2_sat_add(weighted,
					     open_ema2_sat_mul(a[i], r[i]));
	}
	scale = open_ema2_sat_mul(pt->ar_error_diff, energy);
	pt->ar_coeff_valid = scale > 0 && open_ema2_sat_mul(pt->ar_coeff_sum,
							    residual) < scale;
	if (pt->ar_coeff_valid && pt->invalid_input_cnt <= pt->invalid_th)
		for (i = 0; i < N; i++)
			pt->L[i] = pt->rho[i];

	open_ema2_reset_accumulator(pt);
}

static struct task_struct *open_get_task(pid_t pid)
{
	struct task_struct *task;

	rcu_read_lock();
	task = find_task_by_vpid(pid);
	if (task)
		get_task_struct(task);
	rcu_read_unlock();
	return task;
}

static u64 open_frame_window(const struct xgf_render *render, u64 ts)
{
	u64 start = render->open_last_sample_ts;
	u64 q2q = start && ts > start ? ts - start : 0;
	u64 enqueue = 0;

	if (!q2q && render->queue.start_ts &&
	    render->queue.end_ts > render->queue.start_ts)
		enqueue = render->queue.end_ts - render->queue.start_ts;

	return open_xgf_bound_frame_window(enqueue, q2q, OPEN_XGF_MAX_FRAME_NS);
}

struct open_runtime_sample {
	pid_t render_pid;
	pid_t tid;
	u64 buffer_id;
	u64 start_time;
	u64 runtime;
	u64 ts;
};

static DEFINE_SPINLOCK(open_runtime_lock);
static struct open_runtime_sample open_samples[128];

static u64 open_update_sample(const struct xgf_render *render,
			      const struct open_runtime_sample *sample)
{
	struct open_runtime_sample *slot = &open_samples[0];
	u64 delta = 0;
	int i;

	spin_lock(&open_runtime_lock);
	for (i = 0; i < ARRAY_SIZE(open_samples); i++) {
		struct open_runtime_sample *prev = &open_samples[i];

		if (prev->render_pid == sample->render_pid &&
		    prev->buffer_id == sample->buffer_id &&
		    prev->tid == sample->tid) {
			/* A returning dependency may have missed several frames. */
			if (render->open_sample_valid &&
			    prev->ts == render->open_last_sample_ts &&
			    prev->start_time == sample->start_time &&
			    sample->runtime > prev->runtime)
				delta = sample->runtime - prev->runtime;
			slot = prev;
			break;
		}
		if (prev->ts < slot->ts)
			slot = prev;
	}
	*slot = *sample;
	spin_unlock(&open_runtime_lock);
	return delta;
}

static int open_task_delta(struct open_runtime_sample *sample,
			   const struct xgf_render *render, pid_t tid,
			   pid_t tgid, u64 *critical)
{
	struct task_struct *task = open_get_task(tid);
	u64 delta;

	if (!task)
		return -ESRCH;
	if (tgid && task->tgid != tgid) {
		put_task_struct(task);
		return -ESRCH;
	}

	sample->tid = tid;
	sample->start_time = task->start_time;
	sample->runtime = task_sched_runtime(task);
	put_task_struct(task);

	delta = open_update_sample(render, sample);
	*critical = max(*critical, delta);
	return 0;
}

static void open_record_queue_end(struct xgf_render *render, u64 ts)
{
	u64 *history = render->open_target_queue_ts;
	unsigned int count = render->open_target_queue_count;

	/* The FSTB poll can refer to an older, already sampled FIFO entry. */
	if (!ts || (count && ts <= history[count - 1]))
		return;
	if (count == ARRAY_SIZE(render->open_target_queue_ts)) {
		count--;
		memmove(history, history + 1, count * sizeof(*history));
	}
	history[count] = ts;
	render->open_target_queue_count = count + 1;
}

int xgf_est_runtime(pid_t r_pid, struct xgf_render *render,
		    unsigned long long *runtime, unsigned long long ts)
{
	struct open_runtime_sample sample = { .render_pid = r_pid, .ts = ts };
	struct rb_node *node;
	u64 critical = 0;

	if (!render || !runtime || r_pid <= 0 || !ts)
		return -EINVAL;
	if (render->open_sample_valid && ts <= render->open_last_sample_ts) {
		*runtime = 0;
		return 0;
	}

	sample.buffer_id = render->bufID;
	if (open_task_delta(&sample, render, r_pid, render->parent, &critical))
		return -ESRCH;
	render->open_sched_runtime = sample.runtime;

	/* The queue-end caller holds xgf_main_lock across both trees. */
	for (node = rb_first(&render->out_deps_list); node;
	     node = rb_next(node)) {
		struct xgf_dep *dep = rb_entry(node, struct xgf_dep, rb_node);

		/* A sibling TID can be reused before the next dependency scan. */
		if (dep->render_dep && dep->tid > 0 && dep->tid != r_pid &&
		    open_task_delta(&sample, render, dep->tid, render->parent,
				    &critical))
			dep->render_dep = 0;
	}
	for (node = rb_first(&render->deps_list); node; node = rb_next(node)) {
		struct xgf_dep *dep = rb_entry(node, struct xgf_dep, rb_node);
		struct xgf_dep *outer;

		if (!dep->render_dep || dep->tid <= 0 || dep->tid == r_pid)
			continue;
		outer = xgf_get_dep(dep->tid, render, OUTER_DEPS, 0);
		if (!outer || !outer->render_dep)
			open_task_delta(&sample, render, dep->tid, 0,
					&critical);
	}

	*runtime =
		open_xgf_bound_runtime(critical, open_frame_window(render, ts));
	/* FSTB polls too slowly to measure consecutive frame intervals. */
	open_record_queue_end(render, ts);
	render->open_last_sample_ts = ts;
	render->open_sample_valid = 1;
	return 0;
}
EXPORT_SYMBOL(xgf_est_runtime);

int xgff_est_runtime(pid_t r_pid, struct xgf_render *render,
		     unsigned long long *runtime, unsigned long long ts)
{
	return xgf_est_runtime(r_pid, render, runtime, ts);
}
EXPORT_SYMBOL(xgff_est_runtime);

int xgff_update_start_prev_index(struct xgf_render *render)
{
	if (!render)
		return -EINVAL;

	render->prev_index = render->curr_index;
	render->prev_ts = render->curr_ts;
	return 0;
}
EXPORT_SYMBOL(xgff_update_start_prev_index);

void xgff_clean_deps_list(struct xgf_render *render, int pos)
{
	xgf_clean_deps_list(render, pos);
}
EXPORT_SYMBOL(xgff_clean_deps_list);

int xgff_dep_frames_mod(struct xgf_render *render, int pos)
{
	return xgf_dep_frames_mod(render, pos);
}
EXPORT_SYMBOL(xgff_dep_frames_mod);

struct xgf_dep *xgff_get_dep(pid_t tid, struct xgf_render *render, int pos,
			     int force)
{
	return xgf_get_dep(tid, render, pos, force);
}
EXPORT_SYMBOL(xgff_get_dep);

void xgf_ema2_init(struct xgf_ema2_predictor *pt)
{
	static const long long initial_l[N] = { 0x800, 0x400, 0x200, 0x100,
						0x80,  0x40,  0x20,  0x10 };
	static const long long initial_w[N] = { 0x73,  0xbf,  0x13f, 0x213,
						0x375, 0x5c3, 0x99a, 0x1000 };
	int i;

	if (!pt)
		return;

	memset(pt, 0, sizeof(*pt));
	pt->learn_rate = 12;
	pt->beta = 0xe66;
	pt->epsilon = 1;
	pt->alpha = 0x800;
	pt->one = OPEN_XGF_EMA2_Q;
	for (i = 0; i < N; i++) {
		pt->L[i] = initial_l[i];
		pt->W[i] = initial_w[i];
	}
	pt->ar_error_diff = 0x400;
	pt->ar_coeff_sum = 0xb33;
	pt->ar_coeff_enable = true;
	pt->ar_coeff_frames = 200;
	pt->coeff_shift = 12;
	pt->order = N;
	pt->invalid_th = 5;
	pt->skip_grad_update_cnt = N;
}
EXPORT_SYMBOL(xgf_ema2_init);

long long xgf_ema2_predict(struct xgf_ema2_predictor *pt, long long input)
{
	long long result;
	long long weighted_sum = 0;
	long long sample;
	unsigned int index;
	int i;

	if (!pt)
		return 0;
	pt->err_code = 0;
	if (input < 0 || input > OPEN_XGF_EMA2_MAX_INPUT) {
		pt->err_code = 2;
		return 0;
	}
	if (input == 0) {
		index = ((unsigned int)pt->record_idx + N - 1) & (N - 1);
		input = pt->x_record[index];
		pt->invalid_input_cnt++;
		pt->skip_grad_update_cnt = N;
	}
	open_ema2_update_gradient(pt, input);

	index = (unsigned int)pt->record_idx & (N - 1);
	pt->x_record[index] = input;
	pt->record_idx = (pt->record_idx + 1) & (N - 1);
	if (pt->t < N)
		pt->t++;
	if (pt->t >= N)
		pt->x_record_initialized = true;

	if (pt->x_record_initialized && pt->ar_coeff_enable) {
		pt->acc_x = open_ema2_sat_add(pt->acc_x, input);
		pt->acc_xx[0] = open_ema2_sat_add(
			pt->acc_xx[0], open_ema2_sat_mul(input, input));
		for (i = 1; i < N; i++)
			pt->acc_xx[i] = open_ema2_sat_add(
				pt->acc_xx[i],
				open_ema2_sat_mul(
					pt->x_record[open_ema2_history_index(
						pt, i)],
					input));
		if (pt->acc_idx < pt->ar_coeff_frames)
			pt->acc_idx++;
		if (pt->acc_idx >= pt->ar_coeff_frames &&
		    !pt->skip_grad_update_cnt)
			open_ema2_fit(pt);
	}

	for (i = 0; i < N; i++) {
		index = open_ema2_history_index(pt, i);
		sample = pt->x_record[index];
		weighted_sum = open_ema2_sat_add(
			weighted_sum, open_ema2_sat_mul(pt->L[i], sample));
	}
	result = open_ema2_shift(weighted_sum, pt->coeff_shift);
	if (result < 0) {
		pt->err_code = 1;
		pt->invalid_negative_output_cnt++;
		return pt->xt_last;
	}
	pt->xt_last = result;
	pt->xt_last_valid = 1;
	if (pt->skip_grad_update_cnt)
		pt->skip_grad_update_cnt--;

	return result;
}
EXPORT_SYMBOL(xgf_ema2_predict);

int xgf_get_display_rate(void)
{
	return READ_ONCE(open_display_rate);
}
EXPORT_SYMBOL(xgf_get_display_rate);

void xgf_set_display_rate(unsigned int fps)
{
	if (fps < OPEN_XGF_MIN_RATE || fps > OPEN_XGF_MAX_RATE)
		return;
	WRITE_ONCE(open_display_rate, fps);
}
EXPORT_SYMBOL(xgf_set_display_rate);

int xgf_get_process_id(int pid)
{
	struct task_struct *task;
	int process_id;

	if (pid <= 0)
		return -EINVAL;

	task = open_get_task(pid);
	if (!task)
		return -ESRCH;
	process_id = task->tgid;
	put_task_struct(task);
	return process_id;
}
EXPORT_SYMBOL(xgf_get_process_id);

int xgf_check_main_sf_pid(int pid, int process_id)
{
	struct task_struct *task;
	int ret = 0;

	if (pid <= 0 || process_id <= 0)
		return 0;
	task = open_get_task(pid);
	if (!task)
		return 0;
	if (task->tgid == process_id &&
	    !strncmp(task->comm, "surfaceflinger", TASK_COMM_LEN))
		ret = 1;
	put_task_struct(task);
	return ret;
}
EXPORT_SYMBOL(xgf_check_main_sf_pid);

int xgf_check_specific_pid(int pid)
{
	struct task_struct *task;
	int ret = 0;

	if (pid <= 0)
		return 0;
	task = open_get_task(pid);
	if (!task)
		return 0;

	/* The stock consumer gives UnityMain a separate priority class. */
	if (!strncmp(task->comm, "UnityMain", 9))
		ret = 2;
	else if (!strncmp(task->comm, "Thread-", 7) ||
		 !strncmp(task->comm, "RenderThread", 12))
		ret = 1;

	put_task_struct(task);
	return ret;
}
EXPORT_SYMBOL(xgf_check_specific_pid);

int xgf_open_target_state(struct xgf_render *render,
			  unsigned long long queue_end_ts, int display_rate,
			  int *target_fps, int *target_fps_margin)
{
	static const int default_rates[OPEN_XGF_RATE_COUNT] = {
		20, 25, 30, 40, 45, 60, 90, 120, 144, 240
	};
	const int *rates = default_rates;
	unsigned int count;
	int rate_count;
	int history_frames;
	int candidate;
	int current_target;
	int margin = 0;
	int low_margin;
	int high_margin;

	if (!render || !target_fps)
		return -EINVAL;
	if (display_rate < OPEN_XGF_MIN_RATE ||
	    display_rate > OPEN_XGF_MAX_RATE)
		display_rate = OPEN_XGF_DEFAULT_RATE;

	rate_count = READ_ONCE(fstb_fps_num);
	if (rate_count > 0 && rate_count <= OPEN_XGF_RATE_COUNT)
		rates = fstb_fps_choice;
	else
		rate_count = OPEN_XGF_RATE_COUNT;
	low_margin = READ_ONCE(fstb_target_fps_margin_low_fps);
	high_margin = READ_ONCE(fstb_target_fps_margin_high_fps);
	if (low_margin < 0)
		low_margin = 3;
	if (high_margin < 0)
		high_margin = 5;

	if (!render->open_target_fps || render->open_target_fps > display_rate)
		render->open_target_fps = display_rate;

	open_record_queue_end(render, queue_end_ts);
	count = render->open_target_queue_count;
	history_frames = READ_ONCE(fstb_frame_num);
	if (history_frames < 3)
		history_frames = 3;
	if (history_frames > ARRAY_SIZE(render->open_target_queue_ts))
		history_frames = ARRAY_SIZE(render->open_target_queue_ts);
	candidate = 0;
	if (count >= 2)
		candidate =
			open_xgf_mode_rate(render->open_target_queue_ts, count,
					   rates, rate_count, display_rate);
	if (!candidate)
		candidate = display_rate;
	if (candidate > display_rate)
		candidate = display_rate;

	current_target = render->open_target_fps;
	if (candidate == current_target) {
		render->open_target_stable_count++;
		render->open_target_change_count = 0;
	} else {
		render->open_target_stable_count = 0;
		render->open_target_change_count++;
		if (count >= (unsigned int)history_frames ||
		    render->open_target_change_count >= 3) {
			render->open_target_fps = candidate;
			render->open_target_change_count = 0;
			render->open_target_state =
				candidate < display_rate ? 3 : 0;
		}
	}

	current_target = render->open_target_fps;
	if (current_target < display_rate)
		margin = current_target < 60 ? low_margin : high_margin;
	*target_fps = current_target;
	if (target_fps_margin)
		*target_fps_margin = margin;
	return 0;
}

int fpsgo_xgf2ko_calculate_target_fps(int pid, unsigned long long bufID,
				      int *target_fps_margin,
				      unsigned long long cur_dequeue_start_ts,
				      unsigned long long cur_queue_end_ts)
{
	unsigned long long frame_ns = 0;
	int display_rate = xgf_get_display_rate();
	int margin = 0;
	int target = display_rate;
	int lookup_ret;

	if (target_fps_margin)
		*target_fps_margin = 0;
	if (pid <= 0 || xgf_get_process_id(pid) < 0)
		return display_rate;
	if (display_rate < OPEN_XGF_MIN_RATE ||
	    display_rate > OPEN_XGF_MAX_RATE)
		display_rate = OPEN_XGF_DEFAULT_RATE;
	if (cur_queue_end_ts > cur_dequeue_start_ts)
		frame_ns = cur_queue_end_ts - cur_dequeue_start_ts;
	lookup_ret = xgf_open_target_lookup(pid, bufID, cur_queue_end_ts,
					   display_rate, &target, &margin);
	/* Prefer measured cadence over a single dequeue-to-queue interval. */
	if (lookup_ret && frame_ns) {
		static const int default_rates[OPEN_XGF_RATE_COUNT] = {
			20, 25, 30, 40, 45, 60, 90, 120, 144, 240
		};
		const int *rates = default_rates;
		int rate_count = READ_ONCE(fstb_fps_num);

		if (rate_count > 0 && rate_count <= OPEN_XGF_RATE_COUNT)
			rates = fstb_fps_choice;
		else
			rate_count = OPEN_XGF_RATE_COUNT;
		target =
			open_xgf_nearest_rate(div64_u64(NSEC_PER_SEC, frame_ns),
					      rates, rate_count, display_rate);
		if (target < display_rate) {
			int low_margin =
				READ_ONCE(fstb_target_fps_margin_low_fps);
			int high_margin =
				READ_ONCE(fstb_target_fps_margin_high_fps);

			if (low_margin < 0)
				low_margin = 3;
			if (high_margin < 0)
				high_margin = 5;
			margin = target < 60 ? low_margin : high_margin;
		}
	}
	if (target > display_rate)
		target = display_rate;
	if (target_fps_margin)
		*target_fps_margin = margin;
	return target;
}
EXPORT_SYMBOL(fpsgo_xgf2ko_calculate_target_fps);

void fpsgo_xgf2ko_do_recycle(int pid, unsigned long long bufID)
{
	if (pid > 0)
		xgf_recycle_render(pid, bufID);
}
EXPORT_SYMBOL(fpsgo_xgf2ko_do_recycle);

int fpsgo_open_xgf_bind(void)
{
	if (!xgf_event_index || !xgf_ko_enabled)
		return -ENODEV;

	if (!xgf_event_data)
		xgf_event_data = xgf_alloc(sizeof(*xgf_event_data) *
					   OPEN_XGF_MAX_EVENTS);
	if (!fstb_event_data)
		fstb_event_data = xgf_alloc(sizeof(*fstb_event_data) *
					    OPEN_XGF_FSTB_EVENTS);
	if (!xgf_event_data || !fstb_event_data) {
		if (xgf_event_data) {
			xgf_free(xgf_event_data);
			xgf_event_data = NULL;
		}
		if (fstb_event_data) {
			xgf_free(fstb_event_data);
			fstb_event_data = NULL;
		}
		xgf_max_events = 0;
		fstb_event_buffer_size = 0;
		xgf_atomic_set((atomic_t *)xgf_ko_enabled, 0);
		return -ENOMEM;
	}

	xgf_max_events = OPEN_XGF_MAX_EVENTS;
	fstb_event_buffer_size = OPEN_XGF_FSTB_EVENTS;
	xgf_atomic_set((atomic_t *)xgf_event_index, 0);
	xgf_atomic_set((atomic_t *)xgf_ko_enabled, 1);
	atomic_set(&fstb_event_data_idx, 0);

	xgf_est_runtime_fp = xgf_est_runtime;
	xgff_est_runtime_fp = xgff_est_runtime;
	xgff_update_start_prev_index_fp = xgff_update_start_prev_index;
	xgf_ema2_predict_fp = xgf_ema2_predict;
	xgf_ema2_init_fp = xgf_ema2_init;
	fpsgo_xgf2ko_calculate_target_fps_fp =
		fpsgo_xgf2ko_calculate_target_fps;
	fpsgo_xgf2ko_do_recycle_fp = fpsgo_xgf2ko_do_recycle;
	return 0;
}
