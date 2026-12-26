// SPDX-License-Identifier: GPL-2.0
/* Run in the test guest with permission to create BTF objects. */
#define _GNU_SOURCE

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "../../include/uapi/linux/bpf.h"
#include "../../include/uapi/linux/btf.h"

struct func_btf {
	struct btf_header hdr;
	struct btf_type proto;
	struct btf_type func;
	char names[4];
};

static int check_func(__u32 flags, __u32 type, int expected)
{
	const struct func_btf blob = {
		.hdr = {
			.magic = BTF_MAGIC,
			.version = BTF_VERSION,
			.hdr_len = sizeof(struct btf_header),
			.type_len = 2 * sizeof(struct btf_type),
			.str_off = 2 * sizeof(struct btf_type),
			.str_len = sizeof(blob.names),
		},
		.proto = { .info = BTF_KIND_FUNC_PROTO << 24 },
		.func = {
			.name_off = 1,
			.info = (BTF_KIND_FUNC << 24) | flags,
			.type = type,
		},
		.names = "\0fn",
	};
	struct func_btf copy = {};
	struct bpf_btf_info info = {
		.btf = (uintptr_t)&copy,
		.btf_size = sizeof(copy),
	};
	union bpf_attr load = {
		.btf = (uintptr_t)&blob,
		.btf_size = sizeof(blob),
	};
	union bpf_attr query = {};
	int fd, err;

	fd = syscall(SYS_bpf, BPF_BTF_LOAD, &load, sizeof(load));
	err = fd < 0 ? errno : 0;
	if (fd >= 0) {
		query.info.bpf_fd = fd;
		query.info.info_len = sizeof(info);
		query.info.info = (uintptr_t)&info;
		if (syscall(SYS_bpf, BPF_OBJ_GET_INFO_BY_FD, &query,
			    sizeof(query)) ||
		    info.btf_size != sizeof(blob) ||
		    memcmp(&copy, &blob, sizeof(blob))) {
			fprintf(stderr, "BTF readback failed for flags %#x\n",
				flags);
			close(fd);
			return 1;
		}
		close(fd);
	}
	if (err != expected) {
		fprintf(stderr,
			"FUNC flags %#x type %u returned %d, expected %d\n",
			flags, type, err, expected);
		return 1;
	}
	return 0;
}

int main(void)
{
	int failures = 0;

	/* Check the wire values even if a userspace header changes. */
	failures += check_func(0, 1, 0);
	failures += check_func(1, 1, 0);
	failures += check_func(2, 1, EINVAL);
	failures += check_func(BTF_MAX_VLEN, 1, EINVAL);
	failures += check_func((1U << 31) | 1, 1, EINVAL);
	failures += check_func(1, 2, EINVAL);
	if (failures)
		return 1;
	puts("BTF function linkage OK");
	return 0;
}
