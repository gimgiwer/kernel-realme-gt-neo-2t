"""Synthetic inventories only; never reads an actual device."""

import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

from check_connectivity import check, check_stage

CONFIG = """CONFIG_ARM64=y
CONFIG_MODULES=y
CONFIG_MODVERSIONS=y
CONFIG_MTK_COMBO=m
CONFIG_MTK_BTIF=m
CONFIG_MTK_COMBO_CHIP_CONSYS_6893=y
CONFIG_MTK_COMBO_BT=m
CONFIG_MTK_COMBO_WIFI=m
CONFIG_MTK_CONNSYS_DEDICATED_LOG_PATH=y
CONFIG_CFG80211=m
"""

COMMON = """kernel/cfg80211.ko:
kernel/btif_drv.ko:
kernel/connadp.ko:
extra/connfem.ko:
extra/conninfra.ko: kernel/connadp.ko
extra/bt_drv_6893.ko: kernel/btif_drv.ko extra/conninfra.ko extra/connfem.ko kernel/connadp.ko
extra/wmt_chrdev_wifi.ko:
extra/wmt_chrdev_wifi_connac2.ko: extra/conninfra.ko kernel/connadp.ko
extra/wlan_drv_gen4m_6893.ko: kernel/cfg80211.ko extra/wmt_chrdev_wifi_connac2.ko extra/connfem.ko extra/conninfra.ko kernel/connadp.ko
"""


class Inventory(unittest.TestCase):
    def test_real_layout_synthetic_data(self):
        with TemporaryDirectory() as root:
            out = Path(root) / "out"
            version = out / "include/config/kernel.release"
            version.parent.mkdir(parents=True)
            index = Path(root) / "lib/modules/5.10.236-test/modules.dep"
            index.parent.mkdir(parents=True)
            version.write_text("5.10.236-test\n")
            (out / ".config").write_text(CONFIG)
            index.write_text(COMMON)
            self.assertEqual(len(check_stage(out, Path(root), "common")), 8)
            version.write_text("4.19.191+\n")
            with self.assertRaisesRegex(ValueError, "5.10.236"):
                check_stage(out, Path(root), "common")

    def test_single_and_compressed(self):
        single = COMMON.replace("extra/wmt_chrdev_wifi.ko:\n", "").replace(
            "_6893.ko: kernel/cfg", ".ko: kernel/cfg"
        )
        single = single.replace("_connac2.ko", ".ko").replace(".ko", ".ko.zst")
        self.assertIn("wlan_drv_gen4m", check(CONFIG, single, "single"))
        with self.assertRaisesRegex(ValueError, "missing inventory"):
            check(CONFIG, single, "common")

    def test_config(self):
        for bad in [
            CONFIG.replace("CFG80211=m", "CFG80211=y"),
            CONFIG.replace("BTIF=m", "BTIF=y"),
            CONFIG.replace("CONFIG_CFG80211=m", ""),
            CONFIG.replace("MODVERSIONS=y", "MODVERSIONS=n"),
            CONFIG + "CONFIG_MTK_COMBO=m",
            CONFIG + "CONFIG_WLAN_DRV_BUILD_IN=y",
        ]:
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                check(bad, COMMON, "common")

    def test_bad_inventory(self):
        for bad, msg in [
            (COMMON.replace("kernel/btif_drv.ko:\n", ""), "missing inventory"),
            (COMMON.replace("kernel/connadp.ko:\n", ""), "missing inventory"),
            (COMMON.replace(": kernel/btif_drv.ko", ":"), "missing depmod edge"),
            (COMMON.replace(": kernel/cfg80211.ko", ":"), "missing depmod edge"),
            (
                COMMON.replace(
                    " extra/wmt_chrdev_wifi_connac2.ko ", " extra/wmt_chrdev_wifi.ko "
                ),
                "missing depmod edge",
            ),
            (COMMON + "other/btif-drv.ko:\n", "ambiguous provider"),
            (COMMON + "kernel/btif_drv.ko:\n", "duplicate"),
            (
                COMMON.replace(
                    "kernel/connadp.ko:", "kernel/connadp.ko: extra/conninfra.ko"
                ),
                "cycle",
            ),
            (
                COMMON.replace("extra/connfem.ko:", "extra/connfem.ko: x.ko"),
                "unindexed",
            ),
            (COMMON.replace("kernel/btif_drv", "../btif_drv"), "relative"),
        ]:
            with self.subTest(msg=msg), self.assertRaisesRegex(ValueError, msg):
                check(CONFIG, bad, "common")

    def test_unknown_profile_and_malformed_config(self):
        for mode, cfg in [
            ("auto", CONFIG),
            ("common", CONFIG + " CONFIG_WLAN_DRV_BUILD_IN=y"),
            ("common", CONFIG + "CONFIG_WLAN_DRV_BUILD_IN = y"),
            ("single", CONFIG + "CONFIG_MTK_COMBO_CHIP_CONSYS_7902=y"),
        ]:
            with (
                self.subTest(mode=mode, cfg=cfg),
                self.assertRaisesRegex(ValueError, "profile|config"),
            ):
                check(cfg, COMMON, mode)

    def test_common_permits_other_chip_flag(self):
        self.assertEqual(
            len(
                check(CONFIG + "CONFIG_MTK_COMBO_CHIP_CONSYS_7902=y", COMMON, "common")
            ),
            8,
        )

    def test_mixed_selected_adapters_rejected(self):
        bad = COMMON.replace(
            " kernel/cfg80211.ko ", " extra/wmt_chrdev_wifi.ko kernel/cfg80211.ko "
        )
        with self.assertRaisesRegex(ValueError, "mixed WLAN"):
            check(CONFIG, bad, "common")

    def test_invalid_flattened_index(self):
        for bad, msg in [
            (
                COMMON.replace(
                    " kernel/cfg80211.ko ", " kernel/cfg80211.ko kernel/cfg80211.ko "
                ),
                "duplicate",
            ),
            (
                COMMON.replace(
                    "extra/connfem.ko kernel/connadp.ko", "extra/connfem.ko"
                ),
                "closure",
            ),
            (
                COMMON.replace(
                    "extra/conninfra.ko extra/connfem.ko kernel/connadp.ko",
                    "kernel/connadp.ko extra/conninfra.ko extra/connfem.ko",
                ),
                "order",
            ),
            (
                COMMON.replace("extra/connfem.ko:", "extra/connfem.ko: extra/a-b.ko")
                + "extra/a-b.ko:\nextra/a_b.ko:\n",
                "ambiguous",
            ),
        ]:
            with self.subTest(msg=msg), self.assertRaisesRegex(ValueError, msg):
                check(CONFIG, bad, "common")
