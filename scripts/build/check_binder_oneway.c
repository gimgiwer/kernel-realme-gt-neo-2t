// SPDX-License-Identifier: GPL-2.0
/* Exercise one private binderfs instance in a disposable guest. */
#include <errno.h>
#include <fcntl.h>
#include <linux/android/binder.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define COUNT 14
#define PAYLOAD 8192
#define WINDOW (256 * 1024)

static void check(int ok, const char *what)
{
	if (!ok) {
		fprintf(stderr, "binder test failed: %s (errno %d)\n", what, errno);
		exit(1);
	}
}

static void check_feature_marker(void)
{
	char marker[3] = { 0 };
	int fd = open("/mnt/features/oneway_spam_detection", O_RDONLY | O_CLOEXEC);

	check(fd >= 0, "feature marker");
	check(read(fd, marker, sizeof(marker)) == 2 &&
	      marker[0] == '1' && marker[1] == '\n', "feature marker value");
	close(fd);
}

static int connect_binder(void)
{
	int fd = open("/mnt/binder", O_RDWR | O_CLOEXEC);

	check(fd >= 0, "open");
	check(mmap(NULL, WINDOW, PROT_READ, MAP_PRIVATE, fd, 0) != MAP_FAILED,
	      "mmap");
	return fd;
}

static size_t exchange(int fd, void *tx, size_t size, void *rx, size_t len)
{
	struct binder_write_read request = {
		.write_size = size,
		.write_buffer = (uintptr_t)tx,
		.read_size = len,
		.read_buffer = (uintptr_t)rx,
	};

	check(ioctl(fd, BINDER_WRITE_READ, &request) == 0, "BINDER_WRITE_READ");
	check(request.write_consumed == size, "short binder write");
	return request.read_consumed;
}

static void drain(int fd)
{
	unsigned int i;

	for (i = 0; i < COUNT; i++) {
		struct {
			uint32_t prefix;
			uint32_t cmd;
			struct binder_transaction_data tr;
			binder_uintptr_t secctx;
		} rx;
		struct {
			uint32_t cmd;
			binder_uintptr_t buffer;
		} __attribute__((packed)) release = { .cmd = BC_FREE_BUFFER };

		check(exchange(fd, NULL, 0, &rx, sizeof(rx)) == sizeof(rx) - sizeof(rx.secctx),
		      "transaction size");
		check(rx.cmd == BR_TRANSACTION && rx.tr.code == i &&
		      rx.tr.data_size == PAYLOAD && (rx.tr.flags & TF_ONE_WAY),
		      "unexpected transaction");
		release.buffer = rx.tr.data.ptr.buffer;
		exchange(fd, &release, sizeof(release), NULL, 0);
	}
}

static void burst(int fd, unsigned int warnings)
{
	static unsigned char payload[PAYLOAD];
	struct {
		uint32_t cmd;
		struct binder_transaction_data tr;
	} __attribute__((packed)) tx = {
		.cmd = BC_TRANSACTION,
		.tr.flags = TF_ONE_WAY,
		.tr.data_size = sizeof(payload),
		.tr.data.ptr.buffer = (uintptr_t)payload,
	};
	unsigned int i;
	uint32_t response[32];

	/* Only the last two requests cross 80% of the 128 KiB async quota. */
	for (i = 0; i < COUNT; i++) {
		uint32_t expected = BR_TRANSACTION_COMPLETE;

		tx.tr.code = i;
		if (warnings && i == COUNT - 2)
			expected = BR_ONEWAY_SPAM_SUSPECT;
		check(exchange(fd, &tx, sizeof(tx), response, sizeof(response)) ==
		      2 * sizeof(*response), "completion size");
		if (response[0] != BR_NOOP || response[1] != expected) {
			fprintf(stderr, "request %u: %#x %#x, expected %#x\n",
				i, response[0], response[1], expected);
			exit(1);
		}
	}
}

static void sender(int sock)
{
	uint32_t enable[] = { 0, 1, 1, 0 };
	int fd = connect_binder();
	unsigned int i;
	char token;

	for (i = 0; i < sizeof(enable) / sizeof(*enable); i++) {
		if (i)
			check(ioctl(fd, BINDER_ENABLE_ONEWAY_SPAM_DETECTION,
				    &enable[i]) == 0, "enable ioctl");
		burst(fd, enable[i]);
		check(write(sock, "d", 1) == 1, "request drain");
		check(read(sock, &token, 1) == 1 && token == 'a', "drain ack");
		printf("binder: round=%u notices=%u delivered=%u\n", i, enable[i], COUNT);
	}
	check(ioctl(fd, BINDER_ENABLE_ONEWAY_SPAM_DETECTION, NULL) == -1 &&
	      errno == EFAULT, "bad user pointer");
}

int main(void)
{
	uint32_t enter = BC_ENTER_LOOPER;
	int sockets[2], fd, status;
	unsigned int i;
	pid_t child;
	char token;

	setvbuf(stdout, NULL, _IONBF, 0);
	check(mount("binder", "/mnt", "binder", 0, NULL) == 0, "binderfs");
	check_feature_marker();
	check(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0, "socketpair");
	child = fork();
	check(child >= 0, "fork");
	if (!child) {
		close(sockets[0]);
		check(read(sockets[1], &token, 1) == 1 && token == 's', "start");
		sender(sockets[1]);
		exit(0);
	}
	close(sockets[1]);
	fd = connect_binder();
	check(ioctl(fd, BINDER_SET_CONTEXT_MGR, 0) == 0, "set context manager");
	exchange(fd, &enter, sizeof(enter), NULL, 0);
	check(write(sockets[0], "s", 1) == 1, "start sender");
	for (i = 0; i < 4; i++) {
		check(read(sockets[0], &token, 1) == 1 && token == 'd', "drain");
		drain(fd);
		check(write(sockets[0], "a", 1) == 1, "drained");
	}
	check(waitpid(child, &status, 0) == child && WIFEXITED(status) &&
	      WEXITSTATUS(status) == 0, "sender");
	puts("binder: PASS");
	return 0;
}
