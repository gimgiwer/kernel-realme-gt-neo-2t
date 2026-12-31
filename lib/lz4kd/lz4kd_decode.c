/* SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause */
/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2022. All rights reserved.
 * Description: LZ4KD 4KB decoder (non-delta core)
 */

#if !defined(__KERNEL__)
#include "lz4kd.h"
#else
#include <linux/lz4kd.h>
#include <linux/module.h>
#endif

#include "lz4kd_private.h"

static const uint8_t *get_size(
	uint_fast32_t *size,
	const uint8_t *in_at,
	const uint8_t *const in_end)
{
	uint_fast32_t u;

	do {
		if (unlikely(in_at >= in_end))
			return NULL;
		u = *(const uint8_t *)in_at++;
		if (unlikely(u > UINT_MAX - *size))
			return NULL;
		*size += u;
	} while (u == BYTE_MAX);
	return in_at;
}

static int end_of_block(
	const uint_fast32_t nr_bytes_max,
	const uint_fast32_t r_bytes_max,
	const uint8_t *const in_at,
	const uint8_t *const in_end,
	const uint8_t *const out,
	const uint8_t *const out_at)
{
	if (!nr_bytes_max)
		return LZ4K_STATUS_FAILED;
	if (r_bytes_max != REPEAT_MIN)
		return LZ4K_STATUS_FAILED;
	if (in_at != in_end)
		return LZ4K_STATUS_FAILED;
	return (int)(out_at - out);
}

enum {
	NR_COPY_MIN = 16,
	R_COPY_MIN = 16,
	R_COPY_SAFE_2X = (R_COPY_MIN << 1) - 1
};

static bool out_non_repeat(
	const uint8_t **in_at,
	uint8_t **out_at,
	uint_fast32_t nr_bytes_max,
	const uint8_t *const in_end,
	const uint8_t *const out_end)
{
	const size_t in_avail = (size_t)(in_end - *in_at);
	const size_t out_avail = (size_t)(out_end - *out_at);
	const uint8_t *in_copy_end;
	uint8_t *out_copy_end;

	if (unlikely(nr_bytes_max > in_avail || nr_bytes_max > out_avail))
		return false;
	in_copy_end = *in_at + nr_bytes_max;
	out_copy_end = *out_at + nr_bytes_max;
	if (likely(nr_bytes_max <= NR_COPY_MIN)) {
		if (likely(in_avail >= NR_COPY_MIN && out_avail >= NR_COPY_MIN))
			m_copy(*out_at, *in_at, NR_COPY_MIN);
		else
			m_copy(*out_at, *in_at, nr_bytes_max);
	} else {
		if (likely(in_avail >= NR_COPY_MIN &&
			   out_avail >= NR_COPY_MIN &&
			   nr_bytes_max <= in_avail - NR_COPY_MIN &&
			   nr_bytes_max <= out_avail - NR_COPY_MIN)) {
			m_copy(*out_at, *in_at, NR_COPY_MIN);
			copy_x_while_lt(*out_at + NR_COPY_MIN,
					*in_at + NR_COPY_MIN,
					out_copy_end, NR_COPY_MIN);
		} else {
			m_copy(*out_at, *in_at, nr_bytes_max);
		}
	}
	*in_at = in_copy_end;
	*out_at = out_copy_end;
	return true;
}

static void out_repeat_short(uint8_t *out_at, const uint8_t *out_from,
			     uint_fast32_t offset, uint_fast32_t r_bytes_max)
{
	if (!(offset & (offset - 1))) {
		uint64_t pattern;
		uint8_t *end = out_at + r_bytes_max;

		if (offset == 8) {
			pattern = read8_at(out_from);
		} else if (offset == 4) {
			pattern = read4_at(out_from) * 0x100000001ULL;
		} else if (offset == 2) {
			uint16_t pair;

			m_copy(&pair, out_from, sizeof(pair));
			pattern = pair * 0x1000100010001ULL;
		} else {
			pattern = *out_from * 0x101010101010101ULL;
		}
		do {
			m_copy(out_at, &pattern, 8);
			out_at += 8;
		} while (out_at < end);
		return;
	}
	if (offset >= 8) {
		copy_2x(out_at, out_from, 8);
	} else {
		/* A three-byte seed doubles the distance before copying words. */
		if (offset == 3) {
			m_copy(out_at, out_from, 3);
			out_at += 3;
		}
		copy_2x(out_at, out_from, 4);
		copy_2x(out_at + 8, out_from + 8, 4);
	}
}

static void out_repeat_slow(
	uint_fast32_t r_bytes_max,
	uint_fast32_t offset,
	uint8_t *out_at,
	const uint8_t *out_from)
{
	if (offset == 1) {
		m_set(out_at, *out_from, r_bytes_max);
	} else {
		/* Non-overlapping geometric doubling avoids memcpy overlap UB. */
		size_t copied = offset;
		size_t rem = r_bytes_max;

		while (rem > 0) {
			size_t chunk = copied < rem ? copied : rem;

			m_copy(out_at, out_from, chunk);
			out_at += chunk;
			rem -= chunk;
			copied += chunk;
		}
	}
}

static int decode(
	const uint8_t *in_at,
	uint8_t *const out,
	const uint8_t *const in_end,
	const uint8_t *const out_end,
	const uint_fast32_t nr_log2,
	const uint_fast32_t off_log2)
{
	const uint_fast32_t r_log2 = TAG_BITS_MAX - (off_log2 + nr_log2);
	uint8_t *out_at = out;

	while (likely((size_t)(in_end - in_at) >= TAG_BYTES_MAX)) {
		const uint_fast32_t utag = read4_at(in_at - 1) >> BYTE_BITS;
		const uint_fast32_t offset = utag & mask(off_log2);
		uint_fast32_t nr_bytes_max = utag >> (off_log2 + r_log2);
		uint_fast32_t r_bytes_max =
			((utag >> off_log2) & mask(r_log2)) + REPEAT_MIN;
		const uint8_t *out_from;
		uint8_t *out_copy_end;
		size_t out_avail;
		bool safe_2x;

		in_at += TAG_BYTES_MAX;
		if (unlikely(nr_bytes_max == mask(nr_log2))) {
			in_at = get_size(&nr_bytes_max, in_at, in_end);
			if (unlikely(!in_at))
				return LZ4K_STATUS_READ_ERROR;
		}
		if (!out_non_repeat(&in_at, &out_at, nr_bytes_max,
				    in_end, out_end))
			return LZ4K_STATUS_FAILED;
		if (unlikely(r_bytes_max == mask(r_log2) + REPEAT_MIN)) {
			in_at = get_size(&r_bytes_max, in_at, in_end);
			if (unlikely(!in_at))
				return LZ4K_STATUS_READ_ERROR;
		}
		if (offset == 0)
			return end_of_block(nr_bytes_max, r_bytes_max, in_at,
					    in_end, out, out_at);
		if (unlikely(offset > (size_t)(out_at - out)))
			return LZ4K_STATUS_FAILED;
		out_avail = (size_t)(out_end - out_at);
		if (unlikely(r_bytes_max > out_avail))
			return LZ4K_STATUS_FAILED;
		out_from = out_at - offset;
		out_copy_end = out_at + r_bytes_max;
		safe_2x = out_avail >= R_COPY_SAFE_2X &&
			  r_bytes_max <= out_avail - R_COPY_SAFE_2X;
		if (likely(offset >= R_COPY_MIN && safe_2x)) {
			copy_2x_as_x2_while_lt(out_at, out_from, out_copy_end,
					       R_COPY_MIN);
		} else if (safe_2x && (r_bytes_max <= 16 || !(offset & (offset - 1)))) {
			out_repeat_short(out_at, out_from, offset, r_bytes_max);
		} else {
			out_repeat_slow(r_bytes_max, offset, out_at, out_from);
		}
		out_at = out_copy_end;
	}
	return in_at == in_end ? (int)(out_at - out) : LZ4K_STATUS_FAILED;
}

static int decode_pattern_4kb(
	const uint8_t *const in,
	uint8_t *const out,
	const uint8_t *const out_end)
{
	const uint64_t pattern = read8_at(in);
	const size_t out_len = (size_t)(out_end - out);
	uint8_t *o = out;

	if (unlikely(out_len < sizeof(pattern) ||
		     (out_len % sizeof(pattern)) != 0))
		return LZ4K_STATUS_FAILED;
	for (; o < out_end; o += sizeof(pattern))
		m_copy(o, &pattern, sizeof(pattern));
	return (int)out_len;
}

int lz4kd_decode(
	const void *in,
	void *const out,
	unsigned in_max,
	unsigned out_max)
{
	const size_t clamped_out = (size_t)min_u64(out_max, 1U << BLOCK_4KB_LOG2);
	const uint8_t *in_end;
	const uint8_t *out_end;

	if (unlikely(!in || !out || !out_max))
		return LZ4K_STATUS_FAILED;
	if (unlikely(in_max <= 1 + TAG_BYTES_MAX))
		return LZ4K_STATUS_FAILED;
	if (unlikely((uintptr_t)in + in_max < (uintptr_t)in ||
		     (uintptr_t)out + clamped_out < (uintptr_t)out))
		return LZ4K_STATUS_FAILED;
	in_end = (const uint8_t *)in + in_max;
	out_end = (uint8_t *)out + clamped_out;
	/* Non-delta lz4kd_encode() always writes header byte 0x00. */
	if (unlikely(in_max == PATTERN_BYTES_MAX &&
		     ((const uint8_t *)in)[0] != 0))
		return decode_pattern_4kb((const uint8_t *)in,
					  (uint8_t *)out, out_end);
	return decode((const uint8_t *)in + 1, (uint8_t *)out,
		      in_end, out_end, NR_4KB_LOG2, BLOCK_4KB_LOG2);
}
#if defined(__KERNEL__)
EXPORT_SYMBOL(lz4kd_decode);

MODULE_LICENSE("Dual BSD/GPL");
MODULE_DESCRIPTION("LZ4KD 4KB decoder");
#endif
