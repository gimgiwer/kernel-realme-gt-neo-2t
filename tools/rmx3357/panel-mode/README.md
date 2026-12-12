# RMX3357 display-mode compatibility proof (host only)

This is **public GPL-source-based compatibility work**, not a clean-room implementation. There is no panel driver, no probing of hardware, no display or power command payload, no generated timing, and no claim that an image will boot. The model uses the source snapshots listed below, not closed binaries. It tests a proposed host precondition, not the C ABI, kernel build or actual display output.

## What this checks

* Verify the exact source SHA-256 digests and inspect the integer-returning callback declarations for connector-aware get_modes, ext_param_set and mode_switch. It also checks for the reference driver's recovery call that passes source index 0. No kernel C is executed. The Python analogue models only profile selection, not the opaque switch stage or any electrical action.
* Extract both modes and their paired advertised extension rates from Realme's PVT source, retaining all listed geometry, pixel clock and skew. The model reports both modes added; the original function adds two and returns one. Match the complete source tuple, **not** screen dimensions, list position or a near frequency. Reject duplicates, incomplete lists, incorrect indices and foreign modes.
* Preserve the nominal 60/120 distinction after list reversal. Treat source index 0 as a separate precondition for recovery. A reversed list violates that precondition even if identity resolution still works. Reversal is a deliberate negative control, not a claim about a real connector's ordering. DRM normally prioritizes a preferred mode.
* Compute the 5.10 integer refresh for the pinned progressive modes only: round the positive ratio of clock in kHz times 1000 to horizontal total times vertical total to nearest, ties up, without a 4.19 override. With unchanged PVT clocks and totals, that gives **59 and 117**, inconsistent with the nominal 60/120 labels. These numbers are arithmetic results, not measured physical rates. A separate public 5.10 AMB670YF01 FHD pair returns 60/120 as a positive control; it is **not** a substitute for the PVT panel.
* A strict transition verdict requires exact agreement before accepting either pair. It is not a prediction that a platform always calls this check. In the reference code some callbacks only produce a log on failure. Never "fix" the observed mismatch by restamping the mode, changing clocks or silently treating unmatched modes as a default. Before any driver work, obtain authoritative PVT timing and adjustment evidence and independently verify the selected graph, power providers, DSC and ESD behavior.

## Self-contained checks

Run `python3 -B -m unittest -v test_contract` from this directory. Without source inputs,
six abstract arithmetic/identity checks run and ten integration checks are explicitly
skipped. A synthetic pass does **not** validate the Realme-to-OPPO comparison.
The fixtures have arbitrary units, are not hardware profiles and cannot be sent to a device.

## Reproduce with pinned public trees

Use Python 3.10+ and the public snapshots linked below. Only the six raw files in `PINS` are required, arranged as in their trees. Neither script downloads or builds anything. In this directory:

    export PANEL_STOCK=/path/to/realme-4.19
    export PANEL_TARGET=/path/to/oppo-5.10
    python3 -B -m unittest -v test_contract
    python3 -B mode_contract.py "$PANEL_STOCK" "$PANEL_TARGET"

Exit 1 is the expected incompatibility for this unmodified candidate; exit 2 indicates unknown inputs or a failed control, not evidence for compatibility. Exit 0 would only mean profile-pair equality. All 16 tests can pass when the candidate is correctly rejected. For five target files stored directly under `PANEL_TARGET`, set `PANEL_FLAT_TARGET=1` for the tests and add `--flat-target` to the CLI. This does not skip SHA-256 verification.

## Sources

- [Realme Android T, 89723cb: PVT modes](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source/blob/89723cb333ee7fa7835a2dde45353b496283b0e7/drivers/gpu/drm/panel/oplus20615_samsung_ams643ye01_pvt_1080p_dsi_cmd.c#L763-L945) and [mode enumeration](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source/blob/89723cb333ee7fa7835a2dde45353b496283b0e7/drivers/gpu/drm/panel/oplus20615_samsung_ams643ye01_pvt_1080p_dsi_cmd.c#L1775-L1810).
- [OPPO 5ae8ca9: connector contract](https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/include/drm/drm_panel.h#L108-L116), [MTK extension declarations](https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/drivers/gpu/drm/mediatek/mediatek_v2/mtk_panel_ext.h#L605-L613) and [recovery path](https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/drivers/gpu/drm/mediatek/mediatek_v2/mtk_dsi.c#L3059-L3072).
- [OPPO computed refresh](https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/drivers/gpu/drm/drm_modes.c#L758-L776), [mode sorting](https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/drivers/gpu/drm/drm_modes.c#L1280-L1328) and [independent positive-control profiles](https://github.com/oppo-source/android_kernel_5.10_oppo_mt6983/blob/5ae8ca94e5abba228fd212d2eda0f947e2b24f60/drivers/gpu/drm/panel/oplus21007_samsung_amb670yf01_qhd_dsi_cmd.c#L519-L560).
