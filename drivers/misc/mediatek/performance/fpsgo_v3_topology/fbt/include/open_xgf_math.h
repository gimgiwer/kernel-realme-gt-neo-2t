/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _OPEN_XGF_MATH_H_
#define _OPEN_XGF_MATH_H_

#define OPEN_XGF_RATE_COUNT 10
#define OPEN_XGF_TARGET_HISTORY 50

static inline unsigned long long
open_xgf_bound_runtime(unsigned long long runtime, unsigned long long interval)
{
	if (!interval || runtime > interval)
		return interval;
	return runtime;
}

static inline unsigned long long
open_xgf_bound_frame_window(unsigned long long frame_ns,
			    unsigned long long q2q_ns,
			    unsigned long long max_ns)
{
	if (frame_ns && q2q_ns)
		return frame_ns < q2q_ns ?
			       (frame_ns < max_ns ? frame_ns : max_ns) :
			       (q2q_ns < max_ns ? q2q_ns : max_ns);
	if (q2q_ns)
		return q2q_ns < max_ns ? q2q_ns : max_ns;
	if (frame_ns)
		return frame_ns < max_ns ? frame_ns : max_ns;
	return 0;
}

static inline long long open_xgf_ema_step(long long input, long long previous)
{
	long long input_term;
	long long previous_term;
	long long result;
	long long input_part = input / 10;
	long long previous_part = previous / 10;

	if (__builtin_mul_overflow(input_part, 7LL, &input_term) ||
	    __builtin_mul_overflow(previous_part, 3LL, &previous_term) ||
	    __builtin_add_overflow(input_term, previous_term, &result))
		return (input > 0 || previous > 0) ? LLONG_MAX : 0;

	return result < 0 ? 0 : result;
}

static inline int open_xgf_target_fps(unsigned long long frame_ns,
				      int display_rate,
				      unsigned long long second_ns, int *margin)
{
	static const int rates[] = { 20, 25, 30, 40, 45, 60, 90, 120, 144, 240 };
	int selected = 20;
	int i;
	unsigned long long budget;

	if (display_rate < 20 || display_rate > 240)
		display_rate = 60;
	if (!second_ns) {
		if (margin)
			*margin = 0;
		return display_rate;
	}
	if (!frame_ns) {
		if (margin)
			*margin = 0;
		return display_rate;
	}

	for (i = 0; i < OPEN_XGF_RATE_COUNT; i++) {
		if (rates[i] > display_rate)
			break;
		budget = second_ns / rates[i];
		if (frame_ns <= budget)
			selected = rates[i];
	}

	if (margin)
		*margin = frame_ns > second_ns / selected ? 1 : 0;
	return selected;
}

static inline int open_xgf_nearest_rate(unsigned long long fps,
					const int *rates, int rate_count,
					int display_rate)
{
	int selected = 0;
	int i;
	unsigned long long best_distance = ~0ULL;

	for (i = 0; i < rate_count; i++) {
		unsigned long long distance;
		int rate = rates[i];

		if (rate < 1 || rate > display_rate)
			continue;
		distance = fps > (unsigned int)rate ? fps - rate : rate - fps;
		if (!selected || distance < best_distance ||
		    (distance == best_distance && rate > selected)) {
			selected = rate;
			best_distance = distance;
		}
	}
	return selected;
}

static inline int open_xgf_mode_rate(const unsigned long long *timestamps,
				     unsigned int count, const int *rates,
				     int rate_count, int display_rate)
{
	int histogram[OPEN_XGF_RATE_COUNT];
	unsigned int i;
	int best = 0;
	int best_count = 0;

	if (count > OPEN_XGF_TARGET_HISTORY)
		count = OPEN_XGF_TARGET_HISTORY;
	for (i = 0; i < OPEN_XGF_RATE_COUNT; i++)
		histogram[i] = 0;
	for (i = 1; i < count; i++) {
		unsigned long long delta;
		unsigned long long fps;
		int selected;
		int j;

		if (!timestamps[i] || !timestamps[i - 1] ||
		    timestamps[i] <= timestamps[i - 1])
			continue;
		delta = timestamps[i] - timestamps[i - 1];
		fps = 1000000000ULL / delta;
		selected = open_xgf_nearest_rate(fps, rates, rate_count,
						 display_rate);
		if (!selected)
			continue;
		for (j = 0; j < rate_count; j++) {
			if (rates[j] == selected) {
				histogram[j]++;
				break;
			}
		}
	}
	for (i = 0; i < (unsigned int)rate_count; i++) {
		if (histogram[i] > best_count ||
		    (histogram[i] == best_count && histogram[i] &&
		     rates[i] > best)) {
			best = rates[i];
			best_count = histogram[i];
		}
	}
	return best;
}

#endif
