/* SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause */
/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2022. All rights reserved.
 * Description: LZ4KD 4KB encoder (non-delta core)
 */

#if !defined(__KERNEL__)
#include "lz4kd.h"
#else
#include <linux/lz4kd.h>
#include <linux/module.h>
#endif

#include "lz4kd_private.h"
#include "lz4kd_encode_private.h"

enum {
	HT_LOG2 = 12,
	STEP_LOG2 = 5
};

static unsigned encode_state_bytes_min(void)
{
	enum {
		BYTES_LOG2 = HT_LOG2 + 1
	};

	return 1U << BYTES_LOG2;
}

unsigned lz4kd_encode_state_bytes_min(void)
{
	return encode_state_bytes_min();
}
#if defined(__KERNEL__)
EXPORT_SYMBOL(lz4kd_encode_state_bytes_min);
#endif

static inline uint_fast32_t encoded_bytes_min(
	uint_fast32_t nr_log2,
	uint_fast32_t in_max)
{
	return in_max < mask(nr_log2) ?
		TAG_BYTES_MAX + in_max :
		TAG_BYTES_MAX + size_bytes_count(in_max - mask(nr_log2)) + in_max;
}

static inline size_t exact_size_bytes_count(uint_fast32_t u)
{
	return (size_t)(u / BYTE_MAX) + 1;
}

static inline void update_utag(
	uint_fast32_t r_bytes_max,
	uint_fast32_t *utag,
	const uint_fast32_t nr_log2,
	const uint_fast32_t off_log2)
{
	const uint_fast32_t r_mask = mask(TAG_BITS_MAX - (off_log2 + nr_log2));

	*utag |= likely(r_bytes_max - REPEAT_MIN < r_mask) ?
		((r_bytes_max - REPEAT_MIN) << off_log2) : (r_mask << off_log2);
}

static inline uint8_t *out_size_bytes(
	uint8_t *out_at,
	uint8_t *const out_end,
	uint_fast32_t u)
{
	if (unlikely(out_at >= out_end ||
		     exact_size_bytes_count(u) > (size_t)(out_end - out_at)))
		return NULL;
	for (; u >= BYTE_MAX; u -= BYTE_MAX)
		*out_at++ = (uint8_t)BYTE_MAX;
	*out_at++ = (uint8_t)u;
	return out_at;
}

static inline uint8_t *out_utag_then_bytes_left(
	uint8_t *out_at,
	uint8_t *const out_end,
	uint_fast32_t utag,
	uint_fast32_t bytes_left)
{
	if (unlikely(out_at >= out_end ||
		     TAG_BYTES_MAX + exact_size_bytes_count(bytes_left) >
		     (size_t)(out_end - out_at)))
		return NULL;
	m_copy(out_at, &utag, TAG_BYTES_MAX);
	return out_size_bytes(out_at + TAG_BYTES_MAX, out_end, bytes_left);
}

static int out_tail(
	uint8_t *out_at,
	uint8_t *const out_end,
	const uint8_t *const out,
	const uint8_t *const nr0,
	const uint8_t *const in_end,
	const uint_fast32_t nr_log2,
	const uint_fast32_t off_log2)
{
	const uint_fast32_t nr_mask = mask(nr_log2);
	const uint_fast32_t r_log2 = TAG_BITS_MAX - (off_log2 + nr_log2);
	const uint_fast32_t nr_bytes_now = u_32(in_end - nr0);
	size_t needed;

	if (unlikely(out_at >= out_end))
		return LZ4K_STATUS_INCOMPRESSIBLE;
	needed = TAG_BYTES_MAX + (size_t)nr_bytes_now;
	if (nr_bytes_now >= nr_mask)
		needed += exact_size_bytes_count(nr_bytes_now - nr_mask);
	if (unlikely(needed > (size_t)(out_end - out_at)))
		return LZ4K_STATUS_INCOMPRESSIBLE;
	if (nr_bytes_now < nr_mask) {
		uint_fast32_t utag = (nr_bytes_now << (off_log2 + r_log2));

		m_copy(out_at, &utag, TAG_BYTES_MAX);
		out_at += TAG_BYTES_MAX;
	} else {
		uint_fast32_t bytes_left = nr_bytes_now - nr_mask;
		uint_fast32_t utag = (nr_mask << (off_log2 + r_log2));

		out_at = out_utag_then_bytes_left(out_at, out_end, utag,
						  bytes_left);
		if (unlikely(!out_at))
			return LZ4K_STATUS_INCOMPRESSIBLE;
	}
	m_copy(out_at, nr0, nr_bytes_now);
	return (int)(out_at + nr_bytes_now - out);
}

static inline int out_tail2(
	uint8_t *out_at,
	uint8_t *const out_end,
	const uint8_t *const out,
	const uint8_t *const r,
	const uint8_t *const in_end,
	const uint_fast32_t nr_log2,
	const uint_fast32_t off_log2)
{
	return r == in_end ? (int)(out_at - out) :
		out_tail(out_at, out_end, out, r, in_end, nr_log2, off_log2);
}

static uint8_t *out_non_repeat(
	uint8_t *out_at,
	uint8_t *const out_end,
	uint_fast32_t utag,
	const uint8_t *const nr0,
	const uint8_t *const r,
	const uint_fast32_t nr_log2,
	const uint_fast32_t off_log2)
{
	const uint_fast32_t nr_bytes_max = u_32(r - nr0);
	const uint_fast32_t nr_mask = mask(nr_log2);
	const uint_fast32_t r_log2 = TAG_BITS_MAX - (off_log2 + nr_log2);
	size_t hdr_bytes = TAG_BYTES_MAX;
	size_t rounded;

	if (nr_bytes_max >= nr_mask)
		hdr_bytes += exact_size_bytes_count(nr_bytes_max - nr_mask);
	if (unlikely(out_at >= out_end ||
		     hdr_bytes + (size_t)nr_bytes_max > (size_t)(out_end - out_at)))
		return NULL;
	if (likely(nr_bytes_max < nr_mask)) {
		utag |= (nr_bytes_max << (off_log2 + r_log2));
		m_copy(out_at, &utag, TAG_BYTES_MAX);
		out_at += TAG_BYTES_MAX;
	} else {
		uint_fast32_t bytes_left = nr_bytes_max - nr_mask;

		utag |= (nr_mask << (off_log2 + r_log2));
		out_at = out_utag_then_bytes_left(out_at, out_end, utag,
						  bytes_left);
		if (unlikely(!out_at))
			return NULL;
	}
	/* copy_x_while_total rounds up to NR_COPY_MIN; fall back if tight. */
	rounded = (size_t)round_up_to_log2(nr_bytes_max, NR_COPY_LOG2);
	if (likely((size_t)(out_end - out_at) >= rounded))
		copy_x_while_total(out_at, nr0, nr_bytes_max, NR_COPY_MIN);
	else
		m_copy(out_at, nr0, nr_bytes_max);
	return out_at + nr_bytes_max;
}

static inline uint8_t *out_r_bytes_left(
	uint8_t *out_at,
	uint8_t *const out_end,
	uint_fast32_t r_bytes_max,
	const uint_fast32_t nr_log2,
	const uint_fast32_t off_log2)
{
	const uint_fast32_t r_mask = mask(TAG_BITS_MAX - (off_log2 + nr_log2));

	return likely(r_bytes_max - REPEAT_MIN < r_mask) ?
		out_at :
		out_size_bytes(out_at, out_end,
			       r_bytes_max - REPEAT_MIN - r_mask);
}

static uint8_t *out_repeat(
	uint8_t *out_at,
	uint8_t *const out_end,
	uint_fast32_t utag,
	uint_fast32_t r_bytes_max,
	const uint_fast32_t nr_log2,
	const uint_fast32_t off_log2)
{
	const uint_fast32_t r_mask = mask(TAG_BITS_MAX - (off_log2 + nr_log2));

	if (unlikely(out_at >= out_end))
		return NULL;
	if (likely(r_bytes_max - REPEAT_MIN < r_mask)) {
		if (unlikely(TAG_BYTES_MAX > (size_t)(out_end - out_at)))
			return NULL;
		utag |= ((r_bytes_max - REPEAT_MIN) << off_log2);
		m_copy(out_at, &utag, TAG_BYTES_MAX);
		out_at += TAG_BYTES_MAX;
	} else {
		uint_fast32_t bytes_left = r_bytes_max - REPEAT_MIN - r_mask;

		utag |= (r_mask << off_log2);
		out_at = out_utag_then_bytes_left(out_at, out_end, utag,
						  bytes_left);
	}
	return out_at;
}

static inline uint8_t *out_tuple(
	uint8_t *out_at,
	uint8_t *const out_end,
	uint_fast32_t utag,
	const uint8_t *const nr0,
	const uint8_t *const r,
	uint_fast32_t r_bytes_max,
	const uint_fast32_t nr_log2,
	const uint_fast32_t off_log2)
{
	update_utag(r_bytes_max, &utag, nr_log2, off_log2);
	out_at = out_non_repeat(out_at, out_end, utag, nr0, r,
				nr_log2, off_log2);
	if (unlikely(!out_at))
		return NULL;
	return out_r_bytes_left(out_at, out_end, r_bytes_max,
				nr_log2, off_log2);
}

static const uint8_t *repeat_end(
	const uint8_t *q,
	const uint8_t *r,
	const uint8_t *const in_end_safe,
	const uint8_t *const in_end)
{
	q += REPEAT_MIN;
	r += REPEAT_MIN;
	do {
		const uint64_t x = read8_at(q) ^ read8_at(r);

		if (x) {
			const uint16_t ctz = (uint16_t)__builtin_ctzll(x);

			return r + (ctz >> BYTE_BITS_LOG2);
		}
		q += sizeof(uint64_t);
		r += sizeof(uint64_t);
	} while (likely(r <= in_end_safe));
	while (r < in_end) {
		if (*q != *r)
			return r;
		++q;
		++r;
	}
	return r;
}

static inline uint_fast32_t hash(const uint8_t *r)
{
	return hash64_5b(r, HT_LOG2);
}

static int encode_any(
	uint16_t *const ht,
	const uint8_t *const in0,
	const uint8_t *const in_end,
	uint8_t *const out,
	uint8_t *const out_end)
{
	enum {
		NR_LOG2 = NR_4KB_LOG2,
		OFF_LOG2 = BLOCK_4KB_LOG2
	};
	const size_t in_max = (size_t)(in_end - in0);
	uint8_t *out_at = out + 1; /* +1 for header */
	const uint8_t *in_end_safe;
	const uint8_t *r;
	const uint8_t *nr0;

	if (unlikely(in_max <= NR_COPY_MIN + 2))
		return out_tail(out_at, out_end, out, in0, in_end,
				NR_LOG2, OFF_LOG2);

	in_end_safe = in_end - NR_COPY_MIN;
	r = in0;
	nr0 = r++;
	for (; ; nr0 = r) {
		const uint8_t *q = NULL;
		uint_fast32_t step = 1 << STEP_LOG2;
		uint_fast32_t utag = 0;
		const uint8_t *r_end = NULL;
		uint_fast32_t r_bytes_max = 0;

		while (true) {
			if (unlikely(r > in_end_safe))
				return out_tail(out_at, out_end, out, nr0,
						in_end, NR_LOG2, OFF_LOG2);
			if (equal4(q = hashed(in0, ht, hash(r), r), r))
				break;
			++r;
			if (unlikely(r > in_end_safe))
				return out_tail(out_at, out_end, out, nr0,
						in_end, NR_LOG2, OFF_LOG2);
			if (equal4(q = hashed(in0, ht, hash(r), r), r))
				break;
			r += (++step >> STEP_LOG2);
		}
		utag = u_32(r - q);
		r_end = repeat_end(q, r, in_end_safe, in_end);
		r_bytes_max = u_32(r_end - r);
		if (unlikely(nr0 == r))
			out_at = out_repeat(out_at, out_end, utag, r_bytes_max,
					    NR_LOG2, OFF_LOG2);
		else
			out_at = out_tuple(out_at, out_end, utag, nr0, r,
					   r_bytes_max, NR_LOG2, OFF_LOG2);
		if (unlikely(!out_at))
			return LZ4K_STATUS_INCOMPRESSIBLE;
		if (unlikely((r += r_bytes_max) > in_end_safe))
			return out_tail2(out_at, out_end, out, r, in_end,
					 NR_LOG2, OFF_LOG2);
		ht[hash(r - 1)] = (uint16_t)(r - 1 - in0);
	}
}

int lz4kd_encode(
	void *const state,
	const void *const in,
	void *out,
	unsigned in_max,
	unsigned out_max,
	unsigned out_limit)
{
	const unsigned state_min = encode_state_bytes_min();

	if (unlikely(!state || !in || !out || !in_max || !out_max))
		return LZ4K_STATUS_FAILED;
	if (unlikely(in_max > (1U << BLOCK_4KB_LOG2)))
		return LZ4K_STATUS_FAILED;
	if (unlikely((uintptr_t)in + in_max < (uintptr_t)in ||
		     (uintptr_t)out + out_max < (uintptr_t)out ||
		     (uintptr_t)state + state_min < (uintptr_t)state))
		return LZ4K_STATUS_FAILED;
	if (!out_limit || out_limit > out_max)
		out_limit = out_max;
	if (unlikely(out_limit <= 1))
		return LZ4K_STATUS_INCOMPRESSIBLE;
	(void)encoded_bytes_min;
	m_set(state, 0, state_min);
	*((uint8_t *)out) = 0; /* lz4kd header */
	return encode_any((uint16_t *)state, (const uint8_t *)in,
			  (const uint8_t *)in + in_max,
			  (uint8_t *)out, (uint8_t *)out + out_limit);
}
#if defined(__KERNEL__)
EXPORT_SYMBOL(lz4kd_encode);
#endif

const char *lz4kd_version(void)
{
	return "2022.03.20-neocore";
}
#if defined(__KERNEL__)
EXPORT_SYMBOL(lz4kd_version);

MODULE_LICENSE("Dual BSD/GPL");
MODULE_DESCRIPTION("LZ4KD 4KB encoder");
#endif
