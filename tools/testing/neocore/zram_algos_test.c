// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Copyright (C) 2026 gimgiwer
 *
 * Host ASan/UBSan verification harness for lzo, lzo-rle, lz4, lz4kd, and zstd.
 * Build & run:
 *   clang -O2 -march=native -DCONFIG_64BIT -Wall -Wextra -Werror \
 *     -Wno-unused-function -Wno-declaration-after-statement -fsanitize=address,undefined \
 *     -Itools/testing/neocore/zram_shim -Ilib/lz4kd -include linux/kernel.h \
 *     tools/testing/neocore/zram_algos_test.c \
 *     lib/lz4kd/lz4kd_encode.c lib/lz4kd/lz4kd_decode.c \
 *     lib/lz4/lz4_compress.c lib/lz4/lz4_decompress.c \
 *     lib/zstd/[a-z]*.c lib/xxhash.c -fno-sanitize-recover=all \
 *     -o /tmp/zram_algos_test && /tmp/zram_algos_test
 */

#include <assert.h>
#include <dlfcn.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "linux/types.h"
#include "linux/kernel.h"
#include "linux/module.h"
#include "asm/unaligned.h"
#define CONFIG_HAVE_EFFICIENT_UNALIGNED_ACCESS 1
#define CONFIG_ARM64 1
#undef __BIG_ENDIAN
#ifndef __LITTLE_ENDIAN
#define __LITTLE_ENDIAN 1234
#endif

/* Include LZO sources inside this translation unit via STATIC/shim macros. */
#define STATIC 1
#include "linux/lzo.h"
#include "../../../lib/lzo/lzodefs.h"
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
#include "../../../lib/lzo/lzo1x_compress.c"
#include "../../../lib/lzo/lzo1x_decompress_safe.c"
#pragma clang diagnostic pop

#include "linux/lz4kd.h"
#include "linux/lz4.h"
#include "linux/zstd.h"

static uint32_t xorshift32(uint32_t *s)
{
	uint32_t x = *s;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*s = x;
	return x;
}

static void fill_pattern(uint8_t *buf, size_t len, int kind, uint32_t seed)
{
	uint32_t rng = seed ? seed : 0x9e3779b9u;

	memset(buf, 0, len);
	switch (kind) {
	case 0: /* all zeros */
		break;
	case 1: /* sparse zero-heavy Android/ART-like page */
		for (size_t i = 0; i < len; i += 64) {
			uint32_t v = xorshift32(&rng);

			if (i + 4 <= len)
				memcpy(buf + i, &v, 4);
		}
		break;
	case 2: /* periodic pattern with varying period (seed) */
		for (size_t i = 0; i < len; i++)
			buf[i] = (uint8_t)((i % (seed + 1)) * 13 + 7);
		break;
	case 3: /* pseudo-ELF / text */
		for (size_t i = 0; i < len; i++) {
			uint32_t r = xorshift32(&rng);

			buf[i] = (r % 5 == 0) ? 0 : (uint8_t)(' ' + (r % 95));
		}
		if (len >= 4)
			memcpy(buf, "\x7f" "ELF", 4);
		break;
	case 4: /* pseudo-random incompressible */
		for (size_t i = 0; i < len; i++)
			buf[i] = (uint8_t)(xorshift32(&rng) & 0xff);
		break;
	case 5: /* XML records with a binary tail */
		for (size_t i = 0; i + 64 <= len * 3 / 4; i += 64)
			snprintf(
				(char *)buf + i, 64,
				"<device id='%u' type='speaker' rate='48000'/>",
				xorshift32(&rng));
		for (size_t i = len * 3 / 4; i < len; i++)
			buf[i] = xorshift32(&rng);
		break;
	}
}

static void test_lzo_family(void)
{
	uint8_t src[4096], dst[lzo1x_worst_compress(4096)], out[4096];
	uint8_t wrk[LZO1X_1_MEM_COMPRESS];

	/* 4 KiB round-trips for both classic lzo and lzo-rle */
	for (int kind = 0; kind < 6; kind++) {
		int iters = (kind == 2) ? 64 : 8;

		for (int it = 0; it < iters; it++) {
			fill_pattern(src, sizeof(src), kind, (uint32_t)(it + 1));

			size_t c0 = sizeof(dst), d0 = sizeof(out);
			assert(lzo1x_1_compress(src, sizeof(src), dst, &c0, wrk) == LZO_E_OK);
			assert(lzo1x_decompress_safe(dst, c0, out, &d0) == LZO_E_OK);
			assert(d0 == sizeof(src) && memcmp(src, out, sizeof(src)) == 0);
			assert(lzo1x_decompress_safe(dst, c0 - 1, out, &d0) != LZO_E_OK);

			size_t c1 = sizeof(dst), d1 = sizeof(out);
			memset(out, 0xa5, sizeof(out));
			assert(lzorle1x_1_compress(src, sizeof(src), dst, &c1, wrk) == LZO_E_OK);
			assert(lzo1x_decompress_safe(dst, c1, out, &d1) == LZO_E_OK);
			assert(d1 == sizeof(src) && memcmp(src, out, sizeof(src)) == 0);
			assert(lzo1x_decompress_safe(dst, c1 - 1, out, &d1) != LZO_E_OK);
		}
	}

	/* Short inputs 0..64 B */
	for (size_t n = 0; n <= 64; n++) {
		fill_pattern(src, n, 3, (uint32_t)(n + 11));
		size_t c0 = sizeof(dst), d0 = sizeof(out);
		assert(lzo1x_1_compress(src, n, dst, &c0, wrk) == LZO_E_OK);
		assert(lzo1x_decompress_safe(dst, c0, out, &d0) == LZO_E_OK);
		assert(d0 == n && (n == 0 || memcmp(src, out, n) == 0));

		size_t c1 = sizeof(dst), d1 = sizeof(out);
		assert(lzorle1x_1_compress(src, n, dst, &c1, wrk) == LZO_E_OK);
		assert(lzo1x_decompress_safe(dst, c1, out, &d1) == LZO_E_OK);
		assert(d1 == n && (n == 0 || memcmp(src, out, n) == 0));
	}

	/* Zero-scanner bounds across lengths that enter lzo1x_1_do_compress()
	 * (l >= 32) and hit ip_end - ip in {1, 2, 3} with dv == 0. */
	for (size_t n = 32; n <= 96; n++) {
		memset(src, 0, n);
		size_t c1 = sizeof(dst), d1 = sizeof(out);
		assert(lzorle1x_1_compress(src, n, dst, &c1, wrk) == LZO_E_OK);
		assert(lzo1x_decompress_safe(dst, c1, out, &d1) == LZO_E_OK);
		assert(d1 == n && memcmp(src, out, n) == 0);
	}
	for (size_t pref = 11; pref <= 32; pref++) {
		for (size_t zlen = 21; zlen <= 24; zlen++) {
			size_t n = pref + zlen;
			fill_pattern(src, pref, 4, (uint32_t)(pref + 100));
			memset(src + pref, 0, zlen);
			size_t c1 = sizeof(dst), d1 = sizeof(out);
			assert(lzorle1x_1_compress(src, n, dst, &c1, wrk) == LZO_E_OK);
			assert(lzo1x_decompress_safe(dst, c1, out, &d1) == LZO_E_OK);
			assert(d1 == n && memcmp(src, out, n) == 0);
		}
	}

	/* Adversarial / truncated fuzzing into lzo1x_decompress_safe */
	uint32_t rng = 0x13579bdfu;
	uint8_t fuzz[256];
	for (int i = 0; i < 4000; i++) {
		size_t flen = xorshift32(&rng) % sizeof(fuzz);
		for (size_t j = 0; j < flen; j++)
			fuzz[j] = (uint8_t)(xorshift32(&rng) & 0xff);
		if (i % 4 == 0 && flen >= 2) {
			fuzz[0] = 17;
			fuzz[1] = 1;
		}
		size_t dlen = sizeof(out);
		(void)lzo1x_decompress_safe(fuzz, flen, out, &dlen);
	}
	printf("[PASS] lzo / lzo-rle round-trip, short inputs, compat, and fuzz\n");
}

static void test_lz4kd(void)
{
	const unsigned state_sz = lz4kd_encode_state_bytes_min();
	uint8_t *state = malloc(state_sz);
	uint8_t src[4096], dst[8192], out[4096];

	assert(state != NULL && state_sz == 8192);
	assert(lz4kd_version() != NULL);

	/* Invalid arg checks */
	assert(lz4kd_encode(NULL, src, dst, 4096, 8192, 0) < 0);
	assert(lz4kd_encode(state, NULL, dst, 4096, 8192, 0) < 0);
	assert(lz4kd_encode(state, src, NULL, 4096, 8192, 0) < 0);
	assert(lz4kd_encode(state, src, dst, 0, 8192, 0) < 0);
	assert(lz4kd_encode(state, src, dst, 4097, 8192, 0) < 0);
	assert(lz4kd_decode(NULL, out, 16, 4096) < 0);
	assert(lz4kd_decode(dst, NULL, 16, 4096) < 0);
	assert(lz4kd_decode(dst, out, 3, 4096) < 0);
	assert(lz4kd_decode(dst, out, 16, 0) < 0);

	/* 4 KiB round-trips across all workloads + ZRAM 2-page & exact-4KB limits */
	for (int kind = 0; kind < 6; kind++) {
		int iters = (kind == 2) ? 64 : 8;

		for (int it = 0; it < iters; it++) {
			fill_pattern(src, sizeof(src), kind, (uint32_t)(it + 1));

			/* ZRAM-style: out_max=8192, out_limit=4096 */
			int c = lz4kd_encode(state, src, dst, sizeof(src), 8192, 4096);
			if (kind == 4 || kind == 3) {
				assert(c == LZ4K_STATUS_INCOMPRESSIBLE || (c > 0 && c <= 4096));
			} else if (!(c > 0 && c <= 4096)) {
				fprintf(stderr, "FAIL kind=%d it=%d c=%d\n", kind, it, c);
				abort();
			}
			if (c > 0) {
				memset(out, 0x5a, sizeof(out));
				int d = lz4kd_decode(dst, out, (unsigned)c, sizeof(out));
				assert(d == (int)sizeof(src));
				assert(memcmp(src, out, sizeof(src)) == 0);

				/* Truncated stream must fail */
				assert(lz4kd_decode(dst, out, (unsigned)(c - 1), sizeof(out)) <= 0);
			}

			/* Exact 4KB dst (out_max=4096, out_limit=0) */
			int c2 = lz4kd_encode(state, src, dst, sizeof(src), 4096, 0);
			assert(c2 == c);

			/* Tight dst boundary below compressed size must return 0 (no overflow) */
			if (c > 2) {
				uint8_t *tight = malloc((size_t)(c - 1));
				assert(tight != NULL);
				assert(lz4kd_encode(state, src, tight, sizeof(src),
						    (unsigned)(c - 1), 0) == 0);
				free(tight);
			}
			/* Exact dst boundary equal to compressed size must succeed */
			if (c > 0) {
				uint8_t *exact = malloc((size_t)c);
				assert(exact != NULL);
				int ce = lz4kd_encode(state, src, exact, sizeof(src),
						      (unsigned)c, 0);
				assert(ce == c);
				int de = lz4kd_decode(exact, out, (unsigned)ce, sizeof(out));
				assert(de == (int)sizeof(src));
				assert(memcmp(src, out, sizeof(src)) == 0);
				free(exact);
			}
		}
	}

	/* Short inputs 1..64 B (including 4-byte input producing 8-byte output) */
	for (unsigned n = 1; n <= 64; n++) {
		fill_pattern(src, n, 3, n + 7);
		int c = lz4kd_encode(state, src, dst, n, sizeof(dst), 0);
		assert(c > 0);
		memset(out, 0x3c, sizeof(out));
		int d = lz4kd_decode(dst, out, (unsigned)c, n);
		assert(d == (int)n);
		assert(memcmp(src, out, n) == 0);
	}

	/* Unaligned pattern decode (8-byte non-zero header) */
	uint8_t pat_buf[9];
	pat_buf[0] = 0x00;
	pat_buf[1] = 0x11;
	memset(pat_buf + 2, 0x22, 7);
	uint8_t unaligned_out[4097];
	assert(lz4kd_decode(pat_buf + 1, unaligned_out + 1, 8, 4096) == 4096);
	assert(unaligned_out[1] == 0x11 && unaligned_out[2] == 0x22);
	assert(lz4kd_decode(pat_buf + 1, unaligned_out, 8, 13) < 0);

	/* Adversarial / mutated fuzzing into lz4kd_decode */
	uint32_t rng = 0x2468ace1u;
	uint8_t fuzz[256];
	for (int i = 0; i < 8000; i++) {
		unsigned flen = xorshift32(&rng) % sizeof(fuzz);
		for (unsigned j = 0; j < flen; j++)
			fuzz[j] = (uint8_t)(xorshift32(&rng) & 0xff);
		if (i % 2 == 0 && flen > 0)
			fuzz[0] = 0;
		unsigned out_cap = (i % 5 == 0) ? (xorshift32(&rng) % 64) : 4096;
		(void)lz4kd_decode(fuzz, out, flen, out_cap);
	}

	/* Mutate valid compressed page and ensure decoder never crashes/UBs */
	fill_pattern(src, sizeof(src), 1, 42);
	int valid_c = lz4kd_encode(state, src, dst, sizeof(src), 8192, 4096);
	assert(valid_c > 0);
	for (int i = 0; i < 1000; i++) {
		uint8_t mut[4096];
		memcpy(mut, dst, (size_t)valid_c);
		unsigned flips = 1 + (xorshift32(&rng) % 4);
		for (unsigned f = 0; f < flips; f++)
			mut[xorshift32(&rng) % (unsigned)valid_c] ^=
				(uint8_t)(1u << (xorshift32(&rng) % 8));
		(void)lz4kd_decode(mut, out, (unsigned)valid_c, sizeof(out));
	}

	free(state);
	printf("[PASS] lz4kd round-trip, short inputs, exact/tight bounds, unaligned pattern, and fuzz\n");
}

/* Mirrors crypto/lzo-rle.c and crypto/lz4kd.c return-value contracts. */
#define TEST_EINVAL (-22)
#define TEST_ENOSPC (-28)

static int wrap_lzorle_compress(const uint8_t *src, unsigned int slen,
				uint8_t *dst, unsigned int *dlen, void *ctx)
{
	size_t tmp_len = *dlen;

	if (tmp_len < lzo1x_worst_compress((size_t)slen))
		return TEST_ENOSPC;
	if (lzorle1x_1_compress(src, slen, dst, &tmp_len, ctx) != LZO_E_OK)
		return TEST_EINVAL;
	*dlen = (unsigned int)tmp_len;
	return 0;
}

static int wrap_lz4kd_compress(const uint8_t *src, unsigned int slen,
			       uint8_t *dst, unsigned int *dlen, void *ctx)
{
	int ret = lz4kd_encode(ctx, src, dst, slen, *dlen, *dlen);

	if (ret < 0)
		return TEST_EINVAL;
	if (ret == 0)
		return TEST_ENOSPC;
	*dlen = (unsigned int)ret;
	return 0;
}

static void test_crypto_wrapper_contracts(void)
{
	uint8_t lzo_wrk[LZO1X_1_MEM_COMPRESS];
	void *kd_state = malloc(lz4kd_encode_state_bytes_min());
	uint8_t src[4096], dst[8192], out[4096];
	unsigned int dlen;

	assert(kd_state != NULL);
	fill_pattern(src, sizeof(src), 4, 0xdeadbeefu);

	/* lzo-rle capacity rejection */
	dlen = 1;
	assert(wrap_lzorle_compress(src, 1, dst, &dlen, lzo_wrk) == TEST_ENOSPC);
	dlen = 131072;
	assert(wrap_lzorle_compress(src, 131072, dst, &dlen, lzo_wrk) == TEST_ENOSPC);
	/* lzo-rle ZRAM 2*PAGE_SIZE buffer succeeds and round-trips */
	dlen = sizeof(dst);
	assert(wrap_lzorle_compress(src, sizeof(src), dst, &dlen, lzo_wrk) == 0);
	assert(dlen > 0 && dlen <= sizeof(dst));
	{
		size_t out_len = sizeof(out);
		assert(lzo1x_decompress_safe(dst, dlen, out, &out_len) == LZO_E_OK);
		assert(out_len == sizeof(src) && memcmp(src, out, sizeof(src)) == 0);
	}

	/* lz4kd generic caller capacity rejection (no unwritten success) */
	dlen = 2;
	assert(wrap_lz4kd_compress(src, 1, dst, &dlen, kd_state) == TEST_ENOSPC);
	dlen = sizeof(src);
	assert(wrap_lz4kd_compress(src, sizeof(src), dst, &dlen, kd_state) == TEST_ENOSPC);

	/* lz4kd ZRAM 2*PAGE_SIZE incompressible page emits valid literal stream > PAGE_SIZE */
	dlen = sizeof(dst);
	assert(wrap_lz4kd_compress(src, sizeof(src), dst, &dlen, kd_state) == 0);
	assert(dlen > sizeof(src) && dlen <= sizeof(dst));
	memset(out, 0x77, sizeof(out));
	assert(lz4kd_decode(dst, out, dlen, sizeof(out)) == (int)sizeof(src));
	assert(memcmp(src, out, sizeof(src)) == 0);

	free(kd_state);
	printf("[PASS] crypto wrapper contracts (lzo-rle & lz4kd)\n");
}

static void test_lz4kd_offsets(void)
{
	for (unsigned off = 1; off <= 16; off++) {
		for (unsigned len = 4; len <= 96; len++) {
			uint8_t block[1 + 3 + 16 + 1] = { 0 };
			unsigned match = len - 4;
			unsigned tag = (off << 18) |
				       ((match < 63 ? match : 63) << 12) | off;
			unsigned n = 4 + off;

			memcpy(block + 1, &tag, 3);
			for (unsigned i = 0; i < off; i++)
				block[4 + i] = i + 1;
			if (match >= 63)
				block[n++] = match - 63;

			/* Exact fit, then either side of the paired-copy threshold. */
			const int slack[] = { -1, 0, 30, 31 };
			for (unsigned i = 0; i < ARRAY_SIZE(slack); i++) {
				int size = off + len;
				int cap = size + slack[i];
				uint8_t *out = malloc(cap);

				assert(out);
				int ret = lz4kd_decode(block, out, n, cap);
				if (cap < size) {
					assert(ret < 0);
				} else {
					assert(ret == size);
					for (int j = 0; j < size; j++)
						assert(out[j] == j % off + 1);
				}
				free(out);
			}
		}
	}
	puts("[PASS] lz4kd distances 1..16 and copy boundaries");
}

static void test_lz4(void)
{
	uint8_t src[4096], out[4096], dst[LZ4_COMPRESSBOUND(4096)];
	LZ4_stream_t work;
	uint32_t rng = 12345;

	for (int kind = 0; kind < 6; kind++) {
		for (unsigned period = 1; period <= (kind == 2 ? 64 : 8);
		     period++) {
			fill_pattern(src, sizeof(src), kind, period - 1);
			int n = LZ4_compress_default((char *)src, (char *)dst,
						     sizeof(src), sizeof(dst),
						     &work);

			assert(n > 0);
			assert(LZ4_decompress_safe((char *)dst, (char *)out, n,
						   sizeof(out)) == sizeof(out));
			assert(!memcmp(src, out, sizeof(src)));
			assert(LZ4_decompress_safe((char *)dst, (char *)out, n,
						   sizeof(out) - 1) < 0);
			if (period != 1 && period != 32)
				continue;
			for (int cut = 0; cut < n; cut++) {
				char *in = malloc(cut + 1);

				assert(in);
				memcpy(in + 1, dst, cut);
				/* A prefix may itself be a valid shorter block. */
				assert(LZ4_decompress_safe(in + 1, (char *)out,
							   cut, sizeof(out)) <
				       (int)sizeof(out));
				free(in);
			}
		}
	}
	for (int i = 0; i < 10000; i++) {
		int n = 1 + xorshift32(&rng) % 256;
		int cap = 1 + xorshift32(&rng) % sizeof(out);
		char *in = malloc(n), *buf = malloc(cap);

		assert(in && buf);
		fill_pattern((uint8_t *)in, n, 4, rng);
		assert(LZ4_decompress_safe(in, buf, n, cap) <= cap);
		free(buf);
		free(in);
	}
	puts("[PASS] lz4 round-trip, truncation, and bounded decode");
}

static void test_lz4_sizes(__typeof__(&LZ4_compress_default) compress,
			   __typeof__(&LZ4_decompress_safe) decompress)
{
	const int sizes[] = { 0, 1, 4, 12, 13, 15, 16, 31, 32, 63, 64, 65,
			      255, 256, 4095, 4096, 4097, 65535, 65536, 65546,
			      65547, 131072, 262144 };
	LZ4_stream_t work;

	for (size_t i = 0; i < ARRAY_SIZE(sizes); i++) {
		int len = sizes[i], bound = LZ4_compressBound(len);
		char *src = malloc(len + 1), *block = malloc(bound);
		char *out = malloc(len + 1);

		assert(src && block && out);
		for (int kind = 0; kind < 6; kind++) {
			fill_pattern((uint8_t *)src + 1, len, kind, 31);
			int n = compress(src + 1, block, len, bound, &work);

			assert(n > 0 && n <= bound);
			assert(decompress(block, out + 1, n, len) == len);
			assert(!memcmp(src + 1, out + 1, len));
			for (int pass = 0; pass < 3; pass++) {
				int target = pass == 0 ? (len + 1) / 2 : len + pass - 1;
				int want = min(len, target);
				char *exact = malloc(n), *prefix = malloc(target + 1);

				assert(exact && prefix);
				memcpy(exact, block, n);
				int got = LZ4_decompress_safe_partial(exact, prefix + 1,
								      n, target, target);
				if (got != want) fprintf(stderr, "len=%d target=%d got=%d kind=%d n=%d\n",len,target,got,kind,n);
				assert(got == want);
				assert(!memcmp(src + 1, prefix + 1, want));
				free(prefix);
				free(exact);
			}
		}
		free(out);
		free(block);
		free(src);
	}
}

static void test_lz4_reference(const char *path)
{
	void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	LZ4_stream_t work;
	uint8_t src[4096];
	char block[LZ4_COMPRESSBOUND(4096)];
	uint32_t rng = 913;

	assert(handle);
	__typeof__(&LZ4_compress_default) encode = dlsym(handle, "LZ4_compress_default");
	__typeof__(&LZ4_decompress_safe) decode = dlsym(handle, "LZ4_decompress_safe");
	assert(encode && decode);
	test_lz4_sizes(encode, LZ4_decompress_safe);
	test_lz4_sizes(LZ4_compress_default, decode);

	for (int i = 0; i < 30000; i++) {
		fill_pattern(src, sizeof(src), i % 6, 1 + xorshift32(&rng) % 128);
		int n = LZ4_compress_default((char *)src, block, sizeof(src),
					     sizeof(block), &work);

		assert(n > 0);
		for (int mode = 0; mode < 4; mode++) {
			int len = mode == 0 ? xorshift32(&rng) % n : (unsigned int)n;
			int cap = xorshift32(&rng) % sizeof(src);
			char *in = malloc(len + 1), *a = malloc(cap + 1), *b = malloc(cap + 1);

			assert(in && a && b);
			memcpy(in + 1, block, len);
			if (mode == 1)
				in[1 + xorshift32(&rng) % n] ^= 1U << (xorshift32(&rng) % 8);
			if (mode == 2)
				fill_pattern((uint8_t *)in + 1, len, 4, xorshift32(&rng));
			memset(a, 0x55, cap + 1);
			memset(b, 0x55, cap + 1);
			int got = LZ4_decompress_safe(in + 1, a + 1, len, cap);
			int ref = decode(in + 1, b + 1, len, cap);

			/* Upstream v1.10.0 may return different negative error codes. */
			assert((got < 0) == (ref < 0));
			assert(got < 0 || (got == ref && got <= cap &&
					   !memcmp(a + 1, b + 1, got)));
			assert(LZ4_decompress_safe_partial(in + 1, a + 1, len, cap, cap) <= cap);
			free(b);
			free(a);
			free(in);
		}
	}
	dlclose(handle);
	puts("[PASS] lz4 bidirectional compatibility and 120000 differential cases");
}

static void test_zstd(void)
{
	const size_t lengths[] = { 0,	  1,	  4096,	  16384,
				   16385, 131072, 131073, 4194304 };
	size_t max_len = lengths[ARRAY_SIZE(lengths) - 1];
	size_t cap = ZSTD_compressBound(max_len);
	size_t cw = ZSTD_CCtxWorkspaceBound(ZSTD_getParams(1, 0, 0).cParams);
	size_t dw = ZSTD_DCtxWorkspaceBound();
	void *cmem = malloc(cw), *dmem = malloc(dw);
	uint8_t *src = malloc(max_len), *dst = malloc(cap),
		*out = malloc(max_len);
	ZSTD_CCtx *cctx;
	ZSTD_DCtx *dctx;

	assert(cmem && dmem && src && dst && out);
	cctx = ZSTD_initCCtx(cmem, cw);
	dctx = ZSTD_initDCtx(dmem, dw);
	assert(cctx && dctx);
	for (size_t i = 0; i < ARRAY_SIZE(lengths); i++) {
		size_t len = lengths[i];

		for (int kind = 0; kind < (len == 4096 ? 6 : 1); kind++) {
			fill_pattern(src, len, len == 4096 ? kind : 1, 42);
			for (int hint = 0; hint <= 1; hint++) {
				ZSTD_parameters params =
					ZSTD_getParams(1, hint ? len : 0, 0);
				size_t n;

				assert(ZSTD_CCtxWorkspaceBound(
					       params.cParams) <= cw);
				n = ZSTD_compressCCtx(cctx, dst, cap, src, len,
						      params);
				assert(!ZSTD_isError(n) && n > 0);
				assert(ZSTD_decompressDCtx(dctx, out, len, dst,
							   n) == len);
				assert(!memcmp(src, out, len));
				assert(ZSTD_isError(ZSTD_decompressDCtx(
					dctx, out, len, dst, n - 1)));
			}
		}
	}
	free(out);
	free(dst);
	free(src);
	free(dmem);
	free(cmem);
	puts("[PASS] zstd workspace reuse, size hints, round-trip and truncation");
}

int main(int argc, char **argv)
{
	test_lzo_family();
	test_lz4kd();
	test_lz4kd_offsets();
	test_lz4();
	test_lz4_sizes(LZ4_compress_default, LZ4_decompress_safe);
	if (argc == 2)
		test_lz4_reference(argv[1]);
	test_zstd();
	test_crypto_wrapper_contracts();
	return 0;
}
