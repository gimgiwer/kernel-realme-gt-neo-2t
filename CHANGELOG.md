# Changelog

[🇺🇸 English](CHANGELOG.md) | [🇷🇺 Русский](CHANGELOG-ru.md) | [🇨🇳 中文](CHANGELOG-zh.md) | [🇮🇩 Bahasa Indonesia](CHANGELOG-id.md)

## [Unreleased]

### Compression (zram) and networking
- Backport `lzo-rle` and ARM64 64-bit LZO fast paths with Crypto API `dst` bounds enforcement and `ir < limit` zero-scanner guard.
- Add cleaned non-delta `lz4kd` 4 KB compressor (`CONFIG_CRYPTO_LZ4KD=y`) with non-overlapping `memcpy` UB fix, short-offset decode fast path, and `dst` bounds checks.
- Backport LZ4 v1.10.0 compressor/decompressor (`lib/lz4/lz4_v110.*`).
- Fix `zstd` null-base UB (`lib/zstd/compress.c`) and require full `PAGE_SIZE` output in `zcomp_decompress()`.
- Add self-contained host ASan/UBSan test harness (`tools/testing/neocore/zram_algos_test.c` and `zram_shim/`).
- Enable missing `nf_tables` expressions in `arch/arm64/configs/custom_rmx3357.config` (`CONFIG_NFT_DUP_IPV4`, `CONFIG_NFT_DUP_IPV6`, `CONFIG_NFT_DUP_NETDEV`, `CONFIG_NFT_FWD_NETDEV`, `CONFIG_NFT_OSF`, `CONFIG_NFT_TUNNEL`).

### KernelSU-Next, SuSFS, display, touchpanel, and power
- Update KernelSU-Next fallback version/tag to `v3.5.0` / `33808` (`30000 + 3808` commits at tag `v3.5.0`), backport UID policy snapshots (`policy/uid_policy.{c,h}`, `KSU_IOCTL_GET_UID_POLICY_SNAPSHOT`, `KSU_IOCTL_GET_UID_POLICY_EVENT_FD`), bump `KERNEL_SU_UAPI_VERSION` to `7`, and backport safe legacy fixes (`require_load_policy_perm()`, `pr_warn_ratelimited()`, exact kallsyms lookup stop, manager replacement rescan, `ksu_manager_appid` `READ_ONCE`/`WRITE_ONCE`, late-load `ksu_execveat_hook = false`, and `ksu_observer_exit()` guard).
- Gate `susfs_spoof_uname()` behind the `susfs_uname_spoof_active` static branch in `sys_newuname()`; serialize `selinux_hide_enabled` and initialize `fake_status` before first substitute; report `init.rc` suffix in `newfstat`.
- Backport `close_range` for ARM64/compat; harden MM reclaim, namespace helpers, MTK DRM GCE client sharing, nanohub, `mtk-vcodec`, `imgsensor` regulator, `imx355`, infrared OC/power work cancellation, and `oplus_connectivity_sla` / `oplus_score` UID lock checks.
- Tune per-cluster `schedutil` rate delays (`1000-2000-3000`/`15-10-10`, `1000-2000-2500`/`15-10-10`, `500-1500-2000`/`15-12-12`, `250-250-250`/`30-30-30`), guard PPM core parking, cap boost floor, and add `set_ui_ctrl` stub.
- Add `FLASH_IOC_SET_TORCH_RAW` 31-step MT6360 torch control, dual-ALS ambient gating, dark-room soft-start, PT low-power cap enforcement across torch paths, and serialized strobe/torch error handling.
- Add warm `ON->DOZE` fast path and `DISPLAY_P3` `lcm_color_mode` / `seed_mode` handling on `ams643ye01`; support soft touch waveform shaping on AW8697 0832.
- Keep Android configfs USB devices alive through gadget teardown; add `0005-vendor-charger-real-fcc-and-cycle-count.patch` and `0009-vendor-touchpanel-preserve-high-frame-in-game-mode.patch`.
- Hand boot tuning and profile sync to `/system_ext/bin/neocore-power-sync` when declared in `init.rmx3357_defaults.rc`; read `sched_power_profile` with `cat` in mksh `power_sync.sh`.

### ColorOS 17 branch notes (`coloros-17`)
- Unlike `main`, `arch/arm64/configs/release_rmx3357.config` sets `# CONFIG_DYNAMIC_DEBUG is not set` (using the MT6893 `__dynamic_pr_debug` stub `0x44b1d426` in `kernel/printk/printk.c`) and `kernel/module.c` enforces strict `CONFIG_MODVERSIONS` CRC checks.
- Adds built-in MT6893 connectivity drivers with BTIF seq-keyed waitq/drain hardening, built-in `open_xgf` FPSGO predictor, `/proc/oplus_binder/ux_flag` SchedAssist bridge (`0660 root:system`), `5.10.246` `uname` compatibility (`override_release()` and `neocore.coloros17_bpf`-gated `coloros17_bpf_service()`), `CONFIG_BLK_CGROUP=y`, and vendor patches `0004`, `0006`, `0007`, `0008`.
- Drops `persist.sys.hans.enable`/`sys.hans.enable` overrides from `userspace/module/service.sh`.

## [v2026.12.23] - 2026-12-23

### KernelSU-Next, BakaSU, and SuSFS
- `KernelSU-Next/kernel/Kbuild`: align `KSU_VERSION_FALLBACK` (`33355`) with `KernelSU_Next_v3.4.2_33355-release.apk` so Manager and modules read matching version codes.
- `KernelSU-Next/kernel/core/init.c`: drop duplicate `ksu_selinux_hide_init()` and `ksu_selinux_hide_exit()` calls already invoked from `hook_manager.c`.
- `KernelSU-Next/kernel/feature/adb_root.c`: restrict `adb_root` `execve` interception to `init_user_ns`, root/init credentials, and exact `/apex/com.android.adbd/bin/adbd` path; cap `envp` reads at `kMaxEnvCount` (`4096`); switch `ksu_adb_root_should_hide_context()` to length-bounded `strnstr()`.
- `KernelSU-Next/kernel/feature/selinux_hide.c`: publish `fake_state.ss` with `rcu_assign_pointer()`, initialize `policy_rwlock`, run context/access/setprocattr lookups under `rcu_read_lock()` with `GFP_ATOMIC` and `SIMPLE_TRANSACTION_LIMIT` checks, defer `sel_handle_status_ops.open` hooking past allocation and restore it on unhook, retain backup `policydb`/`sidtab` until all hooks install, and unhook + `synchronize_rcu()` before freeing `old_ss`.
- `KernelSU-Next/kernel/hook/arm64/patch_memory.c`: check `pud_sect()` before `pud_bad()` in `phys_from_virt()` and remove verbose `pr_info`/`pr_err` logging.
- `KernelSU-Next/kernel/hook/lsm_hooks.c`: snapshot dentry names with `take_dentry_name_snapshot()` in `is_ksud_dentry()` and `ksu_key_permission()`; remove unused `ksu_inode_permission()` stub.
- `KernelSU-Next/kernel/manager/apk_sign.c`: validate all `ksu_kernel_read_compat()` byte counts, overflow-free `u64` bounds, EOCD / APK Sig Block 42 offsets, and full signing-block consumption so extra entries cannot hide v3/v3.1 signatures.
- `KernelSU-Next/kernel/manager/throne_tracker.c`: collect up to 2 candidate APKs (`base.apk`, `KernelSU.apk`, including `DT_UNKNOWN` entries) per directory and verify signatures after `iterate_dir()`; protect `throne_data` with `throne_data_lock`.
- `KernelSU-Next/kernel/policy/allowlist.c`, `app_profile.c`: synchronize `allow_list_arr` with `allow_list_arr_lock` (`spin_lock_irqsave`) and set `BIT_ULL(CAP_DAC_READ_SEARCH)` in `escape_with_root_profile()`.
- `KernelSU-Next/kernel/selinux/rules.c`: replace RT priority elevation and `set_cpus_allowed_ptr()` workaround with unlocked clone-mutate (`ksu_policydb_mutex` + `ksu_dup_policydb()`) and a pure-`memcpy` swap under `write_lock_irq()`.
- `KernelSU-Next/kernel/{runtime/ksud_integration.c,policy/app_profile.c,selinux/sepolicy.c}`: backport three fixes from upstream `legacy`: drop `short_name` check in `is_init_rc()` so bind-mounted `init.rc` matches by resolved path, return `-ENOMEM` on `set_cred_ucounts()` failure in `escape_with_root_profile()` (5.14+), and add `KSU_SEPOL_GFP` while deferring `symtab`/`nprim` updates past array allocation (freeing partial `flex_array`/`key`/`type` buffers on error) in `add_type()`.
- `KernelSU-Next/kernel/supercall/dispatch.c`, `supercall.c`: allocate allowlist buffers via `kvmalloc_array()` / `kvfree()`, copy `KSU_UMOUNT_GETLIST` outside `mount_list_lock`, and add `spoof_uname_lock` + `uts_sem` locking with `-EFAULT` returns in `ksu_handle_sys_reboot()`.
- `fs/namei.c`, `fs/namespace.c`, `fs/proc/fd.c`, `fs/proc/task_mmu.c`, `fs/statfs.c`, `fs/susfs.c`: skip `FMODE_OPENED` files in `lookup_open()`; gate bind-mount hiding/umount on `!err`; resolve `mnt_id` under `rcu_read_lock()` in `proc/fd.c`; limit `maps` `INODE_STATE_SUS_KSTAT` cloaking to `TASK_STRUCT_NON_ROOT_USER_APP_PROC`; pin walked parent mounts in `vfs_statfs()` via `legitimize_mnt()` + `dget()`; defer `SUS_PATH_HLIST` / `OPEN_REDIRECT_HLIST` updates past `GFP_KERNEL` allocation; swap `fake_cmdline_or_bootconfig` under RCU; check `copy_to_user` / `copy_from_user` returns and struct offsets in `susfs_handle_reboot()`.

### Containers, KABI, and VINTF compatibility
- `arch/arm64/configs/custom_rmx3357.config`: enable `CONFIG_SYSVIPC`, `CONFIG_IP6_NF_NAT`, `CONFIG_IP6_NF_TARGET_MASQUERADE`, `CONFIG_NETFILTER_XT_SET`, `CONFIG_NETFILTER_XT_TARGET_LOG=y` (changed from `=m`), `CONFIG_NETFILTER_XT_TARGET_CHECKSUM`, `CONFIG_AUTOFS_FS`, `CONFIG_FANOTIFY`, and `CONFIG_CGROUP_NET_CLASSID` for Droidspaces, LXC, Docker, and Podman (systemd ≤ 257). Keep `# CONFIG_FHANDLE is not set` for Android 13 VINTF and `# CONFIG_CGROUP_NET_PRIO is not set` for `net_device` KABI.
- `arch/arm64/configs/release_rmx3357.config`: keep `CONFIG_DYNAMIC_DEBUG=y` because prebuilt Realme/MediaTek vendor modules import `__dynamic_pr_debug`.
- `include/linux/sched.h`: move `sysvsem` and `sysvshm` to the tail of `struct task_struct` on `CONFIG_ARM64` under `!defined(__GENKSYMS__)` to preserve `task_struct.thread == 3168` and genksyms CRCs.
- `kernel/cgroup/cgroup.c`: add `cgroup_noprefix_link_name()` to keep subsystem-prefixed symlinks on `CGRP_ROOT_NOPREFIX` mounts, check `IS_ERR()` before `cfile->kn`, and remove the symlink in `cgroup_rm_file()`.
- `kernel/Makefile`: mask `CONFIG_SYSVIPC` and `CONFIG_IP6_NF_NAT` in `config_data.gz` (`/proc/config.gz`) via `cmd_ikconfig_gzip` so Android 13 VINTF (`target-level="5"`) passes without a userspace VINTF module.

### Scheduler, power, touchpanel, and USB
- `kernel/sched/cpufreq_schedutil.c`: defer sysfs `power_profile_store()` to `sched_profile_work` to avoid `attr_set->update_lock` deadlock; lock `policy->rwsem` via `cpufreq_cpu_get()` in `sugov_notify_eeff_cap_changed()`; return early in `sugov_apply_eeff_cap()` when `freq <= cap`; refresh rate limits on offline-cluster `sugov_start()` via `sugov_profile_rate_limits()`; clear `sg_cpu->sg_policy` before `synchronize_sched()` in `sugov_stop()`.
- `kernel/sched/rt.c`: fix `sysctl_sched_rr_timeslice` integer truncation at `CONFIG_HZ=360` (`(MSEC_PER_SEC * RR_TIMESLICE) / HZ`).
- `drivers/input/input.c`: track `touch_boost_own_input`, `touch_boost_own_scene`, and `touch_boost_deadline_ms` under `touch_boost_lock` so vendor ORMS boosts are not cleared early.
- `scripts/build/patches/0003-vendor-touchpanel-persist-360hz-on-resume.patch`: access `g_tp` with `READ_ONCE`/`WRITE_ONCE`, skip I2C writes in `oplus_touch_set_high_frame_rate()` while suspended or flashing firmware, and lock `ts->mutex` during probe.
- `drivers/misc/mediatek/pmic/mt6359/v1/pmic_throttling_dlpt.c`, `mt6359p/v1/pmic_throttling_dlpt.c`: synchronize `bat_percent_notify` transitions with `bat_percent_notify_spinlock`, drain pending callbacks in a loop, and clear throttling when `mtk_bat_percent_limit == 0`.
- `drivers/misc/mediatek/base/power/ppm_v3/src/mtk_ppm_policy_pwr_thro.c`: track `bat_per`, `bat_oc`, and `low_bat` power budgets independently via `ppm_pwrthro_effective_budget()` (minimum non-zero budget) and initialize cluster limits before registering the policy.
- `drivers/power/supply/{mediatek/battery/mtk_battery.c,mediatek/battery_common.c,mtk_battery.c}`, `charger_type.h`: use `WRITE_ONCE` in `batt_design_capacity_mah_set()` and forward-declare `struct device`.
- `drivers/usb/gadget/function/f_ncm.c`, `u_ether.c`, `drivers/usb/host/xhci-mtk.c`: update `ncm->netdev` with `WRITE_ONCE`, cancel `task_timer` and free pending TX skbs in `ncm_set_alt()` / `ncm_disable()`, guard the `rndis` function alias with `#if !IS_ENABLED(CONFIG_USB_CONFIGFS_RNDIS)`, free `req->context`/`req->buf` on disconnect in `tx_complete()`, and clear `proc_files[idx]` after `proc_remove()`.
- `mm/damon/core.c`, `scripts/mkcompile_h`: include `<linux/sched/task.h>` and quote `' version '` grep pattern.

### Config hardening, packaging, companion module, CI, and docs
- `arch/arm64/configs/custom_rmx3357.config`: enable `CONFIG_NF_TABLES` + `CONFIG_NFT_*` + `CONFIG_NF_FLOW_TABLE` + `CONFIG_NFT_FLOW_OFFLOAD`, `CONFIG_BLK_WBT_SQ`, `CONFIG_CGROUP_PIDS`, `CONFIG_CFS_BANDWIDTH`, `CONFIG_NETFILTER_XT_MATCH_ADDRTYPE`, and `CONFIG_TMPFS_POSIX_ACL`; keep `# CONFIG_CGROUP_NET_PRIO is not set`, `# CONFIG_IPVLAN is not set`, and `# CONFIG_NET_L3_MASTER_DEV is not set` to preserve `net_device.dev_addr` at offset 752.
- `kernel/user_namespace.c`: require `ns_capable(current_user_ns(), CAP_SYS_ADMIN)` in `create_user_ns()` and `unshare_userns()`, returning `-EPERM` to unprivileged callers.
- `scripts/build/build_kernel.sh`: verify pinned SHA-256 digests for `boot-rmx3357-stock-500.img` and `magiskboot`, apply vendor patches idempotently, validate KABI layout invariants and strong `T oplus_touch_set_high_frame_rate`, package stripped `.ko` modules + `depmod` index into `rmx3357-neocore-modules.tar.gz`, build `boot-rmx3357-neocore.img` (SELinux Enforcing) and development `boot-rmx3357-neocore-permissive.img` (SELinux Permissive) with `phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`, and generate `SHA256SUMS.txt`.
- `userspace/module/`: add `/system/bin/neocore-modprobe`, stage `update-binary` extraction before replacing `$MODPATH`, move `power_sync.sh` state files to `/dev/.power_sync_*` with dynamic BT/BTIF IRQ discovery and exponential backoff, leave `kernel.unprivileged_bpf_disabled` at kernel default for ColorOS App Freeze, bump `module.prop` to `v2026.12.23` (`versionCode=1797979500`), and point `updateJson` to `releases/latest/download/update.json`.
- `.github/workflows/ci.yml`, `scripts/ci/rmx3357_stock/gate.py`, `.github/dependabot.yml`: build both `release` and `development` profiles and run `gate.py` (515 required exports, non-GPL `P` checks, `X` peer collisions, `Image`/`Module.symvers` cross-check, module bundle integrity) on every build; add `python-tests` (including `diagnostics/test_collect.py`); silence Sphinx Dependabot PRs; publish `update.json` as a release asset while temporarily keeping `userspace/module/update.json` in git as a migration bridge for `v2026.11.04` installs; link all four changelog files in the release body.
- Docs: split `README.md`, `userspace/README.md`, and `CHANGELOG.md` into English, Russian (`-ru`), Simplified Chinese (`-zh`), and Indonesian (`-id`); remove README badges and move licensing to the bottom section matching `CONTRIBUTING.md`.

## [v2026.11.04] - 2026-11-04

- Restored `ifdef KSU_MANAGER_PACKAGE` in `Kbuild` without a default package name so the kernel verifies only the v2 APK signature (`KSU_NEXT_MANAGER_HASH`) instead of pinning `com.rifsxd.ksunext`.
- Updated `my_actor` in `throne_tracker.c` to match both `base.apk` and `KernelSU.apk`, and switched candidate path copying to `strscpy()`.

## [v2026.10.30] - 2026-10-30

### In-tree KernelSU-Next v3.4.2 (dev `b427a3f9`, UAPI 5, build `33605`)
- Synced in-tree driver with upstream dev (`b427a3f9`) and declared UAPI v5 for compatibility with Manager v3.4.2.
- Unpinned `KSU_MANAGER_PACKAGE` across build scripts and runtime tracker.
- Added `KSU_IOCTL_LOOKUP_SYMBOLS` ioctl (`#22`) and batch in-kernel `kallsyms` lookup (`ksu_lookup_kernel_symbols`) with binary search.
- Kept `#define` macros for UAPI ioctl codes and constants for C `switch`/`case` compatibility.
- Filtered `is_init_rc()` on `init.rc` dentry name before `d_path()` resolution and added a NULL check on `dentry`.
- Fixed `fsnotify` mark release UAF in `pkg_observer` using `.free_mark = ksu_free_mark` and `fsnotify_wait_marks_destroyed()`.
- Routed `su_mount_ns` namespace switches (`setns`, `unshare`) through the unified `ksyscall` helper.
- Pulled in module `preinit` runner with `KSU_NO_PREINIT` stubs for non-GKI trees without installed UAPI headers.
- Returned `false` on `kern_path()` errors in `throne_tracker` so the retry counter does not exhaust before `/data` mounts.
- Kept ARM64 16-byte stack alignment with a 256-byte gap in `userspace_stack_buffer()`.
- Injected `androidboot.selinux=permissive enforcing=0` into the boot cmdline during repack to prevent Phoenix watchdog panics.

## [v2026.10.13] - 2026-10-13

### KernelSU-Next v3.4.1+ (dev `0a77550c`, UAPI 5, build `33333`)
- Updated KernelSU-Next to v3.4.1+ (`0a77550c`) with UAPI v5, scoped descriptors with `EVENT_SERVICES`, deferred `task_work` throne tracking, `kernelsu.block_modules`, ADB-only `su`, and `kernel_umount:1` cmdline lock.

### BakaSU SELinux hiding and dynamic LSM hooks
- Backported `selinux_hide` to mask SELinux status and custom policy rules.
- Added dynamic symbol resolution (`symbol_resolver.c`) and AArch64 memory patching (`patch_memory.c`, `lsm_hooks.c`) to hook LSM tables without exported `security_hook_heads`.
- Added `adb_root`, APK signature validation (`apk_sign.c`), throne tracker package observer, and `KSU_IOCTL_SET_INIT_PGRP`.

### VM, ZRAM, UFS 3.1, and toolchain fixes
- Set default `vm_swappiness = 100` and `watermark_scale_factor = 150`.
- Switched default I/O scheduler to `noop` (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`) and removed redundant sysctl overrides from `service.sh`.
- Enabled 64-bit `dex2oat` (`dalvik.vm.dex2oat64.enabled=true`) in `system.prop`.
- Fixed Clang 12 explicit cast and signedness warnings in `eas_plus.c`, `hybridswap_stats.c`, and `kernel/sysctl.c`.

### Diagnostics, Ramoops, USB serial console, and `Image.gz`
- Enabled `CONFIG_SECURITY_SELINUX_BOOTPARAM=y` and unmasked `CONFIG_PSTORE_RAM=y` for persistent Ramoops crash logging across warm reboots via MediaTek `mboot_params`.
- Enabled `CONFIG_USB_SERIAL_CONSOLE=y`, Android ConfigFS serial (`CONFIG_USB_CONFIGFS_SERIAL=y`, `CONFIG_U_SERIAL_CONSOLE=y`), loadable `g_serial.ko` (`CONFIG_USB_G_SERIAL=m`), `CONFIG_PRINTK_TIME=y`, and `CONFIG_DYNAMIC_DEBUG=y`.
- Packaged raw compressed `Image.gz` alongside `boot.img` for AnyKernel3 installers and manual repacking.

## [v2026.10.04] - 2026-10-04

- Reported 4500 mAh dual-cell design capacity (`charge_full_design`) and enabled OPlus Smart Charge SOH (`smart_chg_soh_support`).
- Enabled MT6359/MT6359P DLPT low-battery throttling at `bat_percent_limit=15` to guard against voltage droop below 3.4 V; fixed PPM v3 budget handling that stalled CPU power at 600 mW (clamping Little to 1.625 GHz, Mid to 1.985 GHz, Prime to 2.141 GHz with 8 cores active); coordinated `cpufreq_schedutil` with `ppm_low_bat_throttle_active`.
- Cached and restored 360 Hz touch sampling across screen blank/unblank cycles in the vendor touchpanel driver.
- Switched `walt_suspend()` to `ktime_get_mono_fast_ns()` to eliminate timekeeping `WARN_ON` lockups.
- Silenced MediaTek gen4m Wi-Fi debug masks via `/proc/net/wlan/dbgLevel` in `service.sh`.

## [v2026.09.27] - 2026-09-27

- Resolved a `sugov_update_shared+0x160` data abort triggered by MediaTek PPM dynamic core offlining during deep sleep: moved `WRITE_ONCE(sg_cpu->sg_policy, NULL)` after `synchronize_sched()` in `sugov_stop()`, added early NULL guards in `sugov_update_shared()` and `sugov_update_single()`, passed validated `sg_policy` to `sugov_next_freq_shared()`, and moved `sugov_notify_eeff_cap_changed()` out from under `sched_profile_mutex` in `apply_sched_power_profile()`.

## [v2026.09.26] - 2026-09-26

- Removed in-tree ZeroMount (`fs/zeromount.c`, `fs/namei.c`, `fs/open.c`) and restored standard Linux VFS because inline path interception broke POSIX file locks and SQLite WAL `-wal`/`-shm` mappings. Systemless overlays moved to userspace ([Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) and [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)).
- Updated `kernel/sched/cpufreq_schedutil.c` and `kernel/sched/cpufreq_schedutil_plus.c` with lockless per-cluster ceilings (`sched_power_profile`) and `CPUFREQ_RELATION_H` lookup under `CONFIG_NONLINEAR_FREQ_CTL=y`: `0` Super Power Saving (Little 1.625 GHz @ 906 mV, Mid 1.855 GHz @ 900 mV offlined via PPM, Prime 1.998 GHz @ 875 mV); `1` Power Saving (Little 1.625 GHz @ 906 mV, Mid 1.985 GHz @ 950 mV, Prime 2.141 GHz @ 900 mV); `2` Balanced (Little 1.800 GHz @ 950 mV, Mid 2.354 GHz @ 1000 mV, Prime 2.463 GHz @ 956 mV); `3` GT Mode (uncapped `2000 / 2600 / 3000 MHz`). Up-rate limits set to `1000 / 1000 / 500 / 250 µs` across profiles 0–3, down-rate limits to `20–30 ms`.
- Switched system timer frequency to `CONFIG_HZ=360` ($1000 / 360 \approx 2.777\text{ ms}$ tick, aligning 3 ticks per 120 Hz frame and 6 ticks per 60 Hz frame).
- Filtered touch boost in `drivers/input/input.c` to `EV_ABS` (`BTN_TOUCH` or `INPUT_PROP_DIRECT`) with `atomic_long_cmpxchg()` 60 ms debounce and 35 ms Oplus EAS boost.
- Replaced RNDIS with USB CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`), fixed Qdisc `dev_requeue_skb` UAF in `u_ether.c` by freeing skb and returning `NETDEV_TX_OK`, and cancelled `hrtimer` before netdev teardown.
- Stabilized SuSFS v1.5.5: added `drop_super(s)` in `fs/statfs.c:vfs_ustat()`, initialized all `generic_fillattr()` fields before spoofing, converted hash tables to RCU, moved `kern_path` / `GFP_KERNEL` out of spinlocks, and gated `prctl`/`reboot` supercalls on `current_uid().val == 0`.
- Integrated KernelSU-Next v3.4.0-legacy (`CONFIG_KSU_MANUAL_HOOK=y`), fixed `ksu_try_umount()` mount validation, gated `TASK_STRUCT_NON_ROOT_USER_APP_PROC` to `new_uid >= 10000`, and wired `ksu_handle_slow_avc_audit()` into SELinux AVC.
- Restored `cubic` + `fq_codel`, disabled `CONFIG_NFS_FS`, enabled `CONFIG_CIFS=y`, and tuned UFS 3.1 queue depth to 256.
- Updated `rmx3357-neocore-companion`: added `:cy` mask to `inotifyd` in `power_sync.sh`, moved ART Dalvik VM properties to `system.prop`, and replaced forked loops with shell built-ins for Bluetooth affinity.
