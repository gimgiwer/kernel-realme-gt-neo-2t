/* SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause */
/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2022. All rights reserved.
 * Description: LZ4KD private helpers (non-delta core)
 */

#ifndef _LZ4KD_PRIVATE_H
#define _LZ4KD_PRIVATE_H

#if !defined(__KERNEL__)
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#else
#include <linux/lz4kd.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/stddef.h>
#include <linux/limits.h>
#include <linux/compiler.h>

typedef uint64_t uint_fast32_t;
typedef int64_t int_fast32_t;
#endif

#if !defined(__KERNEL__)
#ifndef likely
#define likely(x)   __builtin_expect(!!(x), 1)
#endif
#ifndef unlikely
#define unlikely(x) __builtin_expect(!!(x), 0)
#endif
#endif

enum {
	BYTE_BITS = 8UL,
	WORD_BITS = 32U,
	DWORD_BITS = 64UL,
	BYTE_BITS_LOG2 = 3,
	BYTE_MAX = 255U,
	REPEAT_MIN = 4,
	TAG_BYTES_MAX = 3,
	TAG_BITS_MAX = TAG_BYTES_MAX * 8,
	BLOCK_4KB_LOG2 = 12,
	NR_4KB_LOG2 = 6,
	PATTERN_BYTES_MAX = 8
};

static inline uint32_t mask(uint_fast32_t log2)
{
	return (1U << log2) - 1U;
}

static inline uint64_t mask64(uint_fast32_t log2)
{
	return (1ULL << log2) - 1ULL;
}

static inline uint64_t min_u64(uint64_t a, uint64_t b)
{
	return a < b ? a : b;
}

static inline void m_copy(void *dst, const void *src, size_t total)
{
	(void)__builtin_memcpy(dst, src, total);
}

static inline void m_set(void *dst, uint8_t value, size_t total)
{
	(void)__builtin_memset(dst, value, total);
}

static inline uint64_t round_up_to_log2(uint64_t u, uint8_t log2)
{
	return (u + mask64(log2)) & ~mask64(log2);
}

static inline uint32_t read4_at(const void *p)
{
	uint32_t result;

	m_copy(&result, p, sizeof(result));
	return result;
}

static inline uint64_t read8_at(const void *p)
{
	uint64_t result;

	m_copy(&result, p, sizeof(result));
	return result;
}

static inline bool equal4(const uint8_t *const q, const uint8_t *const r)
{
	return read4_at(q) == read4_at(r);
}

static inline uint_fast32_t hash64v_5b(const uint64_t r, uint32_t shift)
{
	const uint64_t m = 889523592379ULL;
	const uint64_t up_shift = 24;

	return (uint32_t)(((r << up_shift) * m) >> (DWORD_BITS - shift));
}

static inline uint_fast32_t hash64_5b(const uint8_t *r, uint32_t shift)
{
	return hash64v_5b(read8_at(r), shift);
}

static inline void while_lt_copy_x(
	uint8_t *dst,
	const uint8_t *src,
	const uint8_t *dst_end,
	const size_t copy_min)
{
	for (; dst < dst_end; dst += copy_min, src += copy_min)
		m_copy(dst, src, copy_min);
}

static inline void copy_x_while_lt(
	uint8_t *dst,
	const uint8_t *src,
	const uint8_t *dst_end,
	const size_t copy_min)
{
	m_copy(dst, src, copy_min);
	while (dst + copy_min < dst_end) {
		dst += copy_min;
		src += copy_min;
		m_copy(dst, src, copy_min);
	}
}

static inline void copy_x_while_total(
	uint8_t *dst,
	const uint8_t *src,
	size_t total,
	const size_t copy_min)
{
	m_copy(dst, src, copy_min);
	for (; total > copy_min; total -= copy_min) {
		dst += copy_min;
		src += copy_min;
		m_copy(dst, src, copy_min);
	}
}

static inline void copy_2x(
	uint8_t *dst,
	const uint8_t *src,
	const size_t copy_min)
{
	m_copy(dst, src, copy_min);
	m_copy(dst + copy_min, src + copy_min, copy_min);
}

static inline void copy_2x_as_x2_while_lt(
	uint8_t *dst,
	const uint8_t *src,
	const uint8_t *dst_end,
	const size_t copy_min)
{
	copy_2x(dst, src, copy_min);
	while (dst + (copy_min << 1) < dst_end) {
		dst += (copy_min << 1);
		src += (copy_min << 1);
		copy_2x(dst, src, copy_min);
	}
}

static inline void while_lt_copy_2x_as_x2(
	uint8_t *dst,
	const uint8_t *src,
	const uint8_t *dst_end,
	const size_t copy_min)
{
	for (; dst < dst_end; dst += (copy_min << 1), src += (copy_min << 1))
		copy_2x(dst, src, copy_min);
}

#endif /* _LZ4KD_PRIVATE_H */
