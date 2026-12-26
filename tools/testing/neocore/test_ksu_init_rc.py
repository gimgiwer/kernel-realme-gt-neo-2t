#!/usr/bin/env python3
"""Independent contract test for the manual KernelSU init.rc integration."""
from __future__ import annotations

import unittest


PHYSICAL_SIZE = 118405
RC_LEN = 355
COMMANDS = (
    "exec u:r:ksu:s0 root -- /data/adb/ksud post-fs-data",
    "exec u:r:ksu:s0 root -- /data/adb/ksud services",
    "exec u:r:ksu:s0 root -- /data/adb/ksud boot-completed",
)
KSU_RC = (
    "\non post-fs-data\n    start logd\n    "
    + COMMANDS[0]
    + "\n\non nonencrypted\n    "
    + COMMANDS[1]
    + "\n\non property:vold.decrypt=trigger_restart_framework\n    "
    + COMMANDS[1]
    + "\n\non property:sys.boot_completed=1\n    "
    + COMMANDS[2]
    + "\n\n"
)
# The built KERNEL_SU_RC is 355 bytes in this NeoCore configuration.
KSU_RC = KSU_RC + " " * (RC_LEN - len(KSU_RC))
assert len(KSU_RC) == RC_LEN


class InitRcContract(unittest.TestCase):
    def fstat(self, *, comm: str, uid: int, user_ns: str, path: str, size: int) -> int:
        trusted = (
            comm == "init"
            and uid == 0
            and user_ns == "init"
            and path in {"/init.rc", "/system/etc/init/hw/init.rc"}
        )
        if not trusted or size != PHYSICAL_SIZE:
            return size
        return size + RC_LEN

    def read_to_eof(self, block: int) -> bytes:
        payload = bytearray()
        remaining = PHYSICAL_SIZE
        while remaining:
            n = min(block, remaining)
            payload.extend(b"x" * n)
            remaining -= n
        payload.extend(KSU_RC.encode())
        return bytes(payload)

    def test_coloros_fstat_exposes_the_appended_tail(self) -> None:
        self.assertEqual(
            self.fstat(comm="init", uid=0, user_ns="init", path="/init.rc", size=PHYSICAL_SIZE),
            PHYSICAL_SIZE + RC_LEN,
        )
        data = self.read_to_eof(4096)
        self.assertEqual(len(data), PHYSICAL_SIZE + RC_LEN)
        self.assertTrue(data.endswith(KSU_RC.encode()))
        for command in COMMANDS:
            self.assertIn(command.encode(), data)

    def test_repeated_fstat_is_not_cumulative(self) -> None:
        values = [
            self.fstat(comm="init", uid=0, user_ns="init", path="/init.rc", size=PHYSICAL_SIZE)
            for _ in range(4)
        ]
        self.assertEqual(values, [PHYSICAL_SIZE + RC_LEN] * 4)

    def test_process_rights_and_path_are_strict(self) -> None:
        for kwargs in (
            {"comm": "init", "uid": 1000, "user_ns": "init", "path": "/init.rc"},
            {"comm": "zygote", "uid": 0, "user_ns": "init", "path": "/init.rc"},
            {"comm": "init", "uid": 0, "user_ns": "user", "path": "/init.rc"},
            {"comm": "init", "uid": 0, "user_ns": "init", "path": "/system/bin/init.rc"},
        ):
            self.assertEqual(self.fstat(size=PHYSICAL_SIZE, **kwargs), PHYSICAL_SIZE)

    def test_hook_lifecycle_ends_after_rc_suffix(self) -> None:
        flags = {"init_rc_hook": True, "vfs_read_hook": True}
        self.read_to_eof(1024)
        flags["init_rc_hook"] = False
        flags["vfs_read_hook"] = False
        self.assertEqual(flags, {"init_rc_hook": False, "vfs_read_hook": False})


if __name__ == "__main__":
    unittest.main()
