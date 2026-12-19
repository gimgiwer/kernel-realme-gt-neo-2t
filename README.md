# NeoCore kernel for Realme GT Neo 2T (RMX3357 / MT6893)

[![Kernel Version](https://img.shields.io/badge/Linux-4.19.191-blue.svg)](https://kernel.org/)
[![Device](https://img.shields.io/badge/Device-Realme%20GT%20Neo%202T%20(RMX3357)-brightgreen.svg)](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source)
[![KernelSU-Next](https://img.shields.io/badge/KernelSU--Next-v3.4.2-success.svg)](https://github.com/KernelSU-Next/KernelSU-Next)
[![BakaSU](https://img.shields.io/badge/BakaSU-Integrated-orange.svg)](https://github.com/Baka-SU/BakaSU)
[![SuSFS](https://img.shields.io/badge/SuSFS-v1.5.5-blueviolet.svg)](https://gitlab.com/simonpunk/susfs4ksu)

[English](#english) | [Русский](#русский)

**Licensing.** Original standalone NeoCore code owned by gimgiwer, regardless of language, is licensed under the GNU General Public License v3.0 or later ([LICENSE](LICENSE)). Where gimgiwer owns all rights to a separable original contribution to the kernel, gimgiwer also offers that contribution separately under `GPL-3.0-or-later`. Alternative or commercial licensing terms are available upon request for portions owned by the project author. Please contact [gimgiwer](https://github.com/gimgiwer).

The Linux kernel as a whole, including integrated changes, remains under [GPL-2.0-only with the Linux syscall exception](COPYING). KernelSU Next uses [GPLv3](KernelSU-Next/LICENSE) at the project level and [GPLv2](KernelSU-Next/kernel/LICENSE) for its kernel code. Specific file licenses and third-party notices remain in effect.

**Лицензии.** Самостоятельный оригинальный код NeoCore, права на который принадлежат gimgiwer, независимо от языка программирования распространяется под лицензией GNU General Public License v3.0 или более поздней версии ([LICENSE](LICENSE)). Отделимые оригинальные части изменений ядра, все права на которые принадлежат gimgiwer, также доступны отдельно по `GPL-3.0-or-later`. Для частей, принадлежащих автору проекта, по запросу доступны альтернативные или коммерческие условия лицензирования — свяжитесь с [gimgiwer](https://github.com/gimgiwer).

Ядро Linux целиком, включая встроенные изменения, остаётся под [GPL-2.0-only с исключением для системных вызовов](COPYING). Для проекта KernelSU Next указана [GPLv3](KernelSU-Next/LICENSE), для его кода в ядре — [GPLv2](KernelSU-Next/kernel/LICENSE). Лицензии отдельных файлов и условия сторонних правообладателей сохраняют силу.

---

<a name="english"></a>
## English

Linux 4.19.191 kernel for **Realme GT Neo 2T** (`RMX3357` / `RE5469`) on **MediaTek Dimensity 1200 5G** (`MT6893`), targeting stock firmware **`RMX3357_13.1.0.500(CN01)`** (realme UI 4.0 / Android 13). Current release: **v2026.12.10**.

[Report a bug](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_en.yml) · [Download collect.py](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/raw/refs/heads/main/diagnostics/collect.py)

On a computer with Python 3.11+ and ADB, connect one phone and authorize USB debugging. Reproduce the issue, then run `python3 collect.py` from the download directory. On Windows use `py -3 collect.py`. For Bluetooth audio, keep playback active. Review `report.json` inside the ZIP and attach it manually. The script needs no root and stores selected system fields and event counts. Raw logs, device names and addresses stay out of the ZIP. Missing values may indicate restricted access. Enter the exact ROM, kernel and companion versions in the form.

### Contents

- [Release artifacts](#release-artifacts)
- [Quick start and rollback](#quick-start-and-rollback)
- [Root and hiding (KernelSU-Next, BakaSU, SuSFS 1.5.5)](#root-and-hiding-kernelsu-next-bakasu-susfs-155)
- [Power profiles, scheduler, and thermals](#power-profiles-scheduler-and-thermals)
- [Networking, storage, audio, and peripherals](#networking-storage-audio-and-peripherals)
- [System requirements](#system-requirements)
- [Building from source](#building-from-source)
- [Sources](#sources)

### Release artifacts

| File | Description |
| :--- | :--- |
| `boot-rmx3357-neocore.img` | 32 MiB fastboot boot image for stock ColorOS / realme UI in **SELinux Enforcing** mode (`phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`). |
| `boot-rmx3357-stock-500.img` | Stock `RMX3357_13.1.0.500(CN01)` rollback boot image. |
| `rmx3357-neocore-companion.zip` | KernelSU-Next / Magisk companion module (`service.sh`, `power_sync.sh`, `system.prop`, `/system/bin/neocore-modprobe`, and stripped `.ko` modules). |
| `rmx3357-neocore-modules.tar.gz` | Stripped loadable `=m` kernel modules and `depmod` index under `lib/modules/<krel>/`. |
| `Image.gz` | Standalone compressed ARM64 kernel image for AnyKernel3 installers or manual repacking. |
| `boot-rmx3357-neocore-dev.img` | Development kernel with SELinux Enforcing. |
| `boot-rmx3357-neocore-dev-permissive.img` | Development kernel with SELinux Permissive for debugging only. |
| `rmx3357-neocore-companion-dev.zip` | Companion for both development images. Update manually with the matching kernel. |
| `rmx3357-neocore-modules-dev.tar.gz` | Loadable modules for the development kernel. |
| `Image-dev.gz` | Compressed development kernel. |
| `SHA256SUMS.txt` | SHA-256 checksums for all ten files. |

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
   Install [KernelSU-Next Manager APK (v3.4.2)](https://github.com/KernelSU-Next/KernelSU-Next/releases), flash `rmx3357-neocore-companion.zip` inside the manager (module documentation in [`userspace/README.md`](userspace/README.md)), and reboot once more.
4. Hardware safe mode — if a module causes a bootloop, press **Volume Down** (`KEY_VOLUMEDOWN`) three times during startup. The input driver (`drivers/input/input.c`) intercepts the sequence and disables module loading for that boot.
5. Rollback to stock:
   ```bash
   adb reboot bootloader
   fastboot flash boot boot-rmx3357-stock-500.img
   fastboot reboot
   ```

### Root and hiding (KernelSU-Next, BakaSU, SuSFS 1.5.5)

KernelSU-Next v3.4.2 (UAPI 5, fallback build `33355`) lives in `KernelSU-Next/kernel/` with manual VFS hooks (`CONFIG_KSU_MANUAL_HOOK=y`), so it does not rely on runtime kprobes for core root hooks. Root grants use scoped `[ksu_driver_su]` descriptors, `KSU_IOCTL_LOOKUP_SYMBOLS`, `EVENT_SERVICES`, and `KSU_IOCTL_SET_INIT_PGRP` to migrate `ksud` and root sessions into the `init` process group away from Android `killProcessGroup`. Manager verification (`apk_sign.c`, `throne_tracker.c`) checks the APK v2 signature (`KSU_NEXT_MANAGER_HASH`) without pinning a package name and scans both `base.apk` and `KernelSU.apk`. `CHANGE_SPOOF_UNAME` in `supercall.c` updates `utsname()` under `spoof_uname_lock` and `uts_sem`. Kernel cmdline locks (`kernelsu.force_feature=kernel_umount:1`), `kernelsu.block_modules`, ADB-only `su`, and `adb_root` (restricted to `init_user_ns`, root/init credentials, and `/apex/com.android.adbd/bin/adbd`) are supported.

BakaSU (`selinux_hide.c`, `patch_memory.c`, `lsm_hooks.c`) resolves unexported Linux 4.19 symbols at boot and patches LSM hook pointers in kernel memory without needing exported `security_hook_heads`. It hides SELinux status and custom policy rules via RCU-protected `fake_state.ss` while keeping enforcing checks active for unprivileged apps.

SuSFS 1.5.5 (`fs/susfs.c`) handles VFS cloaking for processes flagged with `TASK_STRUCT_NON_ROOT_USER_APP_PROC`. It keeps standard Linux VFS paths and POSIX file locks intact instead of using inline path-redirection hacks that break SQLite WAL databases.

Dentry and directory hiding relies on `__d_lookup_rcu()` in `fs/dcache.c`, which skips `INODE_STATE_SUS_PATH` inodes inside RCU critical sections, and `susfs_sus_ino_for_filldir64()` to filter directory entries. Mounts with `DEFAULT_SUS_MNT_ID` (`susfs_mnt_alloc_id`) are omitted from `/proc/mounts`, `/proc/mountinfo`, `/proc/mountstats`, and `/proc/[pid]/fdinfo/`. In `fs/statfs.c`, `vfs_statfs()` walks `mnt_parent` past hidden mounts using `legitimize_mnt()` under `rcu_read_lock()`.

Metadata, maps, and procfs cloaking use RCU-protected `sus_path`, `sus_kstat`, and `open_redirect` hash tables; `/proc/[pid]/maps` `dev`/`ino` spoofing via `susfs_sus_ino_for_show_map_vma()`; `kallsyms` filtering (`CONFIG_KSU_SUSFS_HIDE_KSU_SUSFS_SYMBOLS=y`, strips `ksu_`, `susfs_`, and `ksud`); `susfs_spoof_uname()` (`sys_newuname` under `susfs_uname_spin_lock`); and RCU-protected `cmdline`/`bootconfig` spoofing (`fs/proc/cmdline.c`).

For systemless module overlays and Zygisk, use [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) (`disable_umount = true`) and [NeoZygisk](https://github.com/JingMatrix/NeoZygisk).

### Power profiles, scheduler, and thermals

On stock realme UI, MediaTek `schedutil` frequently boosts Cortex-A78 cores into 2.6–3.0 GHz during light UI work, which raises power draw and heat. NeoCore adds lockless per-cluster ceilings (`smp_load_acquire(&sched_power_profile)`) inside `get_next_freq()` in `kernel/sched/cpufreq_schedutil.c` and exposes four profiles via `/proc/sys/kernel/sched_power_profile` (and sysfs `power_profile`, queued asynchronously via `sched_profile_work` to avoid `attr_set->update_lock` re-entry deadlocks).

| ID | Profile | Little (CPUs 0–3) | Mid (CPUs 4–6) | Prime (CPU 7) | Rate limits (up / down L-M-P) | Notes |
| :---: | :--- | :---: | :---: | :---: | :---: | :--- |
| `0` | Super Power Saving | 1.625 GHz @ 906 mV | Offline via PPM (1.855 GHz @ 900 mV cap) | 1.998 GHz @ 875 mV | 1000 µs / 20-20-30 ms | Mid cluster gated via `mt_ppm_forcelimit_cpu_core`; 10% GPU margin (`10`/`100`); 180 Hz touch. |
| `1` | Power Saving | 1.625 GHz @ 906 mV | 1.985 GHz @ 950 mV | 2.141 GHz @ 900 mV | 1000 µs / 20-30-30 ms | All 8 cores online; 10% GPU margin (`10`/`100`); 360 Hz touch. |
| `2` | Balanced *(default)* | 1.800 GHz @ 950 mV | 2.354 GHz @ 1000 mV | 2.463 GHz @ 956 mV | 500 µs / 20-20-30 ms | Daily default; 15% GPU margin (`15`/`150`); 360 Hz touch. |
| `3` | GT Mode | 2.000 GHz (uncapped) | 2.600 GHz (uncapped) | 3.000 GHz (uncapped) | 250 µs / 30-30-30 ms | No cluster caps (`0` in table); 15% GPU margin (`15`/`150`); 360 Hz touch. |

Manual profile switching from a root shell:
```bash
cat /proc/sys/kernel/sched_power_profile
su -c sysctl -w kernel.sched_power_profile=2
```

#### Touch boost, harmonic timer, and brownout controls

`drivers/input/input.c` fires a 35 ms EAS boost on `EV_ABS` (`BTN_TOUCH` or `INPUT_PROP_DIRECT`) events with a 60 ms `atomic_long_cmpxchg()` debounce and tracks ownership under `touch_boost_lock` so vendor ORMS boosts are not cleared prematurely. Vendor touchpanel patch `0003-vendor-touchpanel-persist-360hz-on-resume.patch` stores `high_frame_value` under `ts->mutex` and reapplies it on resume (360 Hz in Profiles 1–3, 180 Hz in Profile 0).

With `CONFIG_HZ=360`, the tick interval is $1000 / 360 \approx 2.777\text{ ms}$, which divides cleanly into 120 Hz frames (8.333 ms, 3 ticks) and 60 Hz frames (16.666 ms, 6 ticks). `kernel/sched/rt.c` sets `sysctl_sched_rr_timeslice = (MSEC_PER_SEC * RR_TIMESLICE) / HZ` (100 ms at 360 Hz).

PMIC MT6359/MT6359P DLPT (`pmic_throttling_dlpt.c`) triggers at `bat_percent_limit=15` to guard against voltage droop below 3.4 V and exits above 18%, on charger attach, or when `bat_percent_limit` is set to `0` (`bat_percent_notify_spinlock` prevents missed `LEVEL_0` wakeups). `mtk_ppm_policy_pwr_thro.c` tracks `bat_per`, `bat_oc`, and `low_bat` budgets separately and applies the lowest non-zero active budget instead of stalling at 600 mW. Vendor charger patches (`0001`, `0002`) report dual-cell 4500 mAh (`4500000` µAh) via `POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN` (bounded to 100–20000 mAh with 4500 mAh fallback) and enable `smart_chg_soh_support`.

In userspace, `power_sync.sh` binds ColorOS power tiles to `sched_power_profile` via Toybox `inotifyd` (`:cy` event filter) and isolates Bluetooth audio threads, MediaTek BT HAL, and dynamically resolved BTIF/BTCVSD IRQs on Little cores 0–3. `service.sh` stops MediaTek/ColorOS debuggers while keeping `oiface` active. See [`userspace/README.md`](userspace/README.md).

### Networking, storage, audio, and peripherals

#### USB CDC NCM and network stack

RNDIS is disabled (`CONFIG_USB_CONFIGFS_RNDIS=n`) in favor of CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`), aliased to `rndis` in `f_ncm.c` so stock `init.rc` scripts work unmodified. `u_ether.c` frees `req->context` or `req->buf` on disconnect when `dev->port_usb` is NULL; `f_ncm.c` clears `ncm->netdev` with `WRITE_ONCE` and cancels `task_timer` safely across `ncm_disable()`, `ncm_set_alt()`, and `ncm_unbind()`.

Default TCP congestion control is `cubic` (`CONFIG_TCP_CONG_BBR=y` and `CONFIG_TCP_CONG_WESTWOOD=y` also built in) over `fq_codel` (`CONFIG_NET_SCH_FQ=y` and `CONFIG_NET_SCH_CAKE=y` available). The kernel builds in `CONFIG_WIREGUARD=y`, `CONFIG_NETFILTER_XT_TARGET_TPROXY=y`, `TTL`/`HL` mangle targets, and `nf_tables` with flow offload (`CONFIG_NF_TABLES=y`, `CONFIG_NFT_NAT=y`, `CONFIG_NFT_MASQ=y`, `CONFIG_NFT_TPROXY=y`, `CONFIG_NF_FLOW_TABLE=y`, `CONFIG_NFT_FLOW_OFFLOAD=y`). SMB3/CIFS (`CONFIG_CIFS=y`) is enabled; `CONFIG_NFS_FS` stays off for Android 13 VINTF compatibility.

```bash
# Example: pin outbound TTL/HL to 64 or mount an SMB3 share
su -c iptables -t mangle -A POSTROUTING -j TTL --ttl-set 64
su -c ip6tables -t mangle -A POSTROUTING -j HL --hl-set 64
su -c mount -t cifs //192.168.1.100/Data /mnt/share -o username=user,password=pass,vers=3.0,iocharset=utf8
```

#### Containers, hardened UserNS, and storage

Namespace and cgroup options include `PID_NS`, `NET_NS`, `IPC_NS`, `UTS_NS`, `CGROUP_DEVICE`, `CGROUP_FREEZER`, `CGROUP_PIDS`, `CFS_BANDWIDTH`, `VETH`, `BRIDGE`, `BRIDGE_NETFILTER`, `MACVLAN`, `NETFILTER_XT_MATCH_ADDRTYPE`, and `USER_NS`. `create_user_ns()` and `unshare_userns()` in `kernel/user_namespace.c` require `CAP_SYS_ADMIN` in the current user namespace and return `-EPERM` to unprivileged callers. `CONFIG_IPVLAN`, `CONFIG_NET_L3_MASTER_DEV`, and `CONFIG_CGROUP_NET_PRIO` are kept off because enabling them shifts `net_device.dev_addr` away from the MediaTek KABI offset of 752 bytes.

UFS 3.1 on MT6893 runs single-queue (`use_blk_mq = false` in `drivers/scsi/ufs/ufshcd.c`) with the `noop` I/O scheduler (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`) and writeback throttling (`CONFIG_BLK_WBT=y`, `CONFIG_BLK_WBT_SQ=y`, `CONFIG_BLK_WBT_MQ=y`), paired with `service.sh` queue parameters (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`). Kernel VM defaults set `vm_swappiness=100` and `watermark_scale_factor=150`; `CONFIG_ZRAM_WRITEBACK` is disabled.

#### Audio, USB peripherals, and loadable `.ko` modules

UAC1/UAC2 USB audio (`CONFIG_SND_USB_AUDIO=y`), UAC2 gadget (`CONFIG_USB_CONFIGFS_F_UAC2=y`), USB MIDI, and USB-UART serial drivers (CH341, CP210x, FTDI, PL2303) are built in. Out-of-tree `=m` modules are stripped, indexed with `depmod`, packaged in `rmx3357-neocore-modules.tar.gz`, and bundled into `rmx3357-neocore-companion.zip`. Load them with `su -c neocore-modprobe <module>`:

- USB Wi-Fi 802.11a/b/g/n adapters (`mac80211`, `ath9k_htc`, `carl9170`, `rt2800usb`, `rtl8187`, `rtl8xxxu`, `rndis_wlan`) with monitor mode and injection where supported by the chipset (Atheros AR9271, Ralink RT3070, Realtek RTL8187, etc.; built-in phone Wi-Fi 6 uses vendor `wlan_drv_gen4m`).
- SocketCAN (`can`, `can_raw`, `can_bcm`, `vcan`, `slcan`) for OBD-II / CAN interfaces.
- Realtek RTL2832U SDR (`dvb_usb_rtl28xxu`).
- ALSA loopback (`snd_aloop`), USB serial gadget (`g_serial`), USB cellular modems (`option`), Bluetooth HCI (`btusb`, `bt_6lowpan`, `hci_vhci`, `bnep`, `hidp`), `AF_ALG` crypto (`algif_aead`, `algif_hash`), and `null_blk`.

#### KABI invariants, eBPF, and diagnostics

`build_kernel.sh` checks `pahole` layout invariants (`net_device.dev_addr == 752`, `task_struct.thread == 3168`, `vfsmount == 64`, `sk_buff == 248`, `tcp_sock == 2248`, `inet_connection_sock == 1440`) and strong `T oplus_touch_set_high_frame_rate` linkage. `kernel/module.c` sets `TAINT_FORCED_MODULE` on CRC mismatches for closed vendor blobs, `wmt_build_in_adapter.c` exports `conn_dbg_add_log` for `wlan_drv_gen4m`, and `security/selinux/include/objsec.h` guards `selinux_inode()`/`selinux_cred()` against NULL pointers. The kernel includes AArch64 BPF JIT (`CONFIG_BPF_JIT_ALWAYS_ON=y`; `service.sh` sets `kernel.unprivileged_bpf_disabled=1`), `kprobes`/`uprobes`, `CONFIG_PSTORE_RAM=y` (Ramoops via MediaTek `mboot_params`), `CONFIG_DYNAMIC_DEBUG=y`, `CONFIG_PRINTK_TIME=y`, and `CONFIG_USB_SERIAL_CONSOLE=y`.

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

GitHub Actions (`.github/workflows/ci.yml`) runs `detect-changes`, `build-kernel`, `build-companion` (`bash -n` and `shellcheck -s sh` checks plus bundling `rmx3357-neocore-modules.tar.gz` into `rmx3357-neocore-companion.zip`), and `publish` on `v*` tags.

### Sources

Realme labels the public kernel base OS 13.0.0. NeoCore adapts that base to `RMX3357_13.1.0.500(CN01)` (F.28). The link below is not the matching source release for the factory F.28 kernel or its shipped `fpsgo.ko`. The F.28 binary declares `license=Proprietary`.

- [Realme Open Source Kernel Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source)
- [Realme Open Source Vendor Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source)
- [KernelSU-Next](https://github.com/KernelSU-Next/KernelSU-Next)
- [BakaSU](https://github.com/Baka-SU/BakaSU)
- [SuSFS](https://gitlab.com/simonpunk/susfs4ksu)
- [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount)
- [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)

---

<a name="русский"></a>
## Русский

Ядро Linux 4.19.191 для **Realme GT Neo 2T** (`RMX3357` / `RE5469`) на платформе **MediaTek Dimensity 1200 5G** (`MT6893`). Собрано под стоковую прошивку **`RMX3357_13.1.0.500(CN01)`** (realme UI 4.0 / Android 13). Версия: **v2026.12.10**.

[Сообщить об ошибке](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_ru.yml) · [Скачать collect.py](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/raw/refs/heads/main/diagnostics/collect.py)

Подключите один телефон к компьютеру с Python 3.11+ и ADB и разрешите отладку по USB. Воспроизведите проблему и в каталоге загрузки выполните `python3 collect.py`, в Windows — `py -3 collect.py`. При проблемах со звуком Bluetooth оставьте воспроизведение включённым. Проверьте `report.json` внутри ZIP и прикрепите архив вручную. Скрипт работает без root и сохраняет выбранные параметры системы и счётчики событий. Полные журналы, имена устройств и адреса в ZIP не попадают. Часть значений может быть недоступна. Точные версии прошивки, ядра и компаньона укажите в форме.

### Содержание

- [Файлы релиза](#файлы-релиза)
- [Быстрая установка и возврат на сток](#быстрая-установка-и-возврат-на-сток)
- [Root и сокрытие (KernelSU-Next, BakaSU, SuSFS 1.5.5)](#root-и-сокрытие-kernelsu-next-bakasu-susfs-155)
- [Профили питания, планировщик и термоконтроль](#профили-питания-планировщик-и-термоконтроль)
- [Сеть, накопитель, звук и периферия](#сеть-накопитель-звук-и-периферия)
- [Системные требования](#системные-требования)
- [Сборка из исходников](#сборка-из-исходников)
- [Источники](#источники)

### Файлы релиза

| Файл | Назначение |
| :--- | :--- |
| `boot-rmx3357-neocore.img` | Образ `boot` (32 МБ) для стоковой ColorOS / realme UI в режиме **SELinux Enforcing** (`phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`). |
| `boot-rmx3357-stock-500.img` | Стоковый образ `RMX3357_13.1.0.500(CN01)` для отката. |
| `rmx3357-neocore-companion.zip` | Модуль-компаньон для KernelSU-Next / Magisk (`service.sh`, `power_sync.sh`, `system.prop`, `/system/bin/neocore-modprobe` и дерево модулей `.ko`). |
| `rmx3357-neocore-modules.tar.gz` | Очищенные от отладочных символов модули ядра (`=m`) с индексом `depmod` в каталоге `lib/modules/<krel>/`. |
| `Image.gz` | Сжатый образ ядра ARM64 для установщиков AnyKernel3 или ручной перепаковки. |
| `boot-rmx3357-neocore-dev.img` | Отладочное ядро с SELinux Enforcing. |
| `boot-rmx3357-neocore-dev-permissive.img` | Отладочное ядро с SELinux Permissive. Используйте только для диагностики. |
| `rmx3357-neocore-companion-dev.zip` | Компаньон для обоих отладочных образов. Обновляйте вручную вместе с ядром. |
| `rmx3357-neocore-modules-dev.tar.gz` | Загружаемые модули отладочного ядра. |
| `Image-dev.gz` | Сжатое отладочное ядро. |
| `SHA256SUMS.txt` | Контрольные суммы SHA-256 всех десяти файлов. |

Используйте ядро и компаньон одного профиля из одного релиза. Локальная сборка по умолчанию использует профиль разработки. Для сборки релизного профиля задайте `NEOCORE_BUILD_PROFILE=release` и отдельный `OUT_DIR`.

### Быстрая установка и возврат на сток

Перед прошивкой разблокируйте загрузчик и сохраните резервную копию родного `boot.img`.

1. Переведите устройство в режим загрузчика и проверьте подключение:
   ```bash
   adb reboot bootloader
   fastboot devices
   ```
2. Прошейте подходящий образ ядра:
   ```bash
   # Стоковая ColorOS / realme UI (SELinux Enforcing)
   fastboot flash boot boot-rmx3357-neocore.img

   # Тестирование и отладка кастомных ROM (SELinux Permissive)
   fastboot flash boot boot-rmx3357-neocore-dev-permissive.img
   ```
   Параметр `phx_rus_conf.main_on=0` отключает сторожевой таймер Phoenix без перевода SELinux в режим Permissive.
3. Перезагрузитесь и установите менеджер root:
   ```bash
   fastboot reboot
   ```
   Установите [KernelSU-Next Manager APK (v3.4.2)](https://github.com/KernelSU-Next/KernelSU-Next/releases), прошейте `rmx3357-neocore-companion.zip` в менеджере (описание модуля в [`userspace/README.md`](userspace/README.md)) и ещё раз перезагрузите смартфон.
4. Аппаратный безопасный режим — если установленный модуль мешает загрузке, нажмите **кнопку уменьшения громкости** (`KEY_VOLUMEDOWN`) три раза подряд во время старта. Драйвер ввода (`drivers/input/input.c`) перехватит нажатия и отключит загрузку модулей на этот запуск.
5. Откат на стоковое ядро:
   ```bash
   adb reboot bootloader
   fastboot flash boot boot-rmx3357-stock-500.img
   fastboot reboot
   ```

### Root и сокрытие (KernelSU-Next, BakaSU, SuSFS 1.5.5)

KernelSU-Next v3.4.2 (UAPI 5, резервная сборка `33355`) встроен в `KernelSU-Next/kernel/` с ручными хуками VFS (`CONFIG_KSU_MANUAL_HOOK=y`) без зависимости от `kprobes` для основных перехватов. Права выдаются через изолированные дескрипторы `[ksu_driver_su]`; добавлены `KSU_IOCTL_LOOKUP_SYMBOLS`, `EVENT_SERVICES` и `KSU_IOCTL_SET_INIT_PGRP` для переноса `ksud` и root-сессий в группу процессов `init` (защита от `killProcessGroup`). Проверка менеджера (`apk_sign.c`, `throne_tracker.c`) сверяет подпись APK v2 (`KSU_NEXT_MANAGER_HASH`) без жёсткой привязки к имени пакета и ищет как `base.apk`, так и `KernelSU.apk`. Вызов `CHANGE_SPOOF_UNAME` в `supercall.c` обновляет `utsname()` под защитой `spoof_uname_lock` и `uts_sem`. Поддерживаются блокировки из cmdline (`kernelsu.force_feature=kernel_umount:1`), `kernelsu.block_modules`, ограничение `su` сессиями ADB и `adb_root` (с проверкой `init_user_ns`, root/init-прав и точного пути `/apex/com.android.adbd/bin/adbd`).

Подсистема BakaSU (`selinux_hide.c`, `patch_memory.c`, `lsm_hooks.c`) при старте находит неэкспортированные символы Linux 4.19 и патчит указатели LSM-хуков прямо в памяти ядра, обходя отсутствие экспорта `security_hook_heads`. Статус SELinux и пользовательские правила скрываются через защищённый RCU указатель `fake_state.ss`, а реальные проверки Enforcing для обычных приложений сохраняются.

SuSFS 1.5.5 (`fs/susfs.c`) отвечает за сокрытие в VFS для процессов с флагом `TASK_STRUCT_NON_ROOT_USER_APP_PROC`. Подсистема оставляет стандартные пути VFS и блокировки POSIX без перенаправления путей на лету, что предотвращает поломку баз SQLite WAL.

За скрытие дентри и каталогов отвечают `__d_lookup_rcu()` в `fs/dcache.c` (пропускает индексные дескрипторы с флагом `INODE_STATE_SUS_PATH` внутри RCU-секции) и `susfs_sus_ino_for_filldir64()` при чтении каталогов. Монтирования с `DEFAULT_SUS_MNT_ID` (`susfs_mnt_alloc_id`) вырезаются из `/proc/mounts`, `/proc/mountinfo`, `/proc/mountstats` и `/proc/[pid]/fdinfo/`. Вызов `vfs_statfs()` в `fs/statfs.c` поднимается по `mnt_parent` выше скрытых монтирований через `legitimize_mnt()` под `rcu_read_lock()`.

Для подмены метаданных, карт памяти и procfs используются RCU-таблицы `sus_path`, `sus_kstat` и `open_redirect`; подмена `dev`/`ino` в `/proc/[pid]/maps` через `susfs_sus_ino_for_show_map_vma()`; фильтр `kallsyms` (`CONFIG_KSU_SUSFS_HIDE_KSU_SUSFS_SYMBOLS=y`, убирает символы `ksu_`, `susfs_`, `ksud`); подмена `sys_newuname` через `susfs_spoof_uname()` под `susfs_uname_spin_lock`; RCU-защищённая подмена `cmdline`/`bootconfig` (`fs/proc/cmdline.c`).

Для оверлеев модулей и Zygisk подходят [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) (`disable_umount = true`) и [NeoZygisk](https://github.com/JingMatrix/NeoZygisk).

### Профили питания, планировщик и термоконтроль

На стоковой прошивке MediaTek `schedutil` часто задирает кластеры Cortex-A78 до 2.6–3.0 ГГц при обычной работе в интерфейсе, что повышает нагрев и расход заряда. В NeoCore частотные потолки задаются без блокировок в `get_next_freq()` (`kernel/sched/cpufreq_schedutil.c`) через `smp_load_acquire(&sched_power_profile)` и переключаются через `/proc/sys/kernel/sched_power_profile` (или sysfs-узел `power_profile`, обрабатываемый асинхронно через `sched_profile_work` во избежание дедлока на `attr_set->update_lock`).

| ID | Профиль | Little (ядра 0–3) | Mid (ядра 4–6) | Prime (ядро 7) | Задержки (up / down L-M-P) | Примечания |
| :---: | :--- | :---: | :---: | :---: | :---: | :--- |
| `0` | Суперэнергосбережение | 1.625 ГГц @ 906 мВ | Отключены через PPM (лимит 1.855 ГГц @ 900 мВ) | 1.998 ГГц @ 875 мВ | 1000 мкс / 20-20-30 мс | Средний кластер отключён через `mt_ppm_forcelimit_cpu_core`; запас GPU 10% (`10`/`100`); тач 180 Гц. |
| `1` | Энергосбережение | 1.625 ГГц @ 906 мВ | 1.985 ГГц @ 950 мВ | 2.141 ГГц @ 900 мВ | 1000 мкс / 20-30-30 мс | Активны все 8 ядер; запас GPU 10% (`10`/`100`); тач 360 Гц. |
| `2` | Баланс *(по умолчанию)* | 1.800 ГГц @ 950 мВ | 2.354 ГГц @ 1000 мВ | 2.463 ГГц @ 956 мВ | 500 мкс / 20-20-30 мс | Основной режим; запас GPU 15% (`15`/`150`); тач 360 Гц. |
| `3` | Режим GT | 2.000 ГГц (без лимита) | 2.600 ГГц (без лимита) | 3.000 ГГц (без лимита) | 250 мкс / 30-30-30 мс | Лимиты сняты (`0` в таблице); запас GPU 15% (`15`/`150`); тач 360 Гц. |

Переключение профиля вручную из root-оболочки:
```bash
cat /proc/sys/kernel/sched_power_profile
su -c sysctl -w kernel.sched_power_profile=2
```

#### Тач-буст, таймер 360 Гц и защита от просадок

`drivers/input/input.c` запускает 35-мс EAS-буст на событиях `EV_ABS` (`BTN_TOUCH` или `INPUT_PROP_DIRECT`) с атомарным дебаунсом 60 мс (`atomic_long_cmpxchg()`) и учётом владения под `touch_boost_lock`, чтобы не сбрасывать активный буст от вендорного ORMS. Патч тачскрина `0003-vendor-touchpanel-persist-360hz-on-resume.patch` хранит `high_frame_value` под `ts->mutex` и восстанавливает его после сна (360 Гц в профилях 1–3, 180 Гц в профиле 0).

При `CONFIG_HZ=360` период тика составляет $1000 / 360 \approx 2.777\text{ мс}$, что даёт ровно 3 тика на кадр 120 Гц (8.333 мс) и 6 тиков на кадр 60 Гц (16.666 мс). В `kernel/sched/rt.c` параметр `sysctl_sched_rr_timeslice` пересчитан через `(MSEC_PER_SEC * RR_TIMESLICE) / HZ` (100 мс при 360 Гц).

Контроллер MT6359/MT6359P DLPT (`pmic_throttling_dlpt.c`) срабатывает при `bat_percent_limit=15` для защиты от просадки ниже 3.4 В и отключается выше 18%, при подключении зарядки или записи `0` в `bat_percent_limit` (`bat_percent_notify_spinlock` предотвращает пропуск перехода `LEVEL_1 -> LEVEL_0`). В `mtk_ppm_policy_pwr_thro.c` бюджеты `bat_per`, `bat_oc` и `low_bat` ведутся раздельно и выбирается минимальный ненулевой активный лимит вместо жёсткого сброса к 600 мВт. Патчи зарядки (`0001`, `0002`) отдают паспортную ёмкость 4500 мА·ч (`4500000` мкА·ч) через `POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN` (проверка диапазона 100–20000 мА·ч с откатом на 4500 мА·ч) и включают `smart_chg_soh_support`.

В пространстве пользователя `power_sync.sh` связывает режимы питания ColorOS с `sched_power_profile` через Toybox `inotifyd` (фильтр `:cy`) и переносит потоки Bluetooth-аудио, MediaTek BT HAL и динамически найденные IRQ BTIF/BTCVSD на малые ядра 0–3. Скрипт `service.sh` останавливает отладочные службы MediaTek/ColorOS, оставляя `oiface` активным. Подробности в [`userspace/README.md`](userspace/README.md).

### Сеть, накопитель, звук и периферия

#### USB CDC NCM и сетевой стек

Протокол RNDIS отключён (`CONFIG_USB_CONFIGFS_RNDIS=n`) и заменён на CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`) с псевдонимом `rndis` в `f_ncm.c` для совместимости со штатным `init.rc`. В `u_ether.c` освобождаются `req->context` и `req->buf` при отключении, если `dev->port_usb` равен NULL; в `f_ncm.c` безопасно очищается `ncm->netdev` через `WRITE_ONCE` и отменяется `task_timer` в `ncm_disable()`, `ncm_set_alt()` и `ncm_unbind()`.

По умолчанию выбран алгоритм перегрузки `cubic` (также вкомпилированы `bbr` и `westwood`) и дисциплина очередей `fq_codel` (доступны `fq` и `cake`). Включены встроенный `CONFIG_WIREGUARD=y`, `CONFIG_NETFILTER_XT_TARGET_TPROXY=y`, таргеты `TTL`/`HL` и стек `nf_tables` с flow offload (`CONFIG_NF_TABLES=y`, `CONFIG_NFT_NAT=y`, `CONFIG_NFT_MASQ=y`, `CONFIG_NFT_TPROXY=y`, `CONFIG_NF_FLOW_TABLE=y`, `CONFIG_NFT_FLOW_OFFLOAD=y`). Включён `CONFIG_CIFS=y` для SMB3; `CONFIG_NFS_FS` отключён для совместимости с Android 13 VINTF.

```bash
# Пример: фиксация исходящего TTL/HL на 64 или монтирование SMB3
su -c iptables -t mangle -A POSTROUTING -j TTL --ttl-set 64
su -c ip6tables -t mangle -A POSTROUTING -j HL --hl-set 64
su -c mount -t cifs //192.168.1.100/Data /mnt/share -o username=user,password=pass,vers=3.0,iocharset=utf8
```

#### Контейнеры, UserNS и накопитель

Включены `PID_NS`, `NET_NS`, `IPC_NS`, `UTS_NS`, `CGROUP_DEVICE`, `CGROUP_FREEZER`, `CGROUP_PIDS`, `CFS_BANDWIDTH`, `VETH`, `BRIDGE`, `BRIDGE_NETFILTER`, `MACVLAN`, `NETFILTER_XT_MATCH_ADDRTYPE` и `USER_NS`. В `kernel/user_namespace.c` функции `create_user_ns()` и `unshare_userns()` требуют `CAP_SYS_ADMIN` в текущем пространстве имён и возвращают `-EPERM` непривилегированным процессам. Опции `CONFIG_IPVLAN`, `CONFIG_NET_L3_MASTER_DEV` и `CONFIG_CGROUP_NET_PRIO` отключены, так как они сдвигают смещение `net_device.dev_addr` (752 байта) в KABI MediaTek.

Контроллер UFS 3.1 на MT6893 работает в одноочередном режиме (`use_blk_mq = false` в `drivers/scsi/ufs/ufshcd.c`) с планировщиком `noop` (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`) и троттлингом обратной записи (`CONFIG_BLK_WBT=y`, `CONFIG_BLK_WBT_SQ=y`, `CONFIG_BLK_WBT_MQ=y`), а `service.sh` выставляет параметры очереди (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`). В ядре по умолчанию заданы `vm_swappiness=100` и `watermark_scale_factor=150`; `CONFIG_ZRAM_WRITEBACK` отключён.

#### Звук, USB-периферия и загружаемые модули `.ko`

В ядро вшиты UAC1/UAC2 (`CONFIG_SND_USB_AUDIO=y`), USB-ЦАП гаджет (`CONFIG_USB_CONFIGFS_F_UAC2=y`), USB MIDI и драйверы USB-UART (CH341, CP210x, FTDI, PL2303). Модули `=m` очищаются от отладочных символов, индексируются `depmod`, упаковываются в `rmx3357-neocore-modules.tar.gz` и включаются в `rmx3357-neocore-companion.zip`. Загрузка выполняется командой `su -c neocore-modprobe <модуль>`:

- Внешние USB Wi-Fi адаптеры 802.11a/b/g/n (`mac80211`, `ath9k_htc`, `carl9170`, `rt2800usb`, `rtl8187`, `rtl8xxxu`, `rndis_wlan`) с режимом монитора и инъекцией пакетов там, где это поддерживает чип (Atheros AR9271, Ralink RT3070, Realtek RTL8187 и т.д.; встроенный Wi-Fi 6 обслуживается вендорным `wlan_drv_gen4m`).
- SocketCAN (`can`, `can_raw`, `can_bcm`, `vcan`, `slcan`) для работы с CAN/OBD-II.
- SDR-приёмник Realtek RTL2832U (`dvb_usb_rtl28xxu`).
- Звуковая петля ALSA (`snd_aloop`), последовательный USB-гаджет (`g_serial`), USB-модемы (`option`), стек Bluetooth HCI (`btusb`, `bt_6lowpan`, `hci_vhci`, `bnep`, `hidp`), криптоинтерфейс `AF_ALG` (`algif_aead`, `algif_hash`) и `null_blk`.

#### Инварианты KABI, eBPF и диагностика

При сборке `build_kernel.sh` через `pahole` проверяет смещения и размеры структур (`net_device.dev_addr == 752`, `task_struct.thread == 3168`, `vfsmount == 64`, `sk_buff == 248`, `tcp_sock == 2248`, `inet_connection_sock == 1440`) и сильный символ `T oplus_touch_set_high_frame_rate`. `kernel/module.c` разрешает загрузку вендорных модулей при расхождении CRC (`TAINT_FORCED_MODULE`), `wmt_build_in_adapter.c` экспортирует `conn_dbg_add_log` для `wlan_drv_gen4m`, а `security/selinux/include/objsec.h` защищает `selinux_inode()` и `selinux_cred()` от разыменования NULL. Доступны AArch64 BPF JIT (`CONFIG_BPF_JIT_ALWAYS_ON=y`; `service.sh` выставляет `kernel.unprivileged_bpf_disabled=1`), `kprobes`/`uprobes`, `CONFIG_PSTORE_RAM=y` (Ramoops через MediaTek `mboot_params`), `CONFIG_DYNAMIC_DEBUG=y`, `CONFIG_PRINTK_TIME=y` и `CONFIG_USB_SERIAL_CONSOLE=y`.

### Системные требования

- Устройство: Realme GT Neo 2T (`RMX3357` / `RE5469`), MediaTek Dimensity 1200 5G (`MT6893`)
- Прошивка: `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / ColorOS 13.1, Android 13)
- Загрузчик: разблокирован

### Сборка из исходников

- Инструменты: AOSP Clang 12 (`clang-r416183b`), `ld.lld`, LLVM binutils (`llvm-ar`, `llvm-nm`, `llvm-objcopy`, `llvm-objdump`, `llvm-strip`), GNU binutils (`aarch64-linux-gnu-`, `arm-linux-gnueabi-`)
- Конфигурация: объединение `arch/arm64/configs/stock.config` и `arch/arm64/configs/custom_rmx3357.config` через `scripts/kconfig/merge_config.sh -m`
- Зависимости: `bc`, `bison`, `flex`, `libssl-dev`, `pahole`, `zip`, `kmod`, `binutils-aarch64-linux-gnu`, `binutils-arm-linux-gnueabi`, `libelf-dev`, `ccache` (опционально)

```bash
# Клонирование ядра и зафиксированного дерева вендора
git clone --recursive <url-репозитория> kernel-4.19
git clone https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source vendor_repo
git -C vendor_repo checkout d345e9bed403a56e954104f08407605e82b2181e
mv vendor_repo/vendor ./vendor && rm -rf vendor_repo
ln -sfn "$PWD/kernel-4.19/drivers" ./drivers

# Сборка и упаковка
cd kernel-4.19
export CLANG_PATH=/path/to/clang-r416183b/bin
./scripts/build/build_kernel.sh
```

Скрипт `scripts/build/build_kernel.sh` (симлинк в `tools/build_kernel.sh`) сверяет SHA-256 стокового `boot.img` и `magiskboot`, применяет патчи к vendor и объединяет `stock.config` с `custom_rmx3357.config`. Для релиза он также применяет и проверяет `release_rmx3357.config`. Скрипт собирает `Image.gz` и модули, проверяет KABI и символ тачскрина, упаковывает модули и записывает образы загрузки и `SHA256SUMS.txt` в `OUT_DIR`.

Пайплайн GitHub Actions (`.github/workflows/ci.yml`) включает задания `detect-changes`, `build-kernel`, `build-companion` (проверка скриптов через `bash -n` и `shellcheck -s sh`, добавление `rmx3357-neocore-modules.tar.gz` в `rmx3357-neocore-companion.zip`) и `publish` при пуше тегов `v*`.

### Источники

Realme пометила открытую базу ядра как OS 13.0.0. NeoCore адаптирует её для `RMX3357_13.1.0.500(CN01)` (F.28). По ссылке ниже нет подтверждённых исходников, соответствующих заводскому ядру F.28 и его модулю `fpsgo.ko`. У заводского модуля указано `license=Proprietary`.

- [Realme Open Source Kernel Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source)
- [Realme Open Source Vendor Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source)
- [KernelSU-Next](https://github.com/KernelSU-Next/KernelSU-Next)
- [BakaSU](https://github.com/Baka-SU/BakaSU)
- [SuSFS](https://gitlab.com/simonpunk/susfs4ksu)
- [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount)
- [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)
