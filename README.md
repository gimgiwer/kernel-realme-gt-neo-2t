# NeoCore kernel for Realme GT Neo 2T (RMX3357 / MT6893)

[🇺🇸 English](README.md) | [🇷🇺 Русский](README-ru.md) | [🇨🇳 中文](README-zh.md) | [🇮🇩 Bahasa Indonesia](README-id.md)

Linux 4.19.191 kernel for **Realme GT Neo 2T** (`RMX3357` / `RE5469`) on **MediaTek Dimensity 1200 5G** (`MT6893`), targeting stock firmware `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / Android 13). Current release: `v2026.12.23`. It includes KernelSU-Next v3.5.0, BakaSU, and SuSFS v1.5.5 in SELinux Enforcing mode, plus native container support for Droidspaces, LXC, Docker, and Podman without extra VINTF modules.

> **Branch: `coloros-17` (experimental port)**
> This branch tracks the **ColorOS 17 / Android 17** port on top of `main` (`v2026.12.23`). Published `releases/latest` builds come from `main`, not this branch.
>
> Key differences from `main`:
> - ColorOS 17 kernel backports: BPF map/helper/ringbuf/batch-read and BTF updates, `5.10.246` `uname` compatibility, binder oneway spam ABI, `CONFIG_BLK_CGROUP=y`, and ColorOS vendor ABI compatibility. Common `close_range`, DAMON, and async slab reclaim fixes are kept in `main`.
> - Built-in MT6893 connectivity drivers (`CONFIG_WLAN_DRV_BUILD_IN=y`, `CONFIG_MODULE_FORCE_LOAD=y`) instead of loading stock Wi-Fi/BT/GPS/FM `.ko` modules (all 97 `X` peer collisions reported by stock `gate.py` are these built-in symbols; 515/515 required exports still match).
> - ColorOS-specific sensor notifier prototype patch (`0004-vendor-sensor-notifier-prototype.patch`). The common `ams643ye01` panel warm `ON->DOZE` fast path is kept in `main`.
> - Release profile keeps `# CONFIG_DYNAMIC_DEBUG is not set` and uses the MT6893 `__dynamic_pr_debug` stub (`0x44b1d426`) in `kernel/printk/printk.c`; `kernel/module.c` enforces strict `CONFIG_MODVERSIONS` CRC checks.
> - Build checks include `check_coloros17_uapi.c`, `__dynamic_pr_debug` CRC verification, and `board_gate.py`. Additional offline verifiers (`verify_cgroups419.py`, `verify_vendor419.py`) live under `scripts/ci/rmx3357_stock/`. Note that `verify_vendor419.py` targets the older non-built-in 9/10-module layout and `super.img` must be raw (not sparse) for `lpdump`.

[Report a bug](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_en.yml) · [Download collect.py](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/raw/refs/heads/main/diagnostics/collect.py)

### Contents

- [Release artifacts](#release-artifacts)
- [Quick start and rollback](#quick-start-and-rollback)
- [Root and hiding (KernelSU-Next, BakaSU, SuSFS 1.5.5)](#root-and-hiding-kernelsu-next-bakasu-susfs-155)
- [Power profiles, scheduler, and thermals](#power-profiles-scheduler-and-thermals)
- [Networking, storage, audio, and peripherals](#networking-storage-audio-and-peripherals)
- [Bug reports and diagnostics](#bug-reports-and-diagnostics)
- [System requirements](#system-requirements)
- [Building from source](#building-from-source)
- [Sources](#sources)
- [Licensing](#licensing)

### Release artifacts

| File | Description |
| :--- | :--- |
| `boot-rmx3357-neocore-dev-permissive.img` | Development kernel with SELinux Permissive for debugging only. |
| `boot-rmx3357-neocore-dev.img` | Development kernel with SELinux Enforcing. |
| `boot-rmx3357-neocore.img` | 32 MiB fastboot boot image for stock ColorOS / realme UI in SELinux Enforcing mode (`phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`). |
| `boot-rmx3357-stock-500.img` | Stock `RMX3357_13.1.0.500(CN01)` rollback boot image. |
| `Image-dev.gz` | Compressed development kernel. |
| `Image.gz` | Standalone compressed ARM64 kernel image for AnyKernel3 installers or manual repacking. |
| `rmx3357-neocore-companion-dev.zip` | Companion for both development images. Update manually with the matching kernel. |
| `rmx3357-neocore-companion.zip` | KernelSU-Next / Magisk companion module (`service.sh`, `power_sync.sh`, `system.prop`, `/system/bin/neocore-modprobe`, and stripped `.ko` modules). |
| `rmx3357-neocore-modules-dev.tar.gz` | Loadable modules for the development kernel. |
| `rmx3357-neocore-modules.tar.gz` | Stripped loadable `=m` kernel modules and `depmod` index under `lib/modules/<krel>/`. |
| `update.json` | Companion OTA manifest published with each release. |
| `SHA256SUMS.txt` | SHA-256 checksums for all release files. |

Use the kernel and companion from the same release and profile. Local builds default to the development profile. To build the release profile locally, set `NEOCORE_BUILD_PROFILE=release` and use a separate `OUT_DIR`.

### Quick start and rollback

Unlock the bootloader and back up your stock `boot.img` before flashing.

1. Reboot to the bootloader and verify fastboot access:
   ```bash
   adb reboot bootloader
   fastboot devices
   ```
2. Flash the NeoCore boot image matching your ROM:
   ```bash
   # Stock ColorOS / realme UI (SELinux Enforcing)
   fastboot flash boot boot-rmx3357-neocore.img

   # Custom ROM bring-up / testing (SELinux Permissive)
   fastboot flash boot boot-rmx3357-neocore-dev-permissive.img
   ```
   `phx_rus_conf.main_on=0` disables the Phoenix boot watchdog directly, so stock firmware boots in SELinux Enforcing mode without watchdog panics.
3. Reboot and install root tools:
   ```bash
   fastboot reboot
   ```
   Install [KernelSU-Next Manager APK (v3.5.0)](https://github.com/KernelSU-Next/KernelSU-Next/releases), flash `rmx3357-neocore-companion.zip` inside the manager (module documentation in [`userspace/README.md`](userspace/README.md)), and reboot once more.
4. Hardware safe mode — if a module causes a bootloop, press **Volume Down** (`KEY_VOLUMEDOWN`) three times during startup. The input driver (`drivers/input/input.c` → `ksu_handle_input_handle_event()` in `KernelSU-Next/kernel/runtime/ksud_integration.c`) intercepts the sequence and disables module loading for that boot.
5. Rollback to stock:
   ```bash
   adb reboot bootloader
   fastboot flash boot boot-rmx3357-stock-500.img
   fastboot reboot
   ```

### Root and hiding (KernelSU-Next, BakaSU, SuSFS 1.5.5)

KernelSU-Next v3.5.0 (UAPI 7, fallback build `33808`) lives in `KernelSU-Next/kernel/` with manual VFS hooks (`CONFIG_KSU_MANUAL_HOOK=y`), so it does not rely on runtime kprobes for core root hooks. Root grants use scoped `[ksu_driver_su]` descriptors, `KSU_IOCTL_LOOKUP_SYMBOLS`, `EVENT_SERVICES`, and `KSU_IOCTL_SET_INIT_PGRP` to migrate `ksud` and root sessions into the `init` process group away from Android `killProcessGroup`. Manager verification (`apk_sign.c`, `throne_tracker.c`) checks the APK v2 signature (`KSU_NEXT_MANAGER_HASH`) without pinning a package name and scans both `base.apk` and `KernelSU.apk`. `CHANGE_SPOOF_UNAME` in `supercall.c` updates `utsname()` under `spoof_uname_lock` and `uts_sem`. Kernel cmdline locks (`kernelsu.force_feature=kernel_umount:1`), `kernelsu.block_modules`, ADB-only `su`, and `adb_root` (restricted to `init_user_ns`, root/init credentials, and `/apex/com.android.adbd/bin/adbd`) are supported.

BakaSU (`selinux_hide.c`, `patch_memory.c`, `lsm_hooks.c`) resolves unexported Linux 4.19 symbols at boot and patches LSM hook pointers in kernel memory without needing exported `security_hook_heads`. It hides SELinux status and custom policy rules via RCU-protected `fake_state.ss` while keeping enforcing checks active for unprivileged apps.

SuSFS 1.5.5 (`fs/susfs.c`) handles VFS cloaking for processes flagged with `TASK_STRUCT_NON_ROOT_USER_APP_PROC`. It keeps standard Linux VFS paths and POSIX file locks intact instead of using inline path-redirection hacks that break SQLite WAL databases.

Dentry and directory hiding relies on `__d_lookup_rcu()` in `fs/dcache.c`, which skips `INODE_STATE_SUS_PATH` inodes inside RCU critical sections, and `susfs_sus_ino_for_filldir64()` to filter directory entries. Mounts with `DEFAULT_SUS_MNT_ID` (`susfs_mnt_alloc_id`) are omitted from `/proc/mounts`, `/proc/mountinfo`, `/proc/mountstats`, and `/proc/[pid]/fdinfo/`. In `fs/statfs.c`, `vfs_statfs()` walks `mnt_parent` past hidden mounts using `legitimize_mnt()` under `rcu_read_lock()`.

Metadata, maps, and procfs cloaking use RCU-protected `sus_path`, `sus_kstat`, and `open_redirect` hash tables; `/proc/[pid]/maps` `dev`/`ino` spoofing via `susfs_sus_ino_for_show_map_vma()`; `kallsyms` filtering (`CONFIG_KSU_SUSFS_HIDE_KSU_SUSFS_SYMBOLS=y`, strips `ksu_`, `susfs_`, and `ksud`); `susfs_spoof_uname()` (`sys_newuname` gated by the `susfs_uname_spoof_active` static branch, under `susfs_uname_spin_lock`); and RCU-protected `cmdline`/`bootconfig` spoofing (`fs/proc/cmdline.c`).

For systemless module overlays and Zygisk, use [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) (`disable_umount = true`, since `kernelsu.force_feature=kernel_umount:1` and NeoZygisk already handle unmount) and [NeoZygisk](https://github.com/JingMatrix/NeoZygisk).

### Power profiles, scheduler, and thermals

On stock realme UI, MediaTek `schedutil` frequently boosts Cortex-A78 cores into 2.6–3.0 GHz during light UI work, which raises power draw and heat. NeoCore adds lockless per-cluster ceilings (`smp_load_acquire(&sched_power_profile)`) inside `get_next_freq()` in `kernel/sched/cpufreq_schedutil.c` and exposes four profiles via `/proc/sys/kernel/sched_power_profile` (and sysfs `power_profile`, queued asynchronously via `sched_profile_work` to avoid `attr_set->update_lock` re-entry deadlocks).

| ID | Profile | Little (CPUs 0–3) | Mid (CPUs 4–6) | Prime (CPU 7) | Rate limits (up / down L-M-P) | Notes |
| :---: | :--- | :---: | :---: | :---: | :---: | :--- |
| `0` | Super Power Saving | 1.625 GHz @ 906.25 mV | Offline via PPM (1.855 GHz @ 893.75 mV cap) | 1.998 GHz @ 875 mV | 1000-2000-3000 µs / 15-10-10 ms | Mid cluster gated via `mt_ppm_forcelimit_cpu_core`; 10% GPU margin (`10`/`100`); 180 Hz touch. |
| `1` | Power Saving | 1.625 GHz @ 906.25 mV | 1.985 GHz @ 918.75 mV | 2.141 GHz @ 900 mV | 1000-2000-2500 µs / 15-10-10 ms | All 8 cores online; 10% GPU margin (`10`/`100`); 360 Hz touch. |
| `2` | Balanced *(default)* | 1.800 GHz @ 950 mV | 2.354 GHz @ 1000 mV | 2.713 GHz @ 1000 mV | 500-1500-2000 µs / 15-12-12 ms | Daily default; 15% GPU margin (`15`/`150`); 360 Hz touch. |
| `3` | GT Mode | 2.000 GHz (uncapped) | 2.600 GHz (uncapped) | 3.000 GHz (uncapped) | 250-250-250 µs / 30-30-30 ms | No cluster caps (`0` in table); 15% GPU margin (`15`/`150`); 360 Hz touch. |

Manual profile switching from a root shell:
```bash
cat /proc/sys/kernel/sched_power_profile
su -c sysctl -w kernel.sched_power_profile=2
```

#### Touch boost, harmonic timer, and brownout controls

`drivers/input/input.c` fires a 35 ms EAS boost on `EV_ABS` (`BTN_TOUCH` or `INPUT_PROP_DIRECT`) events with a 60 ms `atomic_long_cmpxchg()` debounce and tracks ownership under `touch_boost_lock` so vendor ORMS boosts are not cleared prematurely. Vendor touchpanel patch `0003-vendor-touchpanel-persist-360hz-on-resume.patch` stores `high_frame_value` under `ts->mutex` and reapplies it on resume (360 Hz in Profiles 1–3, 180 Hz in Profile 0), and `0009-vendor-touchpanel-preserve-high-frame-in-game-mode.patch` reapplies `high_frame_value` after game mode writes while dumping FT3518 registers `0x88`/`0x8A`.

With `CONFIG_HZ=360`, the tick interval is $1000 / 360 \approx 2.777\text{ ms}$, which divides cleanly into 120 Hz frames (8.333 ms, 3 ticks) and 60 Hz frames (16.666 ms, 6 ticks). `kernel/sched/rt.c` sets `sysctl_sched_rr_timeslice = (MSEC_PER_SEC * RR_TIMESLICE) / HZ` (100 ms at 360 Hz).

PMIC MT6359/MT6359P DLPT (`pmic_throttling_dlpt.c`) triggers at `bat_percent_limit=15` to guard against voltage droop below 3.4 V and exits at ≥ 18%, on charger attach, or when `bat_percent_limit` is set to `0` (`bat_percent_notify_spinlock` prevents missed `LEVEL_0` wakeups). `mtk_ppm_policy_pwr_thro.c` tracks `bat_per`, `bat_oc`, and `low_bat` budgets separately and applies the lowest non-zero active budget instead of stalling at 600 mW. Vendor charger patches (`0001`, `0002`, `0005`) report dual-cell 4500 mAh (`4500000` µAh) via `POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN` (bounded to 100–20000 mAh with 4500 mAh fallback), expose real FCC (`charge_counter`) and `cycle_count`, and enable `smart_chg_soh_support`.

In userspace, `power_sync.sh` binds ColorOS power tiles to `sched_power_profile` via Toybox `inotifyd` (`:cy` event filter) and isolates Bluetooth audio threads, MediaTek BT HAL, and dynamically resolved BTIF/BTCVSD IRQs on Little cores 0–3. `service.sh` stops MediaTek/ColorOS debuggers while keeping `oiface` active. See [`userspace/README.md`](userspace/README.md).

### Networking, storage, audio, and peripherals

#### USB CDC NCM and network stack

RNDIS is disabled (`CONFIG_USB_CONFIGFS_RNDIS=n`) in favor of CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`), aliased to `rndis` in `f_ncm.c` so stock `init.rc` scripts work unmodified. `u_ether.c` frees `req->context` or `req->buf` on disconnect when `dev->port_usb` is NULL; `f_ncm.c` clears `ncm->netdev` with `WRITE_ONCE` and cancels `task_timer` safely across `ncm_disable()`, `ncm_set_alt()`, and `ncm_unbind()`.

Default TCP congestion control is `cubic` (`CONFIG_TCP_CONG_BBR=y` and `CONFIG_TCP_CONG_WESTWOOD=y` also built in) over `fq_codel` (`CONFIG_NET_SCH_FQ=y` and `CONFIG_NET_SCH_CAKE=y` available). The kernel builds in `CONFIG_WIREGUARD=y`, `CONFIG_NETFILTER_XT_TARGET_TPROXY=y`, `TTL`/`HL` mangle targets, and `nf_tables` with flow offload and extended expressions (`CONFIG_NF_TABLES=y`, `CONFIG_NFT_NAT=y`, `CONFIG_NFT_MASQ=y`, `CONFIG_NFT_TPROXY=y`, `CONFIG_NFT_DUP_IPV4=y`, `CONFIG_NFT_DUP_IPV6=y`, `CONFIG_NFT_DUP_NETDEV=y`, `CONFIG_NFT_FWD_NETDEV=y`, `CONFIG_NFT_OSF=y`, `CONFIG_NFT_TUNNEL=y`, `CONFIG_NF_FLOW_TABLE=y`, `CONFIG_NFT_FLOW_OFFLOAD=y`). SMB3/CIFS (`CONFIG_CIFS=y`) is enabled; `CONFIG_NFS_FS` stays off for Android 13 VINTF compatibility.

```bash
# Example: pin outbound TTL/HL to 64 or mount an SMB3 share
su -c iptables -t mangle -A POSTROUTING -j TTL --ttl-set 64
su -c ip6tables -t mangle -A POSTROUTING -j HL --hl-set 64
su -c mount -t cifs //192.168.1.100/Data /mnt/share -o username=user,password=pass,vers=3.0,iocharset=utf8
```

#### Containers, hardened UserNS, and storage

Namespace and cgroup options include `PID_NS`, `NET_NS`, `IPC_NS`, `UTS_NS`, `CGROUP_DEVICE`, `CGROUP_FREEZER`, `CGROUP_PIDS`, `CFS_BANDWIDTH`, `CGROUP_NET_CLASSID`, `VETH`, `BRIDGE`, `BRIDGE_NETFILTER`, `MACVLAN`, `NETFILTER_XT_MATCH_ADDRTYPE`, `SYSVIPC`, `IP6_NF_NAT`, `IP6_NF_TARGET_MASQUERADE`, `NETFILTER_XT_SET`, `NETFILTER_XT_TARGET_LOG`, `NETFILTER_XT_TARGET_CHECKSUM`, `AUTOFS_FS`, `FANOTIFY`, and `USER_NS`, with `CGRP_ROOT_NOPREFIX` prefixed symlinks in `kernel/cgroup/cgroup.c` for native Droidspaces, LXC, Docker, and Podman support (systemd ≤ 257). `CONFIG_SYSVIPC` and `CONFIG_IP6_NF_NAT` stay built in and active at runtime, while masked in `/proc/config.gz` (`kernel/Makefile`) to satisfy Android 13 VINTF (`target-level="5"`) without a userspace VINTF module. `create_user_ns()` and `unshare_userns()` in `kernel/user_namespace.c` require `CAP_SYS_ADMIN` in the current user namespace and return `-EPERM` to unprivileged callers. `CONFIG_IPVLAN`, `CONFIG_NET_L3_MASTER_DEV`, and `CONFIG_CGROUP_NET_PRIO` are kept off because enabling them shifts `net_device.dev_addr` away from the MediaTek KABI offset of 752 bytes, and `CONFIG_FHANDLE` stays off for VINTF.

UFS 3.1 on MT6893 runs single-queue (`use_blk_mq = false` in `drivers/scsi/ufs/ufshcd.c`) with the `noop` I/O scheduler (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`) and writeback throttling (`CONFIG_BLK_WBT=y`, `CONFIG_BLK_WBT_SQ=y`, `CONFIG_BLK_WBT_MQ=y`), paired with `service.sh` queue parameters (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`). Kernel VM defaults set `vm_swappiness=100` and `watermark_scale_factor=150`; `CONFIG_ZRAM_WRITEBACK` is disabled. Zram (`zcomp.c`) offers `lzo`, `lzo-rle` (with ARM64 64-bit fast paths), `lz4` (v1.10.0 backport), `lz4hc`, `lz4kd` (cleaned non-delta 4 KB core, `CONFIG_CRYPTO_LZ4KD=y`), and `zstd` (with null-base UB fixes), enforces full-page output on decompress, and ships a self-contained host ASan/UBSan harness at `tools/testing/neocore/zram_algos_test.c`.

#### Audio, USB peripherals, and loadable `.ko` modules

UAC1/UAC2 USB audio (`CONFIG_SND_USB_AUDIO=y`), UAC2 gadget (`CONFIG_USB_CONFIGFS_F_UAC2=y`), USB MIDI, and USB-UART serial drivers (CH341, CP210x, FTDI, PL2303) are built in. Out-of-tree `=m` modules are stripped, indexed with `depmod`, packaged in `rmx3357-neocore-modules.tar.gz`, and bundled into `rmx3357-neocore-companion.zip`. Load them with `su -c neocore-modprobe <module>`:

- USB Wi-Fi 802.11a/b/g/n adapters (`mac80211`, `ath9k_htc`, `carl9170`, `rt2800usb`, `rtl8187`, `rtl8xxxu`, `rndis_wlan`) with monitor mode and injection where supported by the chipset (Atheros AR9271, Ralink RT3070, Realtek RTL8187, etc.; built-in phone Wi-Fi 6 uses vendor `wlan_drv_gen4m`).
- SocketCAN (`can`, `can_raw`, `can_bcm`, `vcan`, `slcan`) for OBD-II / CAN interfaces.
- Realtek RTL2832U SDR (`dvb_usb_rtl28xxu`).
- ALSA loopback (`snd_aloop`), USB serial gadget (`g_serial`), USB cellular modems (`option`), Bluetooth HCI (`btusb`, `bt_6lowpan`, `hci_vhci`, `bnep`, `hidp`), `AF_ALG` crypto (`algif_aead`, `algif_hash`), and `null_blk`.

#### KABI invariants, eBPF, and diagnostics

`build_kernel.sh` checks `pahole` layout invariants (`net_device.dev_addr == 752`, `task_struct.thread == 3168`, `vfsmount == 64`, `sk_buff == 248`, `tcp_sock == 2248`, `inet_connection_sock == 1440`) and strong `T oplus_touch_set_high_frame_rate` linkage. `kernel/module.c` sets `TAINT_FORCED_MODULE` on CRC mismatches for closed vendor blobs, `wmt_build_in_adapter.c` exports `conn_dbg_add_log` for `wlan_drv_gen4m`, and `security/selinux/include/objsec.h` guards `selinux_inode()`/`selinux_cred()` against NULL pointers. The kernel includes AArch64 BPF JIT (`CONFIG_BPF_JIT_ALWAYS_ON=y`; `kernel.unprivileged_bpf_disabled` is left at the kernel default so ColorOS App Freeze can open pinned BPF maps from `system_server`), `kprobes`/`uprobes`, `CONFIG_PSTORE_RAM=y` (Ramoops via MediaTek `mboot_params`), `CONFIG_PRINTK_TIME=y`, and `CONFIG_DYNAMIC_DEBUG=y` (kept enabled in both `release` and `development` profiles because prebuilt vendor `.ko` modules import `__dynamic_pr_debug`). Serial and USB consoles (`CONFIG_USB_SERIAL_CONSOLE`, `CONFIG_U_SERIAL_CONSOLE`, `CONFIG_SERIAL_8250_CONSOLE`, `CONFIG_PRINTK_MTK_UART_CONSOLE`) are enabled in `development` builds and disabled in `release` (`arch/arm64/configs/release_rmx3357.config`).

### Bug reports and diagnostics

On a computer with Python 3.11+ and ADB, connect one phone and authorize USB debugging. Reproduce the issue, then run `python3 collect.py` from the download directory (on Windows, use `py -3 collect.py`). For Bluetooth audio issues, keep playback active. Review `report.json` inside the ZIP and attach it manually to the [bug report form](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_en.yml). The script needs no root and stores selected system fields and event counts; raw logs, device names, and addresses stay out of the ZIP. Missing values may indicate restricted access. Enter the exact ROM, kernel, and companion versions in the form.

### System requirements

- Device: Realme GT Neo 2T (`RMX3357` / `RE5469`), MediaTek Dimensity 1200 5G (`MT6893`)
- Firmware: `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / ColorOS 13.1, Android 13)
- Bootloader: unlocked

### Building from source

- Toolchain: AOSP Clang 12 (`clang-r416183b`), `ld.lld`, LLVM binutils (`llvm-ar`, `llvm-nm`, `llvm-objcopy`, `llvm-objdump`, `llvm-strip`), GNU binutils (`aarch64-linux-gnu-`, `arm-linux-gnueabi-`)
- Config: `arch/arm64/configs/stock.config` merged with `arch/arm64/configs/custom_rmx3357.config` via `scripts/kconfig/merge_config.sh -m`
- Dependencies: `bc`, `bison`, `flex`, `libssl-dev`, `pahole`, `zip`, `kmod`, `binutils-aarch64-linux-gnu`, `binutils-arm-linux-gnueabi`, `libelf-dev`, `ccache` (optional)

```bash
# Clone kernel and pinned vendor tree side by side
git clone --recursive <this-repo-url> kernel-4.19
git clone https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source vendor_repo
git -C vendor_repo checkout d345e9bed403a56e954104f08407605e82b2181e
mv vendor_repo/vendor ./vendor && rm -rf vendor_repo
ln -sfn "$PWD/kernel-4.19/drivers" ./drivers

# Run build and packaging
cd kernel-4.19
export CLANG_PATH=/path/to/clang-r416183b/bin
./scripts/build/build_kernel.sh
```

`scripts/build/build_kernel.sh` (symlinked at `tools/build_kernel.sh`) verifies the SHA-256 digests of `scripts/build/boot-rmx3357-stock-500.img` and `scripts/build/magiskboot`, applies the vendor patches, and merges `stock.config` with `custom_rmx3357.config`. Release builds also apply and verify `release_rmx3357.config`. The script builds `Image.gz` and the modules, checks KABI and touchpanel linkage, packs the modules tarball, and writes the boot images and `SHA256SUMS.txt` to `OUT_DIR`.

GitHub Actions (`.github/workflows/ci.yml`) runs `detect-changes`, `python-tests` (stock gate, companion scripts, and `diagnostics/test_collect.py`), `build-kernel` for both `release` and `development` profiles with `scripts/ci/rmx3357_stock/gate.py` export and packaging verification on every build, `build-companion` (`bash -n` and `shellcheck -s sh` checks plus bundling `rmx3357-neocore-modules.tar.gz` into `rmx3357-neocore-companion.zip`), and `publish` on `v*` tags.

### Sources

Realme labels the public kernel base OS 13.0.0. NeoCore adapts that base to `RMX3357_13.1.0.500(CN01)` (F.28). The link below is not the matching source release for the factory F.28 kernel or its shipped `fpsgo.ko`. The F.28 binary declares `license=Proprietary`.

- [Realme Open Source Kernel Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source)
- [Realme Open Source Vendor Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source)
- [KernelSU-Next](https://github.com/KernelSU-Next/KernelSU-Next)
- [BakaSU](https://github.com/Baka-SU/BakaSU)
- [SuSFS](https://gitlab.com/simonpunk/susfs4ksu)
- [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount)
- [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)

### Licensing

Licensed under the GNU General Public License v3.0 or later. Alternative or commercial licensing terms are available upon request for portions owned by the project author. Please contact [gimgiwer](https://github.com/gimgiwer).

Original standalone NeoCore code owned by gimgiwer, regardless of language, and separable original kernel contributions where gimgiwer holds all rights are covered by [LICENSE](LICENSE) (`GPL-3.0-or-later`). The Linux kernel as a whole, including integrated changes, remains under [GPL-2.0-only with the Linux syscall exception](COPYING). KernelSU Next uses [GPLv3](KernelSU-Next/LICENSE) at the project level and [GPLv2](KernelSU-Next/kernel/LICENSE) for its kernel code. Specific file licenses and third-party notices remain in effect. Contribution terms are in [CONTRIBUTING.md](CONTRIBUTING.md).

Under GPL-3.0-or-later sections 7(c) and 7(e), the names `NeoCore` and `NeoCore Companion`, official release artifact names (`boot-rmx3357-neocore*.img`, `rmx3357-neocore-*.zip`, `rmx3357-neocore-*.tar.gz`), and the companion module ID (`rmx3357_neocore_companion`) are reserved for official builds from this repository. Modified builds and forks must use a distinct project name, artifact filenames, module ID, and `updateJson` URL; factual attribution such as "based on NeoCore" is permitted.
