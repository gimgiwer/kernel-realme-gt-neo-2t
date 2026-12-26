"""Portable synthetic tests; the private build-04 replay requires explicit opt-in."""

import hashlib
import io
import json
import os
import subprocess as sp
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import abi
import lane
import strict


def run_cli(mode, paths, *extra):
    args = [sys.executable, "-B", str(lane.HERE / "lane.py"), mode]
    for key, path in paths.items():
        args.extend(("--" + key, str(path)))
    return sp.run(
        args + list(extra), check=False, capture_output=True, text=True, timeout=60
    )


class ReleaseCommandLine(unittest.TestCase):
    def test_native_boot(self):
        boot = bytearray(1632)
        boot[64:69] = b"foo=0"
        abi.verify_cmdline(boot)

    def test_forbidden_arguments_in_both_header_fields(self):
        for arg in (
            b"neocore.coloros17_bpf=1",
            b"neocore.coloros17_bpf",
            b"androidboot.selinux=permissive",
            b"enforcing=0",
            b"selinux=0",
        ):
            for offset in (64, 608):
                with self.subTest(arg=arg, offset=offset), self.assertRaises(ValueError):
                    boot = bytearray(1632)
                    boot[offset : offset + len(arg)] = arg
                    abi.verify_cmdline(boot)

    def test_argument_crosses_header_boundary(self):
        boot = bytearray(1632)
        boot[64:576] = b" neocore.".rjust(512)
        boot[608:621] = b"coloros17_bpf"
        with self.assertRaises(ValueError):
            abi.verify_cmdline(boot)


class Synthetic(unittest.TestCase):
    """Use text stand-ins, not the actual kernel, modules, vendor tree or manifest."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.paths = {k: self.root / k for k in ("native", "out", "reference", "clang")}
        for path in self.paths.values():
            path.mkdir()
        self.paths["clang"] /= "bin"
        self.paths["clang"].mkdir()
        (self.paths["out"] / "source").mkdir()
        self.work = self.root / "work"
        self.work.mkdir()
        self.paths["lock"] = self.root / "private" / "test.json"
        self.paths["lock"].parent.mkdir()
        self.stage = self.paths["reference"] / "modules"
        self.stage.mkdir()
        targets = json.loads((lane.HERE / "targets.json").read_text())
        names = [name + ".ko" for name, *_ in targets] + ["trace_mmstat.ko"]
        for name in names:
            (self.stage / name).write_text("staged " + name)
        for name in names + ["fpsgo.ko"]:
            (self.paths["native"] / name).write_text("native " + name)
        native = lane.module_hashes(self.paths["native"])
        listing = "".join(f"{h}  {n}\n" for n, h in sorted(native.items()))
        self.lock = {
            "inputs": {"native": native},
            "native_set_sha256": hashlib.sha256(listing.encode()).hexdigest(),
            "modules": lane.module_hashes(self.stage),
        }
        self.save()
        (self.paths["out"] / "Module.symvers").write_text(
            "0x12 module_layout vmlinux EXPORT_SYMBOL\n0x34 core vmlinux EXPORT_SYMBOL\n"
        )

    def save(self):
        self.paths["lock"].write_text(json.dumps(self.lock))

    def test_missing_empty_and_malformed_lock(self):
        for value in (None, "", "null", "[]", "{}"):
            paths = {
                **self.paths,
                "lock": self.root / "invalid",
                "out": self.root / "absent-out",
            }
            if value is not None:
                paths["lock"].write_text(value)
            for mode in ("verify", "rebuild"):
                with self.subTest(value=value, mode=mode):
                    r = run_cli(mode, paths)
                    self.assertEqual(r.returncode, 2, r.stderr)
                    self.assertNotIn("absent-out", r.stderr)
                    self.assertNotIn("strict CRC", r.stdout)
        self.assertFalse(any(self.work.iterdir()))

    def test_rebuild_needs_explicit_separate_work(self):
        for extra in (
            (),
            ("--work", str(self.paths["native"])),
            ("--work", str(self.paths["out"])),
        ):
            r = run_cli("rebuild", self.paths, *extra)
            self.assertEqual(r.returncode, 2)
            self.assertIn("--work", r.stderr)
        self.assertFalse(any(self.work.iterdir()))

    def test_valid_external_work_creates_nothing(self):
        a = SimpleNamespace(work=self.work, **self.paths)
        self.assertEqual(lane.checked_workspace(a), self.work.resolve())
        self.assertFalse(any(self.work.iterdir()))

    def test_lane_propagates_gate_results(self):
        a = SimpleNamespace(**self.paths)
        for code, summary in (
            (
                0,
                "strict CRC: 10/10 modules pass; 0 bad module-symbol pairs, 0 unique symbols",
            ),
            (
                1,
                "strict CRC: 9/10 modules pass; 1 bad module-symbol pairs, 1 unique symbols",
            ),
            (2, ""),
            (0, ""),
        ):
            result = sp.CompletedProcess([], code, stdout=summary, stderr="")
            with (
                self.subTest(code=code, summary=summary),
                patch("lane.sp.run", return_value=result) as process,
                redirect_stdout(io.StringIO()),
            ):
                if summary:
                    self.assertEqual(lane.evaluate(a, a.reference, self.lock), code)
                else:
                    with self.assertRaisesRegex(ValueError, "strict verifier error"):
                        lane.evaluate(a, a.reference, self.lock)
                args = process.call_args.args[0]
                self.assertEqual(args.count("--replace"), 9)
                self.assertNotIn(str(self.stage / "fpsgo.ko"), args)

    def test_manifest_stops_extra_fpsgo_or_wrong_native_set(self):
        self.lock["modules"]["fpsgo.ko"] = "not-a-module"
        self.save()
        r = run_cli("verify", self.paths)
        self.assertEqual(r.returncode, 2)
        self.assertIn("expected nine reference modules", r.stderr)
        del self.lock["modules"]["fpsgo.ko"]
        self.lock["native_set_sha256"] = "wrong-native-set"
        self.save()
        r = run_cli("verify", self.paths)
        self.assertEqual(r.returncode, 2)
        self.assertIn("native module fingerprint", r.stderr)

    def test_invalid_module_bytes_stop_before_strict(self):
        (self.stage / "bt_drv_6893.ko").write_text("changed")
        with (
            patch("lane.sp.run") as run,
            self.assertRaisesRegex(ValueError, "modules/bt_drv_6893.ko differs"),
        ):
            lane.evaluate(None, self.paths["reference"], self.lock)
        run.assert_not_called()

    def test_source_change_and_link_escape(self):
        base = self.root / "input"
        base.mkdir()
        (base / "Kbuild").write_text("obj-m := chip.o")
        (base / "firmware.bin").write_bytes(b"not a source file")
        first = lane.inventory(base, True)
        self.assertEqual(first["files"], 1)
        (base / "Kbuild").write_text("obj-m := test.o")
        self.assertNotEqual(first, lane.inventory(base, True))
        (base / "unsafe").symlink_to("..")
        with self.assertRaisesRegex(ValueError, "outside source tree"):
            lane.inventory(base, True)

    def test_disk_load_guard(self):
        with (
            patch("lane.shutil.disk_usage") as disk,
            patch("lane.Path.read_text", return_value="MemAvailable: 8388608 kB"),
        ):
            disk.return_value.free = 3 << 30
            with self.assertRaisesRegex(ValueError, "disk reserve"):
                lane.budget(self.work, self.paths["native"])
            disk.return_value.free = 40 << 30
            with (
                patch("lane.os.getloadavg", return_value=(13, 1, 1)),
                self.assertRaisesRegex(ValueError, "memory/load limit"),
            ):
                lane.budget(self.work, self.paths["native"])

    def test_changed_toolchain_or_kernel_is_rejected(self):
        expected = dict.fromkeys(
            (
                "commit",
                "clang",
                "kernel",
                "generated",
                "tools",
                "vendor_trees",
                "native",
                "support",
            ),
            "synthetic",
        )
        for key in expected:
            with (
                self.subTest(key=key),
                self.assertRaisesRegex(ValueError, "inputs/" + key),
            ):
                lane.match({**expected, key: None}, expected, "inputs")

    def audit(self, versions, *, peer=True):
        # Exercise the real metadata parsers and provider/CRC gate without a device,
        # ELF files, kmod, toolchain, kernel or private lock.
        def metadata(*cmd):
            path = Path(cmd[-1])
            command = cmd[:-1]
            if command == ("readelf", "-h"):
                return "ELF64 AArch64"
            if command == ("modinfo", "-F", "name"):
                return path.stem
            if command == ("modinfo", "-F", "vermagic"):
                return "4.19.191+ SMP preempt mod_unload modversions aarch64"
            if command == ("readelf", "-SW"):
                return "__ksymtab" if peer and path.name == "conninfra.ko" else ""
            if command == ("modprobe", "--show-exports"):
                return "0x56 shared\n"
            if command == ("readelf", "-Ws"):
                symbols = ("core", "shared") if path.name == "fpsgo.ko" else ("core",)
                return "".join(
                    f"1: 0 0 FUNC GLOBAL DEFAULT UND {name}\n" for name in symbols
                )
            if command == ("modprobe", "--show-modversions"):
                return "0x12 module_layout\n" + (
                    versions if path.name == "fpsgo.ko" else "0x34 core\n"
                )
            self.fail(f"unexpected external command: {command}")

        args = [
            "strict.py",
            "--out",
            str(self.paths["out"]),
            "--vendor",
            str(self.paths["native"]),
            "--native-set-sha256",
            self.lock["native_set_sha256"],
            "--details",
        ]
        for name in self.lock["modules"]:
            args.extend(("--replace", str(self.stage / name)))
        out = io.StringIO()
        with (
            patch.object(sys, "argv", args),
            patch("strict.command", metadata),
            patch("abi.command", metadata),
            patch("strict.verify_boot") as boot,
            redirect_stdout(out),
        ):
            code = strict.main()
        boot.assert_called_once()
        return code, out.getvalue()

    def test_exact_core_and_peer_match(self):
        code, result = self.audit("0x34 core\n0x56 shared\n")
        self.assertEqual(code, 0, result)
        self.assertIn("strict CRC: 10/10 modules pass; 0 bad", result)
        self.assertEqual(result.count("\tstaged\t"), 9)
        self.assertIn("fpsgo.ko\tnative", result)

    def test_bad_core_peer_provider_or_missing_record(self):
        for versions, peer, expected in [
            ("0x35 core\n0x56 shared\n", True, "CRC\tfpsgo.ko\tcore"),
            ("0x34 core\n0x57 shared\n", True, "CRC\tfpsgo.ko\tshared"),
            ("0x34 core\n", True, "shared missing provider or CRC"),
            ("0x34 core\n0x56 shared\n", False, "shared missing provider or CRC"),
        ]:
            with self.subTest(versions=versions, peer=peer):
                code, result = self.audit(versions, peer=peer)
                self.assertEqual(code, 1, result)
                self.assertIn("strict CRC: 9/10 modules pass", result)
                self.assertIn(expected, result)

    def test_duplicate_version_is_invalid(self):
        with self.assertRaisesRegex(ValueError, "duplicate import CRC"):
            self.audit("0x34 core\n0x34 core\n0x56 shared\n")


@unittest.skipUnless(
    os.environ.get("RMX3357_VENDOR_FIXTURE"), "private replay not requested"
)
class PrivateFixture(unittest.TestCase):
    def test_strict_gate_remains_red(self):
        # Explicit opt-in only. The local file holds paths, never hash overrides.
        paths = json.loads(Path(os.environ["RMX3357_VENDOR_FIXTURE"]).read_text())
        self.assertEqual(set(paths), {"lock", "native", "out", "clang", "reference"})
        r = run_cli("verify", paths)
        self.assertEqual(r.returncode, 1, r.stderr)
        self.assertIn("Byte-exact modules: 9 / 9", r.stdout)
        self.assertEqual(
            sum(row.endswith("\tPASS") for row in r.stdout.splitlines()), 9
        )
        self.assertIn(
            "strict CRC: 9/10 modules pass; 3 bad module-symbol pairs", r.stdout
        )
        wrong = {
            (cols[1], cols[2])
            for cols in [s.split("\t") for s in r.stdout.splitlines()]
            if cols[0] == "CRC"
        }
        self.assertEqual(
            wrong,
            {
                ("fpsgo.ko", x)
                for x in ("kmalloc_caches", "kmem_cache_alloc_trace", "module_layout")
            },
        )


if __name__ == "__main__":
    unittest.main()
