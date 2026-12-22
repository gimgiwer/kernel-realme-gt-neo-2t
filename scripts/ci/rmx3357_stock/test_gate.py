"""Small synthetic contracts only. No Android execution, release or module loading."""

import gzip
import importlib.util
import io
import struct
import subprocess
import sys
import tarfile
import tempfile
import unittest
import warnings
import zipfile
from pathlib import Path
from unittest.mock import patch

SCRIPT = Path(__file__).with_name("gate.py")
spec = importlib.util.spec_from_file_location("gate", SCRIPT)
g = importlib.util.module_from_spec(spec)
spec.loader.exec_module(g)
KO = "lib/modules/4.19.191+/kernel/test.ko"
DEP = "lib/modules/4.19.191+/modules.dep"
ORDER = "lib/modules/4.19.191+/modules.order"
BUILT = b"kernel/test.ko\n"
INDEX = b"kernel/test.ko:\n"


class Stock(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.out = self.root / "modules_dl"
        self.out.mkdir()
        (self.out / g.STOCK).write_bytes(b"fixture rollback")
        self.module_bundle()

    def module_bundle(
        self, content=b"current", bundle=True, *, order=BUILT, extra=None, dep=INDEX
    ):
        entries = {KO: content, ORDER: order}
        if dep is not None:
            entries[DEP] = dep
        elif bundle:
            (self.out / "modules_stage" / DEP).unlink(missing_ok=True)
        if extra:
            entries[extra] = b"extra"
        if bundle:
            (self.out / "modules.order").write_bytes(order)
            with tarfile.open(self.out / g.ARCHIVE, "w:gz") as tar:
                for name, data in entries.items():
                    path = self.out / "modules_stage" / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_bytes(data)
                    info = tarfile.TarInfo(name)
                    info.size = len(data)
                    tar.addfile(info, io.BytesIO(data))
        with zipfile.ZipFile(self.root / g.ZIP, "w") as archive:
            for name, data in entries.items():
                archive.writestr("modules/" + name, data)

    def pin(self, **kw):
        changes = patch.multiple(g, **kw)
        changes.start()
        self.addCleanup(changes.stop)

    def checks(self, assets=g.ASSETS):
        data = "".join(
            f"{g.sha((self.out / f).read_bytes())}  {f}\n" for f in sorted(assets)
        )
        (self.out / "SHA256SUMS.txt").write_text(data)
        return g.sha(data.encode())

    def stage(self, crc=1, sidecar=None, profile=True):
        # Scale the test envelope only. Production takes no selector/hash overrides.
        image = bytearray(1024)
        image[56:60] = b"ARM\x64"
        struct.pack_into(
            "60s", image, 80, b"4.19.191+ SMP preempt mod_unload modversions aarch64"
        )
        for ref, target, name in [(164, 272, b"module_layout"), (172, 300, b"second")]:
            struct.pack_into("<i", image, ref, target - ref)
            image[target : target + len(name)] = name
        struct.pack_into("<II", image, 176, crc, 2)
        (self.out / "System.map").write_text(
            "0000 T _text\n0050 d vermagic\n"
            "00a0 R __start___ksymtab\n00a8 R __stop___ksymtab\n"
            "00a8 R __start___ksymtab_gpl\n00b0 R __stop___ksymtab_gpl\n"
            "00b0 R __start___kcrctab\n00b4 R __stop___kcrctab\n"
            "00b4 R __start___kcrctab_gpl\n00b8 R __stop___kcrctab_gpl\n"
        )
        (self.out / "Module.symvers").write_text(
            f"0x{crc if sidecar is None else sidecar:08x} module_layout vmlinux EXPORT_SYMBOL\n"
            "0x00000002 second vmlinux EXPORT_SYMBOL_GPL\n"
        )
        packed = gzip.compress(image, mtime=0)
        (self.out / "Image.gz").write_bytes(packed)
        roles = {}
        for role, name in enumerate(g.BOOTS, 1):
            boot = bytearray(32 * 1024)
            boot[:8] = b"ANDROID!"
            struct.pack_into("<I", boot, 8, len(packed))
            struct.pack_into("<II", boot, 36, 2048, 2)
            boot[2048 : 2048 + len(packed)] = packed
            boot[64] = role
            roles[name] = g.sha(boot[64:576] + boot[608:1632])
            (self.out / name).write_bytes(boot)
        pins = {"STOCK_SHA": g.sha(b"fixture rollback"), "MIB": 1024, "PROFILES": roles}
        if profile:
            ids = {g.sha(b"module_layout")[:16]: "P", g.sha(b"second")[:16]: "K"}
            pins.update(profile=lambda: ids)
        self.pin(**pins)
        return self.checks()

    def test_pinned_ids(self):
        self.assertEqual(len(g.profile()), 612)

    def test_missing_entrypoint(self):
        result = subprocess.run(
            [sys.executable, "-IB", SCRIPT, self.out], capture_output=True, check=False
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(result.stdout)
        self.assertNotIn(str(self.root).encode(), result.stderr)

    def test_valid(self):
        receipt = self.stage()
        self.assertEqual(g.kernel(self.out), receipt)
        self.assertEqual(
            g.companion(self.root, receipt), g.sha((self.root / g.ZIP).read_bytes())
        )

    def test_release_only_enforcing(self):
        self.stage()
        (self.out / g.BOOTS[1]).unlink()
        receipt = self.checks(g.ASSETS - {g.BOOTS[1]})
        self.assertEqual(g.kernel(self.out, release=True), receipt)
        self.assertEqual(
            g.companion(self.root, receipt, release=True),
            g.sha((self.root / g.ZIP).read_bytes()),
        )
        with self.assertRaisesRegex(ValueError, "incomplete manifest"):
            g.kernel(self.out)

    def test_release_rejects_extra_permissive_image(self):
        self.stage()
        self.checks(g.ASSETS - {g.BOOTS[1]})
        with self.assertRaisesRegex(ValueError, "unexpected permissive"):
            g.kernel(self.out, release=True)

    def test_release_rejects_renamed_permissive_image(self):
        self.stage()
        (self.out / g.BOOTS[1]).replace(self.out / g.BOOTS[0])
        self.checks(g.ASSETS - {g.BOOTS[1]})
        with self.assertRaisesRegex(ValueError, "wrong boot profile"):
            g.kernel(self.out, release=True)

    def test_missing_real_stock_exports(self):
        self.stage(profile=False)
        with self.assertRaisesRegex(ValueError, "missing required"):
            g.kernel(self.out)

    def test_changed_crc_accepted_when_image_and_sidecar_agree(self):
        receipt = self.stage(crc=99)
        self.assertEqual(g.kernel(self.out), receipt)

    def test_stale_sidecar(self):
        self.stage(sidecar=99)
        with self.assertRaisesRegex(ValueError, "disagree"):
            g.kernel(self.out)

    def test_missing_sidecar(self):
        self.stage()
        (self.out / "System.map").unlink()
        with self.assertRaises(ValueError):
            g.kernel(self.out)

    def test_same_kernel_swapped_profiles(self):
        self.stage()
        (self.out / g.BOOTS[1]).write_bytes((self.out / g.BOOTS[0]).read_bytes())
        self.checks()
        with self.assertRaisesRegex(ValueError, "wrong boot profile"):
            g.kernel(self.out)

    def test_wrong_packed_kernel(self):
        self.stage()
        with (self.out / g.BOOTS[0]).open("r+b") as f:
            f.seek(2048)
            f.write(b"x")
        self.checks()
        with self.assertRaisesRegex(ValueError, "differs from Image"):
            g.kernel(self.out)

    def test_dirty_manifest(self):
        self.stage()
        with (self.out / "SHA256SUMS.txt").open("a") as f:
            f.write(f"{g.STOCK_SHA}  {g.STOCK}\n")
        with self.assertRaises(ValueError):
            g.kernel(self.out)

    def test_stale_module_bundle(self):
        self.stage()
        (self.out / "modules_stage" / KO).write_bytes(b"not archived")
        with self.assertRaisesRegex(ValueError, "current module stage"):
            g.kernel(self.out)

    def test_missing_ordered_module_in_matching_bundle(self):
        self.module_bundle(order=BUILT + b"kernel/second.ko\n")
        self.stage()
        with self.assertRaisesRegex(ValueError, "module set"):
            g.kernel(self.out)

    def test_unordered_extra_module_in_matching_bundle(self):
        self.module_bundle(extra=KO.replace("test.ko", "extra.ko"))
        self.stage()
        with self.assertRaisesRegex(ValueError, "module set"):
            g.kernel(self.out)

    def test_same_count_different_module_in_matching_bundle(self):
        self.module_bundle(order=b"kernel/renamed.ko\n")
        self.stage()
        with self.assertRaisesRegex(ValueError, "module set"):
            g.kernel(self.out)

    def test_staged_order_differs_from_kbuild(self):
        self.stage()
        (self.out / "modules.order").write_bytes(b"kernel/other.ko\n")
        with self.assertRaisesRegex(ValueError, "staged modules.order"):
            g.kernel(self.out)

    def test_duplicate_order_entry(self):
        self.module_bundle(order=BUILT * 2)
        self.stage()
        with self.assertRaisesRegex(ValueError, "invalid modules.order"):
            g.kernel(self.out)

    def test_compressed_modules_in_matching_archives(self):
        for suffix in (
            "kernel/extra.ko.gz",
            "kernel/extra.ko.xz",
            "kernel/extra.ko.zst",
            "kernel/test.ko.gz",
            "updates/extra.ko.xz",
        ):
            name = "lib/modules/4.19.191+/" + suffix
            self.module_bundle(extra=name)
            receipt = self.stage()
            with (
                self.subTest(suffix=suffix, check="kernel"),
                self.assertRaisesRegex(ValueError, "compressed module"),
            ):
                g.kernel(self.out)
            with (
                self.subTest(suffix=suffix, check="companion"),
                self.assertRaisesRegex(ValueError, "compressed module"),
            ):
                g.companion(self.root, receipt)
            (self.out / "modules_stage" / name).unlink()

    def test_bad_module_indices_in_matching_archives(self):
        for dep in (
            None,
            b"",
            b"kernel/test.ko\n",
            b"kernel/test.ko:",
            b"kernel/test.ko:\n" * 2,
            b"kernel/old/test.ko:\n",
            b"kernel/test.ko: kernel/removed.ko\n",
        ):
            self.module_bundle(dep=dep)
            receipt = self.stage()
            with (
                self.subTest(dep=dep, check="kernel"),
                self.assertRaisesRegex(ValueError, "modules.dep"),
            ):
                g.kernel(self.out)
            with (
                self.subTest(dep=dep, check="companion"),
                self.assertRaisesRegex(ValueError, "modules.dep"),
            ):
                g.companion(self.root, receipt)

    def test_partial_module_index(self):
        self.module_bundle(
            order=BUILT + b"kernel/second.ko\n",
            extra=KO.replace("test.ko", "second.ko"),
        )
        self.stage()
        with self.assertRaisesRegex(ValueError, "modules.dep"):
            g.kernel(self.out)

    def test_same_basename_at_distinct_ordered_paths(self):
        self.module_bundle(
            order=BUILT + b"kernel/second/test.ko\n",
            extra=KO.replace("test.ko", "second/test.ko"),
            dep=b"kernel/second/test.ko: kernel/test.ko\n" + INDEX,
        )
        receipt = self.stage()
        self.assertEqual(g.kernel(self.out), receipt)
        self.assertEqual(
            g.companion(self.root, receipt), g.sha((self.root / g.ZIP).read_bytes())
        )

    def test_non_module_metadata(self):
        self.module_bundle(extra=DEP.replace("modules.dep", "modules.alias.bin"))
        receipt = self.stage()
        self.assertEqual(g.kernel(self.out), receipt)
        self.assertEqual(
            g.companion(self.root, receipt), g.sha((self.root / g.ZIP).read_bytes())
        )

    def test_no_latest_fallback(self):
        receipt = self.stage()
        (self.out / g.ARCHIVE).unlink()
        with self.assertRaises(ValueError):
            g.companion(self.root, receipt)

    def test_previous_run(self):
        receipt = self.stage()
        self.module_bundle(b"older")
        self.checks()
        with self.assertRaisesRegex(ValueError, "this run"):
            g.companion(self.root, receipt)

    def test_same_zip_paths_wrong_content(self):
        receipt = self.stage()
        self.module_bundle(b"older", bundle=False)
        with self.assertRaisesRegex(ValueError, "companion modules"):
            g.companion(self.root, receipt)

    def test_duplicate_zip_member(self):
        receipt = self.stage()
        with warnings.catch_warnings(), zipfile.ZipFile(self.root / g.ZIP, "a") as z:
            warnings.simplefilter("ignore", UserWarning)
            z.writestr("modules/" + KO, b"current")
        with self.assertRaisesRegex(ValueError, "duplicate"):
            g.companion(self.root, receipt)

    def test_peer_collision_and_license(self):
        key = g.sha(b"x")[:16]
        for group in ("X", "P"):
            with self.assertRaises(ValueError):
                g.check_exports(
                    {"x": (1, "EXPORT_SYMBOL_GPL")},
                    {key: group},
                )

    def test_builtin_connectivity_requires_all_peer_exports(self):
        ids = {g.sha(b"req")[:16]: "K", g.sha(b"conn")[:16]: "X"}
        g.check_exports(
            {"req": (1, "EXPORT_SYMBOL_GPL"), "conn": (2, "EXPORT_SYMBOL_GPL")},
            ids,
            builtin_connectivity=True,
        )
        with self.assertRaisesRegex(ValueError, "missing required"):
            g.check_exports(
                {"req": (1, "EXPORT_SYMBOL_GPL")},
                ids,
                builtin_connectivity=True,
            )


if __name__ == "__main__":
    unittest.main()
