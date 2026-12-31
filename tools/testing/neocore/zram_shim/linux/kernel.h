#pragma once
#include <endian.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#ifndef __always_inline
#define __always_inline inline __attribute__((always_inline))
#endif
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define min(x, y) ((x) < (y) ? (x) : (y))
#define max(x, y) ((x) > (y) ? (x) : (y))
#define BUILD_BUG_ON(x) _Static_assert(!(x), #x)
#define BITS_PER_LONG (__SIZEOF_LONG__ * 8)
#define __ffs(x) __builtin_ctzl(x)
#define __fls(x) (BITS_PER_LONG - 1 - __builtin_clzl(x))

#define noinline __attribute__((noinline))
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define ALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))
#define IS_ALIGNED(x, a) (((x) & ((__typeof__(x))(a) - 1)) == 0)
#define PTR_ALIGN(p, a) ((__typeof__(p))ALIGN((uintptr_t)(p), (a)))
