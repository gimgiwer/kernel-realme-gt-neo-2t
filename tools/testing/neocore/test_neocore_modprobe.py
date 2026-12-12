# SPDX-License-Identifier: GPL-2.0
"""Run the companion wrapper against a fake release tree and recording loaders."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

WRAPPER = (
    Path(__file__).resolve().parents[3] / "userspace/module/system/bin/neocore-modprobe"
)
BASE = "./module files"
RELEASE = "4.19.191+"
ARGS = ("-v", "example", "opt=two words", "*", "")
BACKEND = r"""#!/bin/sh
printf '%s\0' "${0##*/}" "$@" >> calls
if [ "$1" = --help ]; then
    echo "$FLAVOR"
    exit 0
fi
exit 17
"""


class Modprobe(unittest.TestCase):
    def setUp(self) -> None:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.tree = self.root / BASE / "lib/modules"
        self.tree.mkdir(parents=True)
        self.calls = self.root / "calls"
        self.calls.touch()
        self.backend = self.root / "system-probe"
        self.backend.write_text(BACKEND)
        self.backend.chmod(0o700)
        (self.root / "grep").symlink_to("/usr/bin/grep")
        source = WRAPPER.read_text().split("\n", 1)[1]
        for old, new in (
            ("/data/adb/modules/rmx3357_neocore_companion/modules", BASE),
            ("/system/bin/modprobe", "./system-probe"),
            ("/vendor/bin/modprobe", "./vendor-probe"),
            ("/sbin/modprobe", "./sbin-probe"),
            ("/data/adb/ksu/bin/busybox", "./busybox"),
        ):
            self.assertIn(old, source)
            source = source.replace(old, new)
        self.assertNotRegex(source, r"/(system|vendor|sbin|data|usr|bin)/")
        self.script = (
            'uname() { [ "$1" = -r ] || return 2; echo "$REL"; return "$RC"; }\n'
            + source
        )

    def index(self, release: str = RELEASE) -> Path:
        dep = self.tree / release / "modules.dep"
        dep.parent.mkdir(parents=True, exist_ok=True)
        dep.write_text("kernel/example.ko:\n")
        return dep

    def invoke(
        self,
        release: str = RELEASE,
        rc: int = 0,
        flavor: str = "toybox",
        args: tuple[str, ...] = ARGS,
    ) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            ["/bin/sh", "-c", self.script, "neocore-modprobe", *args],
            cwd=self.root,
            env={"PATH": ".", "REL": release, "RC": str(rc), "FLAVOR": flavor},
            check=False,
            capture_output=True,
            text=True,
            timeout=5,
        )

    def reject(self, release: str = RELEASE, rc: int = 0) -> None:
        before = self.calls.stat().st_size
        result = self.invoke(release, rc)
        self.assertEqual(
            self.calls.stat().st_size, before, "loader called before rejection"
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("neocore-modprobe:", result.stderr)

    def test_other_release_only(self) -> None:
        self.index("4.19.191")
        self.reject()

    def test_plus_is_not_interchangeable(self) -> None:
        self.index()
        self.reject("4.19.191")

    def test_failed_uname_with_output(self) -> None:
        self.index()
        self.reject(rc=1)

    def test_failed_uname_without_output(self) -> None:
        self.index()
        self.reject("", rc=1)

    def test_bad_release_with_existing_index(self) -> None:
        for release in ("", ".", "..", "4.19/suffix", "4.19 debug", "4.19\nextra"):
            with self.subTest(release=release):
                self.index(release)
                self.reject(release)

    def test_missing_index(self) -> None:
        self.reject()

    def test_empty_index(self) -> None:
        self.index().write_bytes(b"")
        self.reject()

    def test_unreadable_index(self) -> None:
        index = self.index()
        index.chmod(0)
        if os.access(index, os.R_OK):
            self.skipTest("current user can read mode 000")
        self.reject()

    def test_directory_as_index(self) -> None:
        (self.tree / RELEASE / "modules.dep").mkdir(parents=True)
        self.reject()

    def test_linked_directory(self) -> None:
        (self.tree / RELEASE).symlink_to(self.index("4.19.191").parent)
        self.reject()

    def test_linked_index(self) -> None:
        (self.tree / RELEASE).mkdir()
        (self.tree / RELEASE / "modules.dep").symlink_to(self.index("4.19.191"))
        self.reject()

    def test_exact_toybox_directory_and_arguments(self) -> None:
        self.index("4.19.191")
        self.index()
        result = self.invoke()
        self.assertEqual(result.returncode, 17, result.stderr)
        self.assertEqual(
            self.calls.read_text().split("\0"),
            [
                "system-probe",
                "--help",
                "system-probe",
                "-d",
                f"{BASE}/lib/modules/{RELEASE}",
                *ARGS,
                "",
            ],
        )

    def test_busybox_directory_and_arguments(self) -> None:
        self.index("4.19.191")
        self.backend.rename(self.root / "vendor-probe")
        result = self.invoke("4.19.191", flavor="BusyBox")
        self.assertEqual(result.returncode, 17, result.stderr)
        self.assertEqual(
            self.calls.read_text().split("\0"),
            ["vendor-probe", "--help", "vendor-probe", "-d", BASE, *ARGS, ""],
        )

    def test_busybox_applet(self) -> None:
        self.index("4.19.191-rc1_test+")
        self.backend.rename(self.root / "busybox")
        result = self.invoke("4.19.191-rc1_test+")
        self.assertEqual(result.returncode, 17, result.stderr)
        self.assertEqual(
            self.calls.read_text().split("\0"),
            ["busybox", "modprobe", "-d", BASE, *ARGS, ""],
        )

    def test_empty_arguments(self) -> None:
        self.index()
        result = self.invoke(args=())
        self.assertEqual(result.returncode, 1)
        self.assertIn("Usage: neocore-modprobe", result.stderr)
        self.assertEqual(self.calls.read_bytes(), b"")


if __name__ == "__main__":
    unittest.main()
