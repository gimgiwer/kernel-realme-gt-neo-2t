"""Generated fixtures only, with no firmware, host paths or device dependencies."""

import io
import json
import os
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from hashlib import sha256
from pathlib import Path
from struct import pack_into
from unittest.mock import patch

import board_gate as board


def fixture():
    b = bytearray(8192)
    b[:8] = b"ANDROID!"
    pack_into("<9I", b, 8, 1, 0x40080000, 1, 0x51100000, 0, 0, 0x47C80000, 2048, 2)
    pack_into("<IQIIQ", b, 1632, 0, 0, 1660, 158, 0x47C80000)
    pack_into(">8I", b, 6144, 0xD7B7AB1E, 158, 32, 32, 1, 32, 2048, 0)
    pack_into(">8I", b, 6176, 94, 64, 0, 0, 0, 0, 0, 0)
    pack_into(">10I", b, 6208, 0xD00DFEED, 94, 56, 88, 40, 17, 16, 0, 6, 32)
    pack_into(">8I", b, 6264, 1, 0, 3, 4, 0, 42, 2, 9)
    b[6296:6302] = b"value\0"
    return b


class Checks(unittest.TestCase):
    def setUp(self):
        self.b = fixture()
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.ref = self.root / "private-ref"
        self.img = self.root / "private-candidate"
        self.ref.write_bytes(self.b)
        self.img.write_bytes(self.b)
        self.args = [
            "--baseline",
            str(self.ref),
            "--baseline-sha256",
            sha256(self.b).hexdigest(),
            str(self.img),
        ]
        profile = patch.object(board, "BOOT_BYTES", len(self.b))
        profile.start()
        self.addCleanup(profile.stop)

    def invoke(self, code, args=None):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            status = board.main(self.args if args is None else args)
        self.assertEqual(err.getvalue(), "")
        self.assertNotIn("private-", out.getvalue())
        self.assertNotIn(str(self.root), out.getvalue())
        report = json.loads(out.getvalue())
        self.assertEqual(status, code)
        self.assertEqual(report["board_subset"], ("MATCH", "MISMATCH", "INVALID")[code])
        return report

    def test_scoped_match(self):
        self.b[2048] ^= 1  # kernel differs
        self.img.write_bytes(self.b)
        report = self.invoke(0)
        self.assertNotEqual(report["boot_sha256"], report["baseline_sha256"])
        self.assertEqual(report["differences"], [])
        self.assertEqual(report["avb"], "NOT_TESTED")
        self.assertEqual(report["runtime"], "NOT_TESTED")

    def test_differences(self):
        for offsets, names in [
            ([6287], ["dt_table_sha256"]),
            ([4096], ["packed_ramdisk_sha256"]),
            ([6287, 4096], ["dt_table_sha256", "packed_ramdisk_sha256"]),
        ]:
            with self.subTest(offsets=offsets):
                b = self.b.copy()
                for offset in offsets:
                    b[offset] ^= 1
                self.img.write_bytes(b)
                self.assertEqual(self.invoke(1)["differences"], names)

    def test_bad_geometry(self):
        for offset in (
            0,
            8,
            12,
            16,
            20,
            24,
            28,
            32,
            36,
            40,
            1632,
            1636,
            1644,
            1648,
            1652,
            *range(6144, 6208, 4),
            6208,
            6212,
            6216,
            6220,
            6224,
            6228,
            6232,
            6240,
            6244,
            6248,
            6264,
            6288,
            6292,
            6301,
        ):
            with self.subTest(offset=offset):
                b = self.b.copy()
                b[offset] ^= 1
                self.img.write_bytes(b)
                self.assertEqual(self.invoke(2)["source"], "candidate")

    def test_large_sizes(self):
        for offset in (8, 16, 1648):
            pack_into("<I", self.b, offset, 2**32 - 1)
            self.img.write_bytes(self.b)
            self.assertEqual(self.invoke(2)["reason"], "dt_bounds")
            self.b = fixture()

    def test_bad_reference(self):
        self.args[3] = "0" * 64
        self.assertEqual(self.invoke(2)["reason"], "digest_mismatch")
        self.ref.write_bytes(b"")
        self.assertEqual(self.invoke(2)["source"], "baseline")

    def test_bad_arguments(self):
        for args in (
            [],
            self.args[:-1],
            self.args + ["private-extra"],
            self.args + ["--help"],
            self.args + self.args[:2],
            self.args + self.args[2:4],
            self.args[:3] + ["x" * 64, str(self.img)],
        ):
            self.assertEqual(self.invoke(2, args)["source"], "arguments")

    def test_bad_input(self):
        for value in (self.b[:-1], self.b + b"\x00"):
            self.img.write_bytes(value)
            self.assertEqual(self.invoke(2)["reason"], "input_profile")
        self.img.unlink()
        self.assertEqual(self.invoke(2)["reason"], "unreadable")
        self.assertEqual(
            self.invoke(2, self.args[:-1] + [str(self.root)])["reason"], "input_profile"
        )

    def test_same_file(self):
        self.assertEqual(
            self.invoke(2, self.args[:-1] + [str(self.ref)])["reason"], "same_file"
        )

    @unittest.skipUnless(os.name == "posix", "POSIX file kinds")
    def test_non_regular_files(self):
        self.img.unlink()
        self.img.symlink_to(self.ref)
        self.assertEqual(self.invoke(2)["reason"], "input_profile")
        self.img.unlink()
        os.mkfifo(self.img)
        self.assertEqual(self.invoke(2)["reason"], "input_profile")


if __name__ == "__main__":
    unittest.main()
