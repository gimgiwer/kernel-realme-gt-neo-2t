/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Copyright (C) 2026 gimgiwer
 *
 * Kernel freestanding integration shim for vendored upstream LZ4 v1.10.0.
 * Renames symbols that collide with <linux/lz4.h> and keeps all internal
 * upstream definitions TU-local so lib/lz4/lz4_compress.o and
 * lib/lz4/lz4_decompress.o can build independently with zero duplicate symbols.
 */
#ifndef _LIB_LZ4_V110_KBUILD_H
#define _LIB_LZ4_V110_KBUILD_H

#include <linux/types.h>
#include <linux/string.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/compiler.h>
#include <linux/bug.h>

/* Freestanding, zero-heap, portable unaligned memcpy (optimal AArch64 ldr/str). */
#define LZ4_FREESTANDING 1
#define LZ4_FAST_DEC_LOOP 1
#define LZ4_FORCE_MEMORY_ACCESS 0
#define LZ4_HEAPMODE 0
#define LZ4_DISABLE_DEPRECATE_WARNINGS 1
#define LZ4_STATIC_LINKING_ONLY 1
#define LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION 1
#define LZ4_PUBLISH_STATIC_FUNCTIONS 1
#define LZ4_DEBUG 0
#define LZ4_DISTANCE_MAX 65535

#define LZ4_memcpy(d, s, n)	memcpy((d), (s), (n))
#define LZ4_memset(d, v, n)	memset((d), (v), (n))
#define LZ4_memmove(d, s, n)	memmove((d), (s), (n))
#define assert(x)		((void)0)

/* Kernel builds with -std=gnu89, so upstream LZ4_FORCE_INLINE loses always_inline. */
#define LZ4_FORCE_INLINE	static inline __attribute__((always_inline))
#define LZ4LIB_VISIBILITY	static

/* Avoid colliding with <linux/lz4.h> types and kernel-signature exports. */
#define LZ4_stream_u			lz4v110_stream_u
#define LZ4_stream_t			lz4v110_stream_t
#define LZ4_stream_t_internal		lz4v110_stream_t_internal
#define LZ4_streamDecode_u		lz4v110_streamDecode_u
#define LZ4_streamDecode_t		lz4v110_streamDecode_t
#define LZ4_streamDecode_t_internal	lz4v110_streamDecode_t_internal

#define LZ4_compressBound		lz4v110_compressBound
#define LZ4_compress_default		lz4v110_compress_default
#define LZ4_compress_fast		lz4v110_compress_fast
#define LZ4_compress_destSize		lz4v110_compress_destSize
#define LZ4_compress_fast_extState	lz4v110_compress_fast_extState
#define LZ4_compress_destSize_extState	LZ4V110_SYM(compress_destSize_extState)
#define LZ4_compress_fast_continue	lz4v110_compress_fast_continue
#define LZ4_resetStream			lz4v110_resetStream
#define LZ4_loadDict			lz4v110_loadDict
#define LZ4_saveDict			lz4v110_saveDict

#define LZ4_decompress_safe			lz4v110_decompress_safe
#define LZ4_decompress_safe_partial		lz4v110_decompress_safe_partial
#define LZ4_decompress_fast			lz4v110_decompress_fast
#define LZ4_setStreamDecode			lz4v110_setStreamDecode
#define LZ4_decompress_safe_continue		lz4v110_decompress_safe_continue
#define LZ4_decompress_fast_continue		lz4v110_decompress_fast_continue
#define LZ4_decompress_safe_usingDict		lz4v110_decompress_safe_usingDict
#define LZ4_decompress_fast_usingDict		lz4v110_decompress_fast_usingDict

/* Rename non-static internal helpers to avoid duplicate symbols across TUs. */
#define LZ4_wildCopy8				LZ4V110_SYM(wildCopy8)
#define LZ4_compress_fast_extState_fastReset	LZ4V110_SYM(compress_fast_extState_fastReset)
#define LZ4_loadDict_internal			LZ4V110_SYM(loadDict_internal)
#define LZ4_compress_forceExtDict		LZ4V110_SYM(compress_forceExtDict)
#define LZ4_decompress_safe_withPrefix64k	LZ4V110_SYM(decompress_safe_withPrefix64k)
#define LZ4_decompress_fast_withPrefix64k	LZ4V110_SYM(decompress_fast_withPrefix64k)
#define LZ4_decompress_safe_forceExtDict	LZ4V110_SYM(decompress_safe_forceExtDict)
#define LZ4_decompress_safe_partial_forceExtDict LZ4V110_SYM(decompress_safe_partial_forceExtDict)
#define LZ4_decompress_safe_doubleDict		LZ4V110_SYM(decompress_safe_doubleDict)
#define LZ4_decompress_safe_partial_usingDict	LZ4V110_SYM(decompress_safe_partial_usingDict)

/* Guard against arch/arm64/include/asm/current.h macro collision. */
#pragma push_macro("current")
#undef current
#include "lz4_v110.c"
#pragma pop_macro("current")

#undef LZ4_stream_u
#undef LZ4_stream_t
#undef LZ4_stream_t_internal
#undef LZ4_streamDecode_u
#undef LZ4_streamDecode_t
#undef LZ4_streamDecode_t_internal
#undef LZ4_MEMORY_USAGE
#undef LZ4_COMPRESSBOUND
#undef LZ4_compressBound
#undef LZ4_compress_default
#undef LZ4_compress_fast
#undef LZ4_compress_destSize
#undef LZ4_compress_fast_extState
#undef LZ4_compress_destSize_extState
#undef LZ4_compress_fast_continue
#undef LZ4_resetStream
#undef LZ4_loadDict
#undef LZ4_saveDict
#undef LZ4_decompress_safe
#undef LZ4_decompress_safe_partial
#undef LZ4_decompress_fast
#undef LZ4_setStreamDecode
#undef LZ4_decompress_safe_continue
#undef LZ4_decompress_fast_continue
#undef LZ4_decompress_safe_usingDict
#undef LZ4_decompress_fast_usingDict
#undef LZ4_wildCopy8
#undef LZ4_compress_fast_extState_fastReset
#undef LZ4_loadDict_internal
#undef LZ4_compress_forceExtDict
#undef LZ4_decompress_safe_withPrefix64k
#undef LZ4_decompress_fast_withPrefix64k
#undef LZ4_decompress_safe_forceExtDict
#undef LZ4_decompress_safe_partial_forceExtDict
#undef LZ4_decompress_safe_doubleDict
#undef LZ4_decompress_safe_partial_usingDict
#undef LZ4_FREESTANDING
#undef LZ4_FAST_DEC_LOOP
#undef LZ4_FORCE_MEMORY_ACCESS
#undef LZ4_HEAPMODE
#undef LZ4_DISABLE_DEPRECATE_WARNINGS
#undef LZ4_STATIC_LINKING_ONLY
#undef LZ4_STATIC_LINKING_ONLY_DISABLE_MEMORY_ALLOCATION
#undef LZ4_PUBLISH_STATIC_FUNCTIONS
#undef LZ4_DEBUG
#undef LZ4_DISTANCE_MAX
#undef LZ4_memcpy
#undef LZ4_memset
#undef LZ4_memmove
#undef LZ4_FORCE_INLINE
#undef LZ4LIB_VISIBILITY
#undef LZ4V110_SYM
#undef assert

#include <linux/lz4.h>

#endif /* _LIB_LZ4_V110_KBUILD_H */
