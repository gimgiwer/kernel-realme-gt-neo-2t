// SPDX-License-Identifier: GPL-2.0
/* Diskless guest init. Never bind a controller or touch a host USB device. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <unistd.h>

#define GADGET "/mnt/usb_gadget/"
#define ANDROID "/sys/class/android_usb/android"

static void check(int ok, const char *what)
{
	if (!ok) {
		perror(what);
		reboot(RB_POWER_OFF);
		_exit(1);
	}
}

int main(void)
{
	if (getpid() != 1)
		return 2;
	setvbuf(stdout, NULL, _IONBF, 0);
	check(!mount("sysfs", "/sys", "sysfs", 0, NULL), "sysfs");
	check(!mount("configfs", "/mnt", "configfs", 0, NULL), "configfs");

	for (int round = 0; round < 8; ++round) {
		check(!mkdir(GADGET "first", 0755), "first");
		check(!mkdir(GADGET "second", 0755), "second");
		check(!access(ANDROID "0/state", R_OK), "android0");
		check(!access(ANDROID "1/state", R_OK), "android1");
		check(mkdir(GADGET "second/functions/midi.test", 0755) < 0 &&
			      errno == EBUSY,
		      "ambiguous parent");
		check(!rmdir(GADGET "first"), "remove first");
		check(access(ANDROID "0", F_OK) < 0 && errno == ENOENT,
		      "stale android0");
		check(!access(ANDROID "1/state", R_OK), "sibling lost");
		check(!mkdir(GADGET "reuse", 0755), "reuse");
		check(!access(ANDROID "0/state", R_OK), "id reuse");
		check(!rmdir(GADGET "second"), "remove second");
		check(!rmdir(GADGET "reuse"), "remove reuse");
		check(access(ANDROID "1", F_OK) < 0 && errno == ENOENT,
		      "stale android1");
	}
	puts("USB: 8 gadget lifetime rounds PASS");
	reboot(RB_POWER_OFF);
	return 1;
}
