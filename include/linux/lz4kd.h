/* SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause */
/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2022. All rights reserved.
 * Description: LZ4KD 4KB compression algorithm (non-delta core)
 */

#ifndef _LZ4KD_H
#define _LZ4KD_H

typedef enum {
	LZ4K_STATUS_INCOMPRESSIBLE =  0,
	LZ4K_STATUS_FAILED         = -1,
	LZ4K_STATUS_READ_ERROR     = -2,
	LZ4K_STATUS_WRITE_ERROR    = -3
} lz4kd_status;

const char *lz4kd_version(void);
unsigned lz4kd_encode_state_bytes_min(void);

int lz4kd_encode(
	void *const state,
	const void *const in,
	void *out,
	unsigned in_max,
	unsigned out_max,
	unsigned out_limit);

int lz4kd_decode(
	const void *in,
	void *const out,
	unsigned in_max,
	unsigned out_max);

#endif /* _LZ4KD_H */
