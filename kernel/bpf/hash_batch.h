/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __BPF_HASH_BATCH_H
#define __BPF_HASH_BATCH_H

#include <linux/bpf.h>

/* Keep the 5.10 wire format local. Extending 4.19 union bpf_attr changes
 * module CRCs through the map_alloc callback in struct bpf_map_ops.
 */
enum {
	BPF_MAP_LOOKUP_BATCH = 24,
	BPF_MAP_LOOKUP_AND_DELETE_BATCH = 25,
};

struct bpf_hash_batch {
	__aligned_u64	in_batch;
	__aligned_u64	out_batch;
	__aligned_u64	keys;
	__aligned_u64	values;
	__u32		count;
	__u32		map_fd;
	__u64		elem_flags;
	__u64		flags;
};

int bpf_hash_map_lookup_batch(struct bpf_map *map,
			      const struct bpf_hash_batch *attr,
			      struct bpf_hash_batch __user *uattr,
			      bool do_delete);

#endif
