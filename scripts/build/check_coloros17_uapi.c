// SPDX-License-Identifier: GPL-2.0
/* Compile against the backport, not the build host's BPF enum. */
#include <stddef.h>
#include "../../include/uapi/linux/bpf.h"

_Static_assert(BPF_MAP_TYPE_REUSEPORT_SOCKARRAY == 20, "reuseport map ABI");
_Static_assert(BPF_MAP_TYPE_PERCPU_CGROUP_STORAGE == 21, "cgroup storage ABI");
_Static_assert(BPF_MAP_TYPE_SK_STORAGE == 24, "socket storage ABI");
_Static_assert(BPF_MAP_TYPE_DEVMAP_HASH == 25, "device hash ABI");
_Static_assert(BPF_MAP_TYPE_RINGBUF == 27, "ring buffer ABI");
_Static_assert(BPF_FUNC_sk_storage_get == 107, "socket storage get ABI");
_Static_assert(BPF_FUNC_sk_storage_delete == 108, "socket storage delete ABI");
_Static_assert(BPF_FUNC_get_netns_cookie == 122,
	       "network namespace cookie ABI");

_Static_assert(offsetof(struct __sk_buff, sk_legacy) == 160, "legacy socket");
_Static_assert(offsetof(struct __sk_buff, gso_segs) == 164, "GSO count");
_Static_assert(offsetof(struct __sk_buff, sk) == 168, "socket offset");
_Static_assert(offsetof(struct __sk_buff, gso_size) == 176, "GSO size");
