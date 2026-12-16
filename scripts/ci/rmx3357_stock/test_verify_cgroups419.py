# SPDX-License-Identifier: GPL-2.0-only
"""Run python3 -IB test_verify_cgroups419.py with gate.py in the same folder."""

import gzip
import importlib.util
import json
import unittest
from pathlib import Path

spec = importlib.util.spec_from_file_location(
    "verify_cgroups419", Path(__file__).with_name("verify_cgroups419.py")
)
if spec is None or spec.loader is None:
    raise ImportError("missing adjacent verifier")
v = importlib.util.module_from_spec(spec)
spec.loader.exec_module(v)


def rule(ctrl, optional=False):
    return {"Controller": ctrl, "Path": f"/dev/{ctrl}", "Optional": optional}


class Tests(unittest.TestCase):
    def setUp(self):
        self.system = {
            "Cgroups": [
                rule("blkio"),
                rule("cpu"),
                rule("cpuset"),
                rule("memory", True),
            ],
            "Cgroups2": {
                "Path": "/sys/fs/cgroup",
                "Controllers": [{"Controller": "freezer", "Path": "."}],
            },
        }
        self.vendor = {"Cgroups": [rule("schedtune", True)]}
        self.cfg = b"CONFIG_IKCONFIG=y\nCONFIG_CGROUPS=y\nCONFIG_BLK_CGROUP=y\nCONFIG_CGROUP_SCHED=y\nCONFIG_CPUSETS=y\n"
        self.names = {
            "io_cgrp_subsys",
            "cpu_cgrp_subsys",
            "cpuset_cgrp_subsys",
            "cgroup_freeze_show",
            "cgroup_freeze_write",
        }
        self.exports = {"io_cgrp_subsys"}
        self.layout = (
            "super: 4 .. 8: vendor (4 sectors)\nsuper: 8 .. 12: system (4 sectors)"
        )

    def profile(self):
        return v.profile(
            {"system": json.dumps(self.system), "vendor": json.dumps(self.vendor)}
        )

    def check(self):
        return v.inspect(self.profile(), self.cfg, self.names, self.exports)

    def test_exact_early_prereqs_optional_absent(self):
        self.assertEqual(self.check()["missing"], [])
        self.assertFalse(self.check()["v1"]["memory"]["present"])

    def test_real_failure_shape(self):
        self.cfg = self.cfg.replace(
            b"CONFIG_BLK_CGROUP=y", b"# CONFIG_BLK_CGROUP is not set"
        )
        self.names.remove("io_cgrp_subsys")
        self.exports.clear()
        self.assertEqual(self.check()["missing"], ["blkio"])

    def test_config_without_symbol(self):
        self.names.remove("io_cgrp_subsys")
        self.exports.clear()
        with self.assertRaises(ValueError):
            self.check()

    def test_symbol_without_export(self):
        self.exports.clear()
        with self.assertRaises(ValueError):
            self.check()

    def test_absent_v2_freezer(self):
        self.names.remove("cgroup_freeze_show")
        self.assertEqual(self.check()["missing"], ["cgroup2.freeze"])

    def test_duplicate_override(self):
        self.vendor["Cgroups"].append(rule("cpu"))
        with self.assertRaises(ValueError):
            self.profile()

    def test_controller_optional_string(self):
        self.vendor["Cgroups"][0]["Optional"] = "true"
        with self.assertRaises(ValueError):
            self.profile()

    def test_optionalizing_blkio_does_not_pass(self):
        self.system["Cgroups"][0]["Optional"] = True
        with self.assertRaises(ValueError):
            self.profile()

    def test_unrecognized_v2_override(self):
        self.vendor["Cgroups2"] = {}
        with self.assertRaises(ValueError):
            self.profile()

    def test_duplicate_ikconfig(self):
        mark = b"IKCFG_ST" + gzip.compress(self.cfg) + b"IKCFG_ED"
        self.assertEqual(v.ikconfig(mark), self.cfg)
        with self.assertRaises(ValueError):
            v.ikconfig(mark + mark)

    def test_bad_ikconfig_suffix(self):
        with self.assertRaises(ValueError):
            v.ikconfig(b"IKCFG_ST" + gzip.compress(self.cfg) + b"tailIKCFG_ED")

    def test_bounds_and_overlap(self):
        self.assertEqual(v.extents(self.layout, 12 * 512)["system"], (4096, 6144))
        with self.assertRaises(ValueError):
            v.extents(self.layout, 11 * 512)
        with self.assertRaises(ValueError):
            v.extents(self.layout.replace("8 .. 12", "7 .. 11"), 12 * 512)

    def test_fragmented_extent(self):
        with self.assertRaises(ValueError):
            v.extents(self.layout + "\nsuper: 12 .. 14: system (2 sectors)", 14 * 512)

    def test_missing_profile_key(self):
        self.system.pop("Cgroups2")
        with self.assertRaises(ValueError):
            self.profile()


if __name__ == "__main__":
    unittest.main()
