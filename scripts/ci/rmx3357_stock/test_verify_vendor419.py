"""Offline regression fixtures. No phone, firmware or kmod calls."""

import importlib.util
import unittest
from pathlib import Path
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    "verify_vendor419", Path(__file__).with_name("verify_vendor419.py")
)
if spec is None or spec.loader is None:
    raise ImportError("verify_vendor419.py missing")
v = importlib.util.module_from_spec(spec)
spec.loader.exec_module(v)


def module(versions, exports=None, deps=()):
    return {
        "imports": versions,
        "exports": exports or {},
        "dependencies": set(deps),
        "proprietary": False,
        "sha256": "synthetic",
    }


class Vendor(unittest.TestCase):
    def setUp(self):
        self.core = {"module_layout": (1, "EXPORT_SYMBOL")}
        self.rows = {
            "radio": module({"module_layout": 1}, {"chip": 3}),
            "wifi": module({"module_layout": 1, "chip": 3}, deps=("radio",)),
            "other": module({"module_layout": 2}),
        }
        self.graph = {"radio": set(), "wifi": {"radio"}, "other": set()}

    def check(self):
        return v.audit(
            self.core, self.rows, self.graph, v.load_order(self.graph, ["wifi"])
        )

    def test_both_inventories(self):
        full = {name + ".ko" for name in v.EXPECTED}
        active = full - {"fpsgo.ko"}
        for cohort in (full, active):
            self.assertEqual(v.inventory(cohort | v.INDEXES, sorted(active)), cohort)

    def test_unexpected_files_and_missing_modules(self):
        full = {name + ".ko" for name in v.EXPECTED} | v.INDEXES
        active = full - {"fpsgo.ko"}
        requested = sorted(active - v.INDEXES)
        for group in (active, full):
            for filename in active:
                with (
                    self.subTest(group=len(group), missing=filename),
                    self.assertRaises(ValueError),
                ):
                    v.inventory(group - {filename}, requested)
            for extra in (
                "spoof.ko",
                "extra.ko.xz",
                "modules.dep.bin",
                "modules.alias.bin",
            ):
                with (
                    self.subTest(group=len(group), extra=extra),
                    self.assertRaises(ValueError),
                ):
                    v.inventory(group | {extra}, requested)
            for invalid in (
                requested[1:],
                requested + requested[:1],
                requested + ["fpsgo.ko"],
                [],
            ):
                with (
                    self.subTest(group=len(group), requested=invalid),
                    self.assertRaises(ValueError),
                ):
                    v.inventory(group, invalid)

    def test_outside_cohort_not_silently_approved(self):
        result = self.check()
        self.assertEqual(result["failed"], ["other"])
        self.assertEqual(result["failed_in_closure"], [])
        self.assertEqual(result["modules"]["wifi"]["peer_records"], 1)

    def test_wrong_peer_crc(self):
        self.rows["radio"]["exports"]["chip"] = 4
        self.assertEqual(self.check()["failed_in_closure"], ["wifi"])

    def test_wrong_core_crc(self):
        self.core["module_layout"] = (2, "EXPORT_SYMBOL")
        self.assertEqual(self.check()["failed_in_closure"], ["radio", "wifi"])

    def test_missing_provider(self):
        self.rows["radio"]["imports"]["missing"] = 9
        self.assertEqual(self.check()["failed_in_closure"], ["radio"])

    def test_dependency_disagrees(self):
        self.graph["wifi"].clear()
        with self.assertRaisesRegex(ValueError, "dependency mismatch"):
            self.check()

    def test_duplicate_provider(self):
        self.rows["other"]["exports"]["chip"] = 3
        with self.assertRaisesRegex(ValueError, "duplicate provider"):
            self.check()

    def test_proprietary_gpl_import(self):
        self.rows["radio"]["proprietary"] = True
        self.core["module_layout"] = (1, "EXPORT_SYMBOL_GPL")
        self.assertEqual(self.check()["failed_in_closure"], ["radio"])

    def test_dependency_cycle(self):
        self.graph["radio"].add("wifi")
        with self.assertRaisesRegex(ValueError, "invalid dependency"):
            self.check()

    def test_extent(self):
        line = "super: 2048 .. 3072: vendor (1024 sectors)"
        self.assertEqual(v.vendor_extent(line), (1 << 20, 1 << 19))
        for bad in (line + "\n" + line, line.replace("3072", "3073"), ""):
            with self.assertRaises(ValueError):
                v.vendor_extent(bad)

    def test_missing_import_crc(self):
        def fake(*args):
            return {
                "-h": "AArch64 little endian ELF64 REL (Relocatable file)",
                "name": "radio",
                "vermagic": "4.19",
                "-Ws": "1: 0 0 FUNC GLOBAL DEFAULT UND missing",
                "--show-modversions": "0x00000001 module_layout",
            }[args[2] if args[0] == "modinfo" else args[1]]

        with (
            patch.object(v, "text", side_effect=fake),
            self.assertRaisesRegex(ValueError, "missing version"),
        ):
            v.inspect(Path("radio.ko"), "4.19")


if __name__ == "__main__":
    unittest.main()
