#pragma once
#include <linux/types.h>

#define get_unaligned(ptr)                                                     \
	({                                                                     \
		const struct {                                                 \
			__typeof__(*(ptr)) __v;                                \
		} __attribute__((packed)) *_p = (const void *)(ptr);           \
		_p->__v;                                                       \
	})

#define put_unaligned(val, ptr)                                                \
	do {                                                                   \
		struct {                                                       \
			__typeof__(*(ptr)) __v;                                \
		} __attribute__((packed)) *_p = (void *)(ptr);                 \
		_p->__v = (val);                                               \
	} while (0)

#define get_unaligned_le16(p) get_unaligned((const u16 *)(p))
#define get_unaligned_le32(p) get_unaligned((const u32 *)(p))
#define get_unaligned_le64(p) get_unaligned((const u64 *)(p))
static inline void put_unaligned_le16(u16 v, void *p)
{
	put_unaligned(v, (u16 *)p);
}
#define put_unaligned_le32(v, p) put_unaligned(v, (u32 *)(p))
#define put_unaligned_le64(v, p) put_unaligned(v, (u64 *)(p))
#define get_unaligned_be32(p) __builtin_bswap32(get_unaligned_le32(p))
#define get_unaligned_be64(p) __builtin_bswap64(get_unaligned_le64(p))
#define put_unaligned_be32(v, p) put_unaligned_le32(__builtin_bswap32(v), p)
#define put_unaligned_be64(v, p) put_unaligned_le64(__builtin_bswap64(v), p)
