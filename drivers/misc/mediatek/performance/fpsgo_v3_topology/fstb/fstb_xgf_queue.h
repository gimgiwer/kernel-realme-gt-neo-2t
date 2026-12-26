/* SPDX-License-Identifier: GPL-2.0 */
#ifndef FSTB_XGF_QUEUE_H
#define FSTB_XGF_QUEUE_H

#define FSTB_XGF_TS_QUEUE_DEPTH 4

struct fstb_xgf_ts_queue {
	unsigned long long dequeue_start_ts[FSTB_XGF_TS_QUEUE_DEPTH];
	unsigned long long queue_end_ts[FSTB_XGF_TS_QUEUE_DEPTH];
	unsigned int head;
	unsigned int count;
};

static inline unsigned int
fstb_xgf_ts_index(const struct fstb_xgf_ts_queue *queue, unsigned int offset)
{
	return (queue->head + offset) % FSTB_XGF_TS_QUEUE_DEPTH;
}

static inline void fstb_xgf_ts_pop(struct fstb_xgf_ts_queue *queue)
{
	unsigned int index;

	if (!queue->count)
		return;
	index = queue->head;
	queue->dequeue_start_ts[index] = 0;
	queue->queue_end_ts[index] = 0;
	queue->head = (queue->head + 1) % FSTB_XGF_TS_QUEUE_DEPTH;
	queue->count--;
}

static inline void fstb_xgf_ts_push(struct fstb_xgf_ts_queue *queue,
				    unsigned long long dequeue_start_ts)
{
	unsigned int index;
	unsigned int tail;

	if (!dequeue_start_ts)
		return;
	if (queue->count) {
		tail = fstb_xgf_ts_index(queue, queue->count - 1);
		if (dequeue_start_ts <= queue->dequeue_start_ts[tail])
			return;
	}
	if (queue->count == FSTB_XGF_TS_QUEUE_DEPTH)
		fstb_xgf_ts_pop(queue);
	index = fstb_xgf_ts_index(queue, queue->count);
	queue->dequeue_start_ts[index] = dequeue_start_ts;
	queue->queue_end_ts[index] = 0;
	queue->count++;
}

static inline void fstb_xgf_ts_complete(struct fstb_xgf_ts_queue *queue,
					unsigned long long queue_end_ts)
{
	unsigned int i;
	unsigned int index;

	if (!queue_end_ts)
		return;
	for (i = 0; i < queue->count; i++) {
		index = fstb_xgf_ts_index(queue, i);
		if (queue->queue_end_ts[index])
			continue;
		if (queue_end_ts <= queue->dequeue_start_ts[index])
			return;
		queue->queue_end_ts[index] = queue_end_ts;
		return;
	}
}

static inline int fstb_xgf_ts_peek(struct fstb_xgf_ts_queue *queue,
				   unsigned long long *dequeue_start_ts,
				   unsigned long long *queue_end_ts)
{
	unsigned int index;

	while (queue->count) {
		index = queue->head;
		if (!queue->queue_end_ts[index])
			return 0;
		if (queue->queue_end_ts[index] <=
		    queue->dequeue_start_ts[index]) {
			fstb_xgf_ts_pop(queue);
			continue;
		}
		*dequeue_start_ts = queue->dequeue_start_ts[index];
		*queue_end_ts = queue->queue_end_ts[index];
		return 1;
	}
	return 0;
}

#endif
