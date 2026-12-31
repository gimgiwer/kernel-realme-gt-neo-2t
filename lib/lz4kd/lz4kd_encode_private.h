/* SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause */
/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2022. All rights reserved.
 * Description: LZ4KD encoder private helpers (non-delta core)
 */

#ifndef _LZ4KD_ENCODE_PRIVATE_H
#define _LZ4KD_ENCODE_PRIVATE_H

#include "lz4kd_private.h"

enum {
	NR_COPY_LOG2 = 4,
	NR_COPY_MIN = 1 << NR_COPY_LOG2
};

static inline uint32_t u_32(int64_t i)
{
	return (uint32_t)i;
}

static inline uint_fast32_t size_bytes_count(uint_fast32_t u)
{
	return ((u + BYTE_MAX) >> BYTE_BITS) + 1;
}

static inline const uint8_t *hashed(
	const uint8_t *const in0,
	uint16_t *const ht,
	uint_fast32_t h,
	const uint8_t *r)
{
	const uint8_t *q = in0 + ht[h];

	ht[h] = (uint16_t)(r - in0);
	return q;
}

#endif /* _LZ4KD_ENCODE_PRIVATE_H */
