# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the same CLI on synthetic, private-looking device output."""

import io
import json
import subprocess
import tempfile
import unittest
import zipfile
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

from diagnostics import collect


class DiagnosticsTest(unittest.TestCase):
    def test_private_data_stays_out_of_archive(self):
        secret = "GuestDevice 12:34:56:78:9A:BC guest@example.com"
        bluetooth = f"""
  mIsPlaying: true
  mCodecConfig: {{codecName:LHDC,mSampleRate:0x2(48000),mBitsPerSample:0x2(24),{secret}}}
  mCodecsSelectableCapabilities:
    {{codecName:LHDC,peer:{secret}}}
    {{codecName:AAC,peer:{secret}}}
  Current Codec: LHDC V3
  Requested codec: {secret}
"""

        def fake(*args):
            if args == ("get-state",):
                return "device"
            if "bluetooth_manager" in args:
                return bluetooth
            if "logcat" in args:
                return f"lhdcblacklist=1 {secret}\nGetNextSourceDataPacket: codec: AAC"
            if "uname" in args:
                return f"4.19.191-{secret}"
            if "/proc/uptime" in args:
                return "432.55 555.33"
            if "/proc/meminfo" in args:
                return "MemAvailable:  8123 kB"
            if "/proc/modules" in args:
                raise subprocess.TimeoutExpired("adb", 15)
            return secret

        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "report.zip"
            with (
                patch.object(collect, "adb", side_effect=fake),
                patch("sys.argv", ["collect.py", "--output", str(dest)]),
                redirect_stdout(io.StringIO()),
                redirect_stderr(io.StringIO()),
            ):
                self.assertEqual(collect.main(), 0)
                self.assertEqual(collect.main(), 1)
            with zipfile.ZipFile(dest) as archive:
                self.assertEqual(archive.namelist(), ["report.json"])
                text = archive.read("report.json").decode()
            for value in secret.split():
                self.assertNotIn(value, text)
            data = json.loads(text)
            self.assertEqual(data["kernel_base"], "4.19.191")
            self.assertEqual(data["uptime_seconds"], 432)
            self.assertEqual(data["memory_kib"]["MemAvailable"], 8123)
            self.assertEqual(data["bluetooth"]["selectable"], ["LHDC", "AAC"])
            self.assertEqual(data["bluetooth"]["mSampleRate"], "48000")
            self.assertEqual(data["bluetooth"]["Current Codec"], "LHDC V3")
            self.assertEqual(data["recent_matches"]["lhdc_blocked_flag"], 1)
            self.assertEqual(data["recent_matches"]["aac_packets"], 1)
            self.assertEqual(data["unavailable"], ["modules"])

    def test_no_authorized_device(self):
        with (
            patch.object(
                collect, "adb", side_effect=subprocess.CalledProcessError(1, "adb")
            ),
            patch("sys.argv", ["collect.py"]),
            patch.object(zipfile, "ZipFile") as archive,
            redirect_stderr(io.StringIO()),
        ):
            self.assertEqual(collect.main(), 1)
            archive.assert_not_called()

    def test_idle_or_disconnected(self):
        self.assertEqual(collect.bluetooth("no devices"), {})
        self.assertEqual(collect.bluetooth("mIsPlaying: false"), {"mIsPlaying": False})
