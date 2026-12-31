// SPDX-License-Identifier: BSD-2-Clause
/*
 * LZ4 - Fast LZ compression algorithm (upstream v1.10.0 kernel wrapper)
 * Copyright (C) 2011 - 2024, Yann Collet.
 * Copyright (C) 2026 gimgiwer (Linux 4.19 wrapper)
 */

#define LZ4V110_SYM(name) lz4v110_comp_##name
#include "lz4_v110_kbuild.h"

int LZ4_compress_fast(const char *source, char *dest, int inputSize,
		      int maxOutputSize, int acceleration, void *wrkmem)
{
	BUILD_BUG_ON(sizeof(lz4v110_stream_t) > LZ4_MEM_COMPRESS);
	BUILD_BUG_ON(__alignof__(lz4v110_stream_t) >
		     __alignof__(unsigned long long));

	if (unlikely(!wrkmem || !IS_ALIGNED((unsigned long)wrkmem,
					    __alignof__(lz4v110_stream_t))))
		return 0;

	return lz4v110_compress_fast_extState(wrkmem, source, dest,
					      inputSize, maxOutputSize,
					      acceleration);
}
EXPORT_SYMBOL(LZ4_compress_fast);

int LZ4_compress_default(const char *source, char *dest, int inputSize,
			 int maxOutputSize, void *wrkmem)
{
	return LZ4_compress_fast(source, dest, inputSize, maxOutputSize,
				 1, wrkmem);
}
EXPORT_SYMBOL(LZ4_compress_default);

int LZ4_compress_destSize(const char *source, char *dest, int *sourceSizePtr,
			  int targetDstSize, void *wrkmem)
{
	if (unlikely(!wrkmem || !IS_ALIGNED((unsigned long)wrkmem,
					    __alignof__(lz4v110_stream_t))))
		return 0;

	return lz4v110_comp_compress_destSize_extState(wrkmem, source, dest,
						       sourceSizePtr,
						       targetDstSize, 1);
}
EXPORT_SYMBOL(LZ4_compress_destSize);

int LZ4_loadDict(LZ4_stream_t *streamPtr, const char *dictionary, int dictSize)
{
	return lz4v110_loadDict((lz4v110_stream_t *)streamPtr, dictionary,
				dictSize);
}
EXPORT_SYMBOL(LZ4_loadDict);

int LZ4_saveDict(LZ4_stream_t *streamPtr, char *safeBuffer, int dictSize)
{
	return lz4v110_saveDict((lz4v110_stream_t *)streamPtr, safeBuffer,
				dictSize);
}
EXPORT_SYMBOL(LZ4_saveDict);

int LZ4_compress_fast_continue(LZ4_stream_t *streamPtr, const char *src,
			       char *dst, int srcSize, int maxOutputSize,
			       int acceleration)
{
	return lz4v110_compress_fast_continue((lz4v110_stream_t *)streamPtr,
					      src, dst, srcSize, maxOutputSize,
					      acceleration);
}
EXPORT_SYMBOL(LZ4_compress_fast_continue);

MODULE_LICENSE("Dual BSD/GPL");
MODULE_DESCRIPTION("LZ4 algorithm (upstream v1.10.0)");
