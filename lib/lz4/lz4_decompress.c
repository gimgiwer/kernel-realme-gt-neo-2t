// SPDX-License-Identifier: BSD-2-Clause
/*
 * LZ4 - Fast LZ decompression algorithm (upstream v1.10.0 kernel wrapper)
 * Copyright (C) 2011 - 2024, Yann Collet.
 * Copyright (C) 2026 gimgiwer (Linux 4.19 wrapper)
 */

#define LZ4V110_SYM(name) lz4v110_dec_##name
#include "lz4_v110_kbuild.h"

int LZ4_decompress_safe(const char *source, char *dest,
			int compressedSize, int maxDecompressedSize)
{
	return lz4v110_decompress_safe(source, dest, compressedSize,
				       maxDecompressedSize);
}
#ifndef STATIC
EXPORT_SYMBOL(LZ4_decompress_safe);
#endif

int LZ4_decompress_safe_partial(const char *source, char *dest,
				int compressedSize, int targetOutputSize,
				int maxDecompressedSize)
{
	return lz4v110_decompress_safe_partial(source, dest, compressedSize,
					       targetOutputSize,
					       maxDecompressedSize);
}
#ifndef STATIC
EXPORT_SYMBOL(LZ4_decompress_safe_partial);
#endif

int LZ4_decompress_fast(const char *source, char *dest, int originalSize)
{
	return lz4v110_decompress_fast(source, dest, originalSize);
}
#ifndef STATIC
EXPORT_SYMBOL(LZ4_decompress_fast);
#endif

int LZ4_setStreamDecode(LZ4_streamDecode_t *LZ4_streamDecode,
			const char *dictionary, int dictSize)
{
	BUILD_BUG_ON(sizeof(lz4v110_streamDecode_t) > LZ4_STREAMDECODESIZE);
	BUILD_BUG_ON(__alignof__(lz4v110_streamDecode_t) >
		     __alignof__(unsigned long long));

	return lz4v110_setStreamDecode(
		(lz4v110_streamDecode_t *)LZ4_streamDecode, dictionary,
		dictSize);
}
#ifndef STATIC
EXPORT_SYMBOL(LZ4_setStreamDecode);
#endif

int LZ4_decompress_safe_continue(LZ4_streamDecode_t *LZ4_streamDecode,
				 const char *source, char *dest,
				 int compressedSize, int maxOutputSize)
{
	return lz4v110_decompress_safe_continue(
		(lz4v110_streamDecode_t *)LZ4_streamDecode, source, dest,
		compressedSize, maxOutputSize);
}
#ifndef STATIC
EXPORT_SYMBOL(LZ4_decompress_safe_continue);
#endif

int LZ4_decompress_fast_continue(LZ4_streamDecode_t *LZ4_streamDecode,
				 const char *source, char *dest,
				 int originalSize)
{
	return lz4v110_decompress_fast_continue(
		(lz4v110_streamDecode_t *)LZ4_streamDecode, source, dest,
		originalSize);
}
#ifndef STATIC
EXPORT_SYMBOL(LZ4_decompress_fast_continue);
#endif

int LZ4_decompress_safe_usingDict(const char *source, char *dest,
				  int compressedSize, int maxOutputSize,
				  const char *dictStart, int dictSize)
{
	return lz4v110_decompress_safe_usingDict(source, dest, compressedSize,
						 maxOutputSize, dictStart,
						 dictSize);
}
#ifndef STATIC
EXPORT_SYMBOL(LZ4_decompress_safe_usingDict);
#endif

int LZ4_decompress_fast_usingDict(const char *source, char *dest,
				  int originalSize, const char *dictStart,
				  int dictSize)
{
	return lz4v110_decompress_fast_usingDict(source, dest, originalSize,
						 dictStart, dictSize);
}
#ifndef STATIC
EXPORT_SYMBOL(LZ4_decompress_fast_usingDict);

MODULE_LICENSE("Dual BSD/GPL");
MODULE_DESCRIPTION("LZ4 decompressor (upstream v1.10.0, fast decode loop)");
#endif
