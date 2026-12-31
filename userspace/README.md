# Realme GT Neo 2T (RMX3357) companion module

[🇺🇸 English](README.md) | [🇷🇺 Русский](README-ru.md) | [🇨🇳 中文](README-zh.md) | [🇮🇩 Bahasa Indonesia](README-id.md)

Userspace companion module (`rmx3357-neocore-companion.zip`) for KernelSU-Next and Magisk on `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / Android 13). Version: `v2026.12.23`.

### Directory layout

```text
userspace/
├── README.md
└── module/
    ├── META-INF/com/google/android/
    │   ├── update-binary             # Staged installer and SELinux labeling
    │   └── updater-script
    ├── module.prop                   # Module metadata and updateJson URL
    ├── update.json                   # Temporary legacy feed for v2026.11.04 migration
    ├── system.prop                   # Pre-Zygote ART Dalvik VM heap properties
    ├── service.sh                    # Post-boot one-shot system setup
    ├── power_sync.sh                 # inotifyd power profile and BT affinity daemon
    └── system/bin/neocore-modprobe   # modprobe wrapper for bundled .ko modules
```

Release zips produced by CI also bundle stripped kernel modules (`=m`) and `depmod` metadata under `modules/lib/modules/<krel>/`. CI generates `update.json` and publishes it as a GitHub Release asset (`releases/latest/download/update.json`). Use the same version and an increasing Unix timestamp as `versionCode` in `module.prop`.

### Installer (`update-binary`)

`update-binary` checks the required files and sets permissions in a staging directory on the same filesystem as the installed module. It keeps a backup until the new module is in place, then relabels the module and removes the old service scripts.

### Pre-Zygote ART properties (`system.prop`)

`system.prop` sets Dalvik VM bounds via `resetprop` before `zygote64` starts:

```ini
dalvik.vm.heapstartsize=12m
dalvik.vm.heapgrowthlimit=512m
dalvik.vm.heapsize=768m
dalvik.vm.heaptargetutilization=0.70
dalvik.vm.heapminfree=12m
dalvik.vm.heapmaxfree=48m
dalvik.vm.dex2oat64.enabled=true
```

### Post-boot service (`service.sh`)

If the embedded daemon `/system_ext/bin/neocore-power-sync` is executable and `service neocore_power_sync ` is declared in `/system_ext/etc/init/init.rmx3357_defaults.rc`, `service.sh` exits immediately and lets the embedded daemon own boot tuning and profile sync. Otherwise, `service.sh` waits for `sys.boot_completed=1` plus 5 seconds, seeds GED margins if Balanced/GT is active, starts `power_sync.sh --boot-ready` in the background, runs one-shot system configuration, and invokes `power_sync.sh --sync-bt`:

- Stops MediaTek and ColorOS loggers (`emdlogger`, `connsyslogger`, `mobile_log_d`, `bt_dump`, `wifi_dump`, `lbs_dbg`, `netdiag`, `common_dcs`, `criticallog`, `phoenix_log_manager`, `aee_aed*`), disables `persist.vendor.aee.log.status`, and silences `/proc/net/wlan/dbgLevel` (`0xff:0x00`). Keeps `oiface` running for game frame pacing and GPU DVFS.
- Enables VFS link protections (`protected_symlinks=1`, `protected_hardlinks=1`, `protected_fifos=2`, `protected_regular=2`) and sets `/proc/config.gz` to `root:system` with mode `0440`.
- Sets `/dev/cpuset/restricted/cpus` (`0-3`), `/dev/cpuset/foreground/cpus` (`0-7`), `sched_boost=0`, `sched_migration_cost_ns=200000`, `timer_migration=1`, and GED GPU nodes (`gx_force_cpu_boost=0`, `boost_amp=1`). Before each fallback write (`dvfs_margin_value=15`, `gx_fb_dvfs_margin=150`), the service checks whether the profile reads as Balanced or GT, or the node is absent. A power-saving profile skips that write. Android init can still change the profile between a check and its write.
- Reapplies UFS `/sys/block/sd*/queue` settings (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`), VM sysctls (`swappiness=100`, `watermark_scale_factor=150`, `vfs_cache_pressure=100`), and TCP settings (`tcp_congestion_control=cubic`, `tcp_ecn=2`, `tcp_slow_start_after_idle=0`, `tcp_autocorking=0`, `tcp_fastopen=3`). The default `noop` I/O scheduler is built into the kernel (`CONFIG_DEFAULT_IOSCHED="noop"`).

### Power and Bluetooth affinity daemon (`power_sync.sh`)

If `/system_ext/bin/neocore-power-sync` is executable, `power_sync.sh` exits when `service neocore_power_sync ` is present in `/system_ext/etc/init/init.rmx3357_defaults.rc` (except for `--sync-bt`) or executes `/system_ext/bin/neocore-power-sync "$@"`. In shell fallback mode, `power_sync.sh` watches `/data/system/users/0` (`settings_system.xml`, `settings_global.xml`) and `/data/misc/bluetooth` (`cached_hci*`, `*bt*`, `*blue*`) through Toybox `inotifyd` with `:cy` (`close_write` / `moved_to`) masks. Using `:cy` stops read-loop re-triggers when querying Android `settings`. If `inotifyd` is unavailable, the script performs a one-shot sync and exits; if watched directories are missing or `inotifyd` exits faster than 10 seconds, it sleeps 2, 4, 8, 16, and 32 seconds between retries and stops on the 6th consecutive fast failure.

Debounce timestamps and cached profile state live in `/dev/.power_sync_last` and `/dev/.power_sync_deferred` instead of `/dev/cpuset`, where cgroupfs forbids arbitrary regular files. The kernel applies the PPM limits when the profile changes.

| ColorOS setting | Kernel profile | PPM core limit (`forcelimit_cpu_core`) | GED GPU margin (`hal` / `gx_fb`) |
| :--- | :---: | :--- | :---: |
| `gt_mode_state_setting=1` | `3` (GT Mode) | `-1 -1 -1 -1 -1 -1` | `15` / `150` |
| `super_powersave_mode_state=1` | `0` (Super Power Saving) | `-1 -1 0 0 -1 -1` (Mid offline) | `10` / `100` |
| `low_power=1` | `1` (Power Saving) | `-1 -1 -1 -1 -1 -1` | `10` / `100` |
| Default | `2` (Balanced) | `-1 -1 -1 -1 -1 -1` | `15` / `150` |

When invoked with `--sync-bt` or triggered by Bluetooth state updates, `power_sync.sh` moves `com.android.bluetooth` audio threads (`bt_a2dp_source_*`, `bt_stack_manage*`, `bta_media_*`, `BluetoothA2dp*`), `android.hardware.bluetooth@1.1-service-mediatek`, health/power/thermal HALs, and `mtkfusionrild` to `/dev/cpuset/system-background` and pins worker threads to cores `0-3` (`taskset -p 0f`). It reads `/proc/interrupts` dynamically to bind Bluetooth IRQs to single Little cores:

- `mtk btif tx dma irq` -> `01` (Core 0)
- `mtk btif rx dma irq` -> `02` (Core 1)
- `BTIF_WAKEUP_IRQ` -> `04` (Core 2)
- `mtk btif irq` and `BTCVSD_ISR_Handle` -> `08` (Core 3)

### Loadable module wrapper (`neocore-modprobe`)

`/system/bin/neocore-modprobe` looks for a readable, nonempty `modules.dep` file only in `/data/adb/modules/rmx3357_neocore_companion/modules/lib/modules/$(uname -r)`. The release must match exactly, including any trailing `+`. The wrapper rejects symlinks for the release directory and the index. It passes the release directory to Toybox and the module tree root to BusyBox.

```bash
su -c neocore-modprobe ath9k_htc
su -c neocore-modprobe can_raw
su -c neocore-modprobe dvb_usb_rtl28xxu
su -c neocore-modprobe snd_aloop
su -c neocore-modprobe g_serial
su -c neocore-modprobe algif_aead
```

### Installation

Flash `rmx3357-neocore-companion.zip` in KernelSU-Next Manager or Magisk and reboot.

> **ColorOS 17 F20:** This module is **optional** on F20 and only needed if you load extra `=m` USB `.ko` drivers (`ath9k_htc`, `can_raw`, `dvb_usb_rtl28xxu`, `snd_aloop`, `g_serial`, `algif_aead`, etc.) with `neocore-modprobe`:
> - `service.sh` and `power_sync.sh` exit immediately and delegate boot tuning, logger cleanup, UFS/TCP/VM settings, Bluetooth affinity, and power-profile sync to the ROM's built-in `/system_ext/bin/neocore-power-sync` daemon (`init.rmx3357_defaults.rc`).
> - `system.prop` is also superseded on F20: `dalvik.vm.dex2oat64.enabled=true`, `dalvik.vm.dex2oat-Xms=64m`, `dalvik.vm.dex2oat-Xmx=512m` (preventing 32-bit `dex2oat` OOM while keeping the `low_4gb` RegionSpace invariant), `heapstartsize=12m`, `heapminfree=12m`, `heapmaxfree=48m`, and `heaptargetutilization=0.70` are already active natively.
> - F20 intentionally uses `dalvik.vm.heapgrowthlimit=384m` and `dalvik.vm.heapsize=512m` (matching `vendor.oplus.dalvik.vm.*`) for RAM/LMK balance across 8 GB and 12 GB variants and shorter GC pauses; the companion's `512m`/`768m` overrides are meant for stock 12 GB realme UI 4.0 and are not needed on F20.
