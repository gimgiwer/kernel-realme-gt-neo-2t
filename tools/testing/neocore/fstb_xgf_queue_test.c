/* SPDX-License-Identifier: GPL-2.0 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../../drivers/misc/mediatek/performance/fpsgo_v3_topology/fstb/fstb_xgf_queue.h"

static void test_fifo_completion(void)
{
	struct fstb_xgf_ts_queue queue = { 0 };
	unsigned long long dequeue_start;
	unsigned long long queue_end;

	fstb_xgf_ts_push(&queue, 100);
	fstb_xgf_ts_push(&queue, 200);
	fstb_xgf_ts_complete(&queue, 150);
	assert(fstb_xgf_ts_peek(&queue, &dequeue_start, &queue_end));
	assert(dequeue_start == 100 && queue_end == 150);
	fstb_xgf_ts_pop(&queue);
	assert(!fstb_xgf_ts_peek(&queue, &dequeue_start, &queue_end));

	fstb_xgf_ts_complete(&queue, 250);
	assert(fstb_xgf_ts_peek(&queue, &dequeue_start, &queue_end));
	assert(dequeue_start == 200 && queue_end == 250);
}

static void test_overflow_keeps_newest_window(void)
{
	struct fstb_xgf_ts_queue queue = { 0 };
	unsigned long long dequeue_start;
	unsigned long long queue_end;

	fstb_xgf_ts_push(&queue, 1);
	fstb_xgf_ts_push(&queue, 2);
	fstb_xgf_ts_push(&queue, 3);
	fstb_xgf_ts_push(&queue, 4);
	fstb_xgf_ts_push(&queue, 5);
	assert(queue.count == FSTB_XGF_TS_QUEUE_DEPTH);
	fstb_xgf_ts_complete(&queue, 20);
	assert(fstb_xgf_ts_peek(&queue, &dequeue_start, &queue_end));
	assert(dequeue_start == 2 && queue_end == 20);
}

static void test_reversed_completion_is_discarded(void)
{
	struct fstb_xgf_ts_queue queue = { 0 };
	unsigned long long dequeue_start;
	unsigned long long queue_end;

	fstb_xgf_ts_push(&queue, 100);
	fstb_xgf_ts_complete(&queue, 99);
	assert(queue.count == 1);
	assert(!fstb_xgf_ts_peek(&queue, &dequeue_start, &queue_end));
}

static void test_multiple_in_flight_pairs(void)
{
	struct fstb_xgf_ts_queue queue = { 0 };
	unsigned long long dequeue_start;
	unsigned long long queue_end;

	fstb_xgf_ts_push(&queue, 100);
	fstb_xgf_ts_push(&queue, 200);
	fstb_xgf_ts_push(&queue, 300);
	fstb_xgf_ts_complete(&queue, 350);
	fstb_xgf_ts_complete(&queue, 250);

	assert(fstb_xgf_ts_peek(&queue, &dequeue_start, &queue_end));
	assert(dequeue_start == 100 && queue_end == 350);
	fstb_xgf_ts_pop(&queue);
	assert(fstb_xgf_ts_peek(&queue, &dequeue_start, &queue_end));
	assert(dequeue_start == 200 && queue_end == 250);
}

static void test_non_monotonic_push_is_ignored(void)
{
	struct fstb_xgf_ts_queue queue = { 0 };

	fstb_xgf_ts_push(&queue, 100);
	fstb_xgf_ts_push(&queue, 100);
	fstb_xgf_ts_push(&queue, 90);
	assert(queue.count == 1);
}

int main(void)
{
	test_fifo_completion();
	test_overflow_keeps_newest_window();
	test_reversed_completion_is_discarded();
	test_multiple_in_flight_pairs();
	test_non_monotonic_push_is_ignored();
	puts("fstb xgf queue tests: ok");
	return 0;
}
