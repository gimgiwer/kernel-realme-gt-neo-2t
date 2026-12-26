/* SPDX-License-Identifier: GPL-2.0 */

#include <assert.h>
#include <limits.h>
#include <stdio.h>

#include "../../../drivers/misc/mediatek/performance/fpsgo_v3_topology/fbt/include/open_xgf_math.h"

static void test_runtime_bound(void)
{
	assert(open_xgf_bound_runtime(5, 10) == 5);
	assert(open_xgf_bound_runtime(15, 10) == 10);
	assert(open_xgf_bound_runtime(5, 0) == 0);
	assert(open_xgf_bound_frame_window(40, 10, 100) == 10);
	assert(open_xgf_bound_frame_window(10, 40, 100) == 10);
	assert(open_xgf_bound_frame_window(200, 0, 100) == 100);
}

static void test_ema(void)
{
	assert(open_xgf_ema_step(100, 100) == 100);
	assert(open_xgf_ema_step(200, 100) == 170);
	assert(open_xgf_ema_step(-10, 100) == 23);
	assert(open_xgf_ema_step(LLONG_MAX, LLONG_MAX) ==
	       (LLONG_MAX / 10) * 7 + (LLONG_MAX / 10) * 3);
}

static void test_target(void)
{
	int margin = -1;

	assert(open_xgf_target_fps(0, 60, 1000000000ULL, &margin) == 60);
	assert(margin == 0);
	assert(open_xgf_target_fps(16666666ULL, 60, 1000000000ULL, &margin) ==
	       60);
	assert(open_xgf_target_fps(33333333ULL, 60, 1000000000ULL, &margin) ==
	       30);
	assert(margin == 0);
	assert(open_xgf_target_fps(60000000ULL, 60, 1000000000ULL, &margin) ==
	       20);
	assert(margin == 1);
	assert(open_xgf_target_fps(10000000ULL, 120, 0, &margin) == 120);
	assert(margin == 0);
	assert(open_xgf_target_fps(10000000ULL, 1000, 1000000000ULL, &margin) ==
	       60);
}

static void test_target_mode(void)
{
	static const int rates[] = { 20, 30, 60, 90, 120 };
	static const unsigned long long timestamps[] = {
		1000000000ULL, 1016666666ULL, 1033333332ULL,
		1049999998ULL, 1066666664ULL, 1083333330ULL
	};

	assert(open_xgf_nearest_rate(59, rates, 5, 120) == 60);
	assert(open_xgf_nearest_rate(83, rates, 5, 120) == 90);
	assert(open_xgf_mode_rate(timestamps, 6, rates, 5, 120) == 60);
	assert(open_xgf_mode_rate(timestamps, 1, rates, 5, 120) == 0);
}

int main(void)
{
	test_runtime_bound();
	test_ema();
	test_target();
	test_target_mode();
	puts("fpsgo open math tests: ok");
	return 0;
}
