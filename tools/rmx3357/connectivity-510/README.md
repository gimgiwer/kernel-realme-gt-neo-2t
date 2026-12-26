# RMX3357: experimental 5.10.236 connectivity inventory

This is a preflight for one **modular** packaging profile, not a 5.10 build,
board port, release, or guarantee that the radios will work. It reads text
only. No kernel module, proprietary data, toolchain or firmware is included.
The code here is an independent metadata check, not a reimplementation of
MediaTek drivers.

## Run

Use Python 3.10+ and a trusted, generated ARM64 kernel output directory plus
a **single consolidated** module staging tree with a matching kmod v34-style
flattened, topologically sorted depmod index.
Do not pass a defconfig fragment, a device partition or a split index.
Replace OUT and STAGE with those two paths:

    python3 -B -m unittest -v test_connectivity
    python3 -B check_connectivity.py OUT STAGE --mode common

For an explicitly configured, single-chip 6893/Connac 2.0 build, select
`--mode single`. Selection is manual; the index cannot prove the chip flags.
The files read are OUT/.config, OUT/include/config/kernel.release and
STAGE/lib/modules/<release>/modules.dep. Tests use synthetic text fixtures.

The gate checks a deliberately narrow policy: 8 module names, the selected
build flags, 3 required entries in dependency lists and a finite, unambiguous
indexed dependency closure. [kmod v34 depmod][dep] flattens transitive dependencies
and lists consumers before their providers. The gate rejects incomplete or
misordered lists in the selected closure, but it **cannot** infer direct imports
or prove chronological module load order. Other depmod formats are out of scope.
[The vendor Makefile][oc] can set WLAN_DRV_BUILD_IN outside Kconfig: an absent flag
in .config is not proof of an external build. Inspect final build flags separately.
Both WLAN variants may be present in a common package. The 6893 driver must
list the Connac 2.0 adapter, not both adapter variants. A positive result is **not** a check that
the index is fresh, the binaries exist, all providers were rebuilt, or the
generated modules contain the intended imports. Never use a positive result
alone to claim compatibility. Additional verification needs real Kbuild
outputs, modpost, namespaced exports, symbol versions/CRC, module signing,
final device package/load order, board wiring and real device tests.

## Why these checks

* Realme 4.19 selects built-in BTIF, COMBO and CFG80211. OPPO's 5.10
  k6893 fragment selects modular BTIF and COMBO; it does **not** explicitly
  set CFG80211. The separate mgk profile explicitly sets CFG80211=m.
  Check the **final** generated .config; do not assume fragment composition.
  For this profile the corresponding providers are btif_drv, connadp and
  cfg80211. A different valid kernel design can fail this policy.
* The OPPO common WLAN target is 6893 / CONNAC2X2_SOC3_0 / AXI / Connac 2.0.
  It pairs wlan_drv_gen4m_6893 with wmt_chrdev_wifi_connac2. In the **same**
  common build the unqualified wmt_chrdev_wifi target is Connac 1.0.
  In single mode the unqualified names can be correct if the product
  explicitly sets the chip and Connac 2.0 options. Realme and OPPO publish
  identical Gen4m and adapter Android.mk selectors at these pins. This is
  a build-mode distinction, not a change introduced in Linux 5.10.
* The 6893 Bluetooth driver uses six mtk_wcn_btif_* operations. Its
  Android.mk explicitly lists conninfra and connfem, not the in-tree BTIF
  provider. With MTK_BTIF=m also account for btif_drv.ko in the staged
  dependency graph. This does not imply a shipping package is broken.
* A 4.19 WLAN binary is not a 5.10 build input. In the 5.10 cfg80211
  header, cfg80211_rx_mgmt and cfg80211_find_ie_match are inline wrappers
  for cfg80211_rx_mgmt_khz and cfg80211_find_elem_match, respectively.
  Rebuild against the selected headers; do not rename a 4.19 module.

## Primary sources (pinned)

* [Realme k6893 config][rk] (58, 180–185, 421); [Realme Gen4m][rw] and
  [Realme adapter][ra].
* [OPPO k6893 fragment][ok] (50–62), [OPPO mgk config][og] (63–83, 720),
  [BTIF Kbuild][ob] (21–22), [connectivity Kbuild][oc] (39–46),
  [wireless Kbuild][ow] (2).
* [OPPO Gen4m selection][mw] (5–16, 72–78), [adapter selection][ma]
  (5–17), [adapter Makefile][mc] (67–69), [BT selection][mb] (20–21),
  [BTIF dependencies][md] (9–10), [BTIF caller][me] (1184–1222).
* [cfg80211 header][oh] (5791–5806, 7288–7294), [scan][os] (1317),
  [management events][om] (814).

[rk]: https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source/blob/89723cb333ee7fa7835a2dde45353b496283b0e7/arch/arm64/configs/k6893v1_64_k419_defconfig
[rw]: https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source/blob/d345e9bed403a56e954104f08407605e82b2181e/vendor/mediatek/kernel_modules/connectivity/wlan/core/gen4m/Android.mk
[ra]: https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source/blob/d345e9bed403a56e954104f08407605e82b2181e/vendor/mediatek/kernel_modules/connectivity/wlan/adaptor/Android.mk
[ok]: https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/arch/arm64/configs/k6893v1_64_k510_defconfig
[og]: https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/arch/arm64/configs/mgk_64_k510_defconfig
[ob]: https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/drivers/misc/mediatek/btif/common/Makefile
[oc]: https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/drivers/misc/mediatek/connectivity/Makefile
[ow]: https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/net/wireless/Makefile
[mw]: https://github.com/oppo-source/android_kernel_modules_oppo_mt6983/blob/bbfd4ddeeb19364d81b71c13faf8feffa1a77dda/vendor/mediatek/kernel_modules/connectivity/wlan/core/gen4m/Android.mk
[ma]: https://github.com/oppo-source/android_kernel_modules_oppo_mt6983/blob/bbfd4ddeeb19364d81b71c13faf8feffa1a77dda/vendor/mediatek/kernel_modules/connectivity/wlan/adaptor/Android.mk
[mc]: https://github.com/oppo-source/android_kernel_modules_oppo_mt6983/blob/bbfd4ddeeb19364d81b71c13faf8feffa1a77dda/vendor/mediatek/kernel_modules/connectivity/wlan/adaptor/Makefile
[mb]: https://github.com/oppo-source/android_kernel_modules_oppo_mt6983/blob/bbfd4ddeeb19364d81b71c13faf8feffa1a77dda/vendor/mediatek/kernel_modules/connectivity/bt/mt66xx/Android.mk
[md]: https://github.com/oppo-source/android_kernel_modules_oppo_mt6983/blob/bbfd4ddeeb19364d81b71c13faf8feffa1a77dda/vendor/mediatek/kernel_modules/connectivity/bt/mt66xx/btif/Android.mk
[me]: https://github.com/oppo-source/android_kernel_modules_oppo_mt6983/blob/bbfd4ddeeb19364d81b71c13faf8feffa1a77dda/vendor/mediatek/kernel_modules/connectivity/bt/mt66xx/btif/btmtk_btif_main.c
[oh]: https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/include/net/cfg80211.h
[os]: https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/net/wireless/scan.c
[om]: https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/net/wireless/mlme.c

[dep]: https://github.com/kmod-project/kmod/blob/v34/tools/depmod.c#L2082-L2154
