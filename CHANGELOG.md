# Changelog / История изменений

[English](#english) | [Русский](#русский)

---

<a name="english"></a>
## English

### [Unreleased]

#### KernelSU-Next, BakaSU, and SuSFS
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

#### Scheduler, power, touchpanel, and USB
- `kernel/sched/cpufreq_schedutil.c`: defer sysfs `power_profile_store()` to `sched_profile_work` to avoid `attr_set->update_lock` deadlock; lock `policy->rwsem` via `cpufreq_cpu_get()` in `sugov_notify_eeff_cap_changed()`; return early in `sugov_apply_eeff_cap()` when `freq <= cap`; refresh rate limits on offline-cluster `sugov_start()` via `sugov_profile_rate_limits()`; clear `sg_cpu->sg_policy` before `synchronize_sched()` in `sugov_stop()`.
- `kernel/sched/rt.c`: fix `sysctl_sched_rr_timeslice` integer truncation at `CONFIG_HZ=360` (`(MSEC_PER_SEC * RR_TIMESLICE) / HZ`).
- `drivers/input/input.c`: track `touch_boost_own_input`, `touch_boost_own_scene`, and `touch_boost_deadline_ms` under `touch_boost_lock` so vendor ORMS boosts are not cleared early.
- `scripts/build/patches/0003-vendor-touchpanel-persist-360hz-on-resume.patch`: access `g_tp` with `READ_ONCE`/`WRITE_ONCE`, skip I2C writes in `oplus_touch_set_high_frame_rate()` while suspended or flashing firmware, and lock `ts->mutex` during probe.
- `drivers/misc/mediatek/pmic/mt6359/v1/pmic_throttling_dlpt.c`, `mt6359p/v1/pmic_throttling_dlpt.c`: synchronize `bat_percent_notify` transitions with `bat_percent_notify_spinlock`, drain pending callbacks in a loop, and clear throttling when `mtk_bat_percent_limit == 0`.
- `drivers/misc/mediatek/base/power/ppm_v3/src/mtk_ppm_policy_pwr_thro.c`: track `bat_per`, `bat_oc`, and `low_bat` power budgets independently via `ppm_pwrthro_effective_budget()` (minimum non-zero budget) and initialize cluster limits before registering the policy.
- `drivers/power/supply/{mediatek/battery/mtk_battery.c,mediatek/battery_common.c,mtk_battery.c}`, `charger_type.h`: use `WRITE_ONCE` in `batt_design_capacity_mah_set()` and forward-declare `struct device`.
- `drivers/usb/gadget/function/f_ncm.c`, `u_ether.c`, `drivers/usb/host/xhci-mtk.c`: update `ncm->netdev` with `WRITE_ONCE`, cancel `task_timer` and free pending TX skbs in `ncm_set_alt()` / `ncm_disable()`, guard the `rndis` function alias with `#if !IS_ENABLED(CONFIG_USB_CONFIGFS_RNDIS)`, free `req->context`/`req->buf` on disconnect in `tx_complete()`, and clear `proc_files[idx]` after `proc_remove()`.
- `mm/damon/core.c`, `scripts/mkcompile_h`: include `<linux/sched/task.h>` and quote `' version '` grep pattern.

#### Config hardening, packaging, companion module, and CI
- `arch/arm64/configs/custom_rmx3357.config`: enable `CONFIG_NF_TABLES` + `CONFIG_NFT_*` + `CONFIG_NF_FLOW_TABLE` + `CONFIG_NFT_FLOW_OFFLOAD`, `CONFIG_BLK_WBT_SQ`, `CONFIG_CGROUP_PIDS`, `CONFIG_CFS_BANDWIDTH`, `CONFIG_NETFILTER_XT_MATCH_ADDRTYPE`, and `CONFIG_TMPFS_POSIX_ACL`; explicitly pin `# CONFIG_CGROUP_NET_PRIO is not set` alongside `# CONFIG_IPVLAN is not set` and `# CONFIG_NET_L3_MASTER_DEV is not set` to keep `net_device.dev_addr` at offset 752.
- `kernel/user_namespace.c`: require `ns_capable(current_user_ns(), CAP_SYS_ADMIN)` in `create_user_ns()` and `unshare_userns()`, returning `-EPERM` to unprivileged callers.
- `scripts/build/build_kernel.sh`: verify pinned SHA-256 digests for `boot-rmx3357-stock-500.img` and `magiskboot`, apply vendor patches idempotently, validate KABI layout invariants and strong `T oplus_touch_set_high_frame_rate`, package stripped `.ko` modules + `depmod` index into `rmx3357-neocore-modules.tar.gz`, repack dual `boot-rmx3357-neocore.img` (SELinux Enforcing) and `boot-rmx3357-neocore-permissive.img` (SELinux Permissive) with `phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`, and generate `SHA256SUMS.txt`.
- `userspace/module/`: add `/system/bin/neocore-modprobe`, stage `update-binary` extraction in `/dev/tmp_rmx3357_neocore_companion_<pid>` before replacing `$MODPATH`, move `power_sync.sh` state files to `/dev/.power_sync_*` with dynamic BT/BTIF IRQ discovery from `/proc/interrupts` and exponential backoff, enable `kernel.unprivileged_bpf_disabled=1` in `service.sh`, and align `module.prop` / `update.json` OTA metadata to `v2026.12.10` (`versionCode=20261210`).
- `.github/workflows/ci.yml`: pin all GitHub Actions, the vendor checkout (`d345e9be`), and the sparse Clang git fallback (`1071abe7`) by commit SHA, verify 64-char SHA-256 digests of `bin/clang` and `bin/ld.lld`, verify fallback release modules against `SHA256SUMS.txt`, run `bash -n` and `shellcheck -s sh` on companion scripts, bundle `rmx3357-neocore-modules.tar.gz` into `rmx3357-neocore-companion.zip` with aligned `YYYYMMDD` `versionCode`, and publish all release assets + `SHA256SUMS.txt`.

### [v2026.11.04] - 2026-11-04

- Restored `ifdef KSU_MANAGER_PACKAGE` in `Kbuild` without a default package name so the kernel verifies only the v2 APK signature (`KSU_NEXT_MANAGER_HASH`) instead of pinning `com.rifsxd.ksunext`.
- Updated `my_actor` in `throne_tracker.c` to match both `base.apk` and `KernelSU.apk`, and switched candidate path copying to `strscpy()`.

### [v2026.10.30] - 2026-10-30

#### In-tree KernelSU-Next v3.4.2 (dev `b427a3f9`, UAPI 5, build `33605`)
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

### [v2026.10.13] - 2026-10-13

#### KernelSU-Next v3.4.1+ (dev `0a77550c`, UAPI 5, build `33333`)
- Updated KernelSU-Next to v3.4.1+ (`0a77550c`) with UAPI v5, scoped descriptors with `EVENT_SERVICES`, deferred `task_work` throne tracking, `kernelsu.block_modules`, ADB-only `su`, and `kernel_umount:1` cmdline lock.

#### BakaSU SELinux hiding and dynamic LSM hooks
- Backported `selinux_hide` to mask SELinux status and custom policy rules.
- Added dynamic symbol resolution (`symbol_resolver.c`) and AArch64 memory patching (`patch_memory.c`, `lsm_hooks.c`) to hook LSM tables without exported `security_hook_heads`.
- Added `adb_root`, APK signature validation (`apk_sign.c`), throne tracker package observer, and `KSU_IOCTL_SET_INIT_PGRP`.

#### VM, ZRAM, UFS 3.1, and toolchain fixes
- Set default `vm_swappiness = 100` and `watermark_scale_factor = 150`.
- Switched default I/O scheduler to `noop` (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`) and removed redundant sysctl overrides from `service.sh`.
- Enabled 64-bit `dex2oat` (`dalvik.vm.dex2oat64.enabled=true`) in `system.prop`.
- Fixed Clang 12 explicit cast and signedness warnings in `eas_plus.c`, `hybridswap_stats.c`, and `kernel/sysctl.c`.

#### Diagnostics, Ramoops, USB serial console, and `Image.gz`
- Enabled `CONFIG_SECURITY_SELINUX_BOOTPARAM=y` and unmasked `CONFIG_PSTORE_RAM=y` for persistent Ramoops crash logging across warm reboots via MediaTek `mboot_params`.
- Enabled `CONFIG_USB_SERIAL_CONSOLE=y`, Android ConfigFS serial (`CONFIG_USB_CONFIGFS_SERIAL=y`, `CONFIG_U_SERIAL_CONSOLE=y`), loadable `g_serial.ko` (`CONFIG_USB_G_SERIAL=m`), `CONFIG_PRINTK_TIME=y`, and `CONFIG_DYNAMIC_DEBUG=y`.
- Packaged raw compressed `Image.gz` alongside `boot.img` for AnyKernel3 installers and manual repacking.

### [v2026.10.04] - 2026-10-04

- Reported 4500 mAh dual-cell design capacity (`charge_full_design`) and enabled OPlus Smart Charge SOH (`smart_chg_soh_support`).
- Enabled MT6359/MT6359P DLPT low-battery throttling at `bat_percent_limit=15` to guard against voltage droop below 3.4 V; fixed PPM v3 budget handling that stalled CPU power at 600 mW (clamping Little to 1.625 GHz, Mid to 1.985 GHz, Prime to 2.141 GHz with 8 cores active); coordinated `cpufreq_schedutil` with `ppm_low_bat_throttle_active`.
- Cached and restored 360 Hz touch sampling across screen blank/unblank cycles in the vendor touchpanel driver.
- Switched `walt_suspend()` to `ktime_get_mono_fast_ns()` to eliminate timekeeping `WARN_ON` lockups.
- Silenced MediaTek gen4m Wi-Fi debug masks via `/proc/net/wlan/dbgLevel` in `service.sh`.

### [v2026.09.27] - 2026-09-27

- Resolved a `sugov_update_shared+0x160` data abort triggered by MediaTek PPM dynamic core offlining during deep sleep:
  - Moved `WRITE_ONCE(sg_cpu->sg_policy, NULL)` after `synchronize_sched()` in `sugov_stop()`, added early NULL guards in `sugov_update_shared()` and `sugov_update_single()`, passed validated `sg_policy` to `sugov_next_freq_shared()`, and moved `sugov_notify_eeff_cap_changed()` out from under `sched_profile_mutex` in `apply_sched_power_profile()`.

### [v2026.09.26] - 2026-09-26

- Removed in-tree ZeroMount (`fs/zeromount.c`, `fs/namei.c`, `fs/open.c`) and restored standard Linux VFS because inline path interception broke POSIX file locks and SQLite WAL `-wal`/`-shm` mappings. Systemless overlays moved to userspace ([Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) and [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)).
- Updated `kernel/sched/cpufreq_schedutil.c` and `kernel/sched/cpufreq_schedutil_plus.c` with lockless per-cluster ceilings (`sched_power_profile`) and `CPUFREQ_RELATION_H` lookup under `CONFIG_NONLINEAR_FREQ_CTL=y`:
  - `0` Super Power Saving: Little 1.625 GHz @ 906 mV, Mid 1.855 GHz @ 900 mV (offlined via PPM), Prime 1.998 GHz @ 875 mV; `1` Power Saving: Little 1.625 GHz @ 906 mV, Mid 1.985 GHz @ 950 mV, Prime 2.141 GHz @ 900 mV; `2` Balanced: Little 1.800 GHz @ 950 mV, Mid 2.354 GHz @ 1000 mV, Prime 2.463 GHz @ 956 mV; `3` GT Mode: uncapped `2000 / 2600 / 3000 MHz`. Up-rate limits set to `1000 / 1000 / 500 / 250 µs` across profiles 0–3, down-rate limits to `20–30 ms`.
- Switched system timer frequency to `CONFIG_HZ=360` ($1000 / 360 \approx 2.777\text{ ms}$ tick, aligning 3 ticks per 120 Hz frame and 6 ticks per 60 Hz frame).
- Filtered touch boost in `drivers/input/input.c` to `EV_ABS` (`BTN_TOUCH` or `INPUT_PROP_DIRECT`) with `atomic_long_cmpxchg()` 60 ms debounce and 35 ms Oplus EAS boost.
- Replaced RNDIS with USB CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`), fixed Qdisc `dev_requeue_skb` UAF in `u_ether.c` by freeing skb and returning `NETDEV_TX_OK`, and cancelled `hrtimer` before netdev teardown.
- Stabilized SuSFS v1.5.5: added `drop_super(s)` in `fs/statfs.c:vfs_ustat()`, initialized all `generic_fillattr()` fields before spoofing, converted hash tables to RCU, moved `kern_path` / `GFP_KERNEL` out of spinlocks, and gated `prctl`/`reboot` supercalls on `current_uid().val == 0`.
- Integrated KernelSU-Next v3.4.0-legacy (`CONFIG_KSU_MANUAL_HOOK=y`), fixed `ksu_try_umount()` mount validation, gated `TASK_STRUCT_NON_ROOT_USER_APP_PROC` to `new_uid >= 10000`, and wired `ksu_handle_slow_avc_audit()` into SELinux AVC.
- Restored `cubic` + `fq_codel`, disabled `CONFIG_NFS_FS`, enabled `CONFIG_CIFS=y`, and tuned UFS 3.1 queue depth to 256.
- Updated `rmx3357-neocore-companion`: added `:cy` mask to `inotifyd` in `power_sync.sh`, moved ART Dalvik VM properties to `system.prop`, and replaced forked loops with shell built-ins for Bluetooth affinity.

---

<a name="русский"></a>
## Русский

### [Unreleased]

#### KernelSU-Next, BakaSU и SuSFS
- `KernelSU-Next/kernel/Kbuild`: значение `KSU_VERSION_FALLBACK` (`33355`) синхронизировано с `KernelSU_Next_v3.4.2_33355-release.apk`, чтобы менеджер и модули получали единый код версии.
- `KernelSU-Next/kernel/core/init.c`: убраны дублирующиеся вызовы `ksu_selinux_hide_init()` и `ksu_selinux_hide_exit()`, уже выполняющиеся из `hook_manager.c`.
- `KernelSU-Next/kernel/feature/adb_root.c`: перехват `execve` для `adb_root` ограничен `init_user_ns`, root/init-правами и точным путём `/apex/com.android.adbd/bin/adbd`; число читаемых элементов `envp` ограничено `kMaxEnvCount` (`4096`); `ksu_adb_root_should_hide_context()` переведена на `strnstr()` с проверкой длины.
- `KernelSU-Next/kernel/feature/selinux_hide.c`: публикация `fake_state.ss` через `rcu_assign_pointer()`, инициализация `policy_rwlock`, чтение под `rcu_read_lock()` с `GFP_ATOMIC` и проверкой `SIMPLE_TRANSACTION_LIMIT`, отложенная установка и снятие хука `sel_handle_status_ops.open`, сохранение резервных `policydb`/`sidtab` до установки всех хуков, а также снятие хуков и `synchronize_rcu()` перед освобождением `old_ss`.
- `KernelSU-Next/kernel/hook/arm64/patch_memory.c`: проверка `pud_sect()` до `pud_bad()` в `phys_from_virt()` и удаление лишних `pr_info`/`pr_err`.
- `KernelSU-Next/kernel/hook/lsm_hooks.c`: снимок имени дентри через `take_dentry_name_snapshot()` в `is_ksud_dentry()` и `ksu_key_permission()`; удалена неиспользуемая заглушка `ksu_inode_permission()`.
- `KernelSU-Next/kernel/manager/apk_sign.c`: проверка всех возвращаемых размеров `ksu_kernel_read_compat()`, границ `u64` без переполнения, смещений EOCD / APK Sig Block 42 и полного разбора блока подписи против скрытия v3/v3.1-подписей.
- `KernelSU-Next/kernel/manager/throne_tracker.c`: сбор до 2 кандидатов APK (`base.apk`, `KernelSU.apk`, включая записи `DT_UNKNOWN`) на каталог с проверкой подписи после `iterate_dir()`; защита `throne_data` спинлоком `throne_data_lock`.
- `KernelSU-Next/kernel/policy/allowlist.c`, `app_profile.c`: синхронизация `allow_list_arr` через `allow_list_arr_lock` (`spin_lock_irqsave`) и установка `BIT_ULL(CAP_DAC_READ_SEARCH)` в `escape_with_root_profile()`.
- `KernelSU-Next/kernel/selinux/rules.c`: замена костыля с RT-приоритетом и `set_cpus_allowed_ptr()` на клонирование и правку вне блокировки (`ksu_policydb_mutex` + `ksu_dup_policydb()`) с атомарным `memcpy`-обменом под `write_lock_irq()`.
- `KernelSU-Next/kernel/{runtime/ksud_integration.c,policy/app_profile.c,selinux/sepolicy.c}`: перенесены три исправления из апстрима `legacy`: убрана проверка `short_name` в `is_init_rc()` для совпадения bind-смонтированного `init.rc` по разрешённому пути, добавлен возврат `-ENOMEM` при сбое `set_cred_ucounts()` в `escape_with_root_profile()` (5.14+), добавлен `KSU_SEPOL_GFP` и отложено обновление `symtab`/`nprim` до завершения аллокации массивов с очисткой частичных `flex_array`/`key`/`type` при ошибке в `add_type()`.
- `KernelSU-Next/kernel/supercall/dispatch.c`, `supercall.c`: перевод буфера allowlist на `kvmalloc_array()` / `kvfree()`, копирование `KSU_UMOUNT_GETLIST` вне `mount_list_lock`, а также добавление `spoof_uname_lock` + `uts_sem` и возврат `-EFAULT` при ошибках в `ksu_handle_sys_reboot()`.
- `fs/namei.c`, `fs/namespace.c`, `fs/proc/fd.c`, `fs/proc/task_mmu.c`, `fs/statfs.c`, `fs/susfs.c`: пропуск открытых файлов (`FMODE_OPENED`) в `lookup_open()`; регистрация скрытия bind-mount только при `!err`; чтение `mnt_id` под `rcu_read_lock()` в `proc/fd.c`; ограничение подмены `INODE_STATE_SUS_KSTAT` в `maps` процессами с `TASK_STRUCT_NON_ROOT_USER_APP_PROC`; фиксация родительского монтирования в `vfs_statfs()` через `legitimize_mnt()` и `dget()`; перенос обновления `SUS_PATH_HLIST` / `OPEN_REDIRECT_HLIST` за аллокацию `GFP_KERNEL`; замена `fake_cmdline_or_bootconfig` через RCU; проверка возвратов `copy_to_user` / `copy_from_user` и смещений полей в `susfs_handle_reboot()`.

#### Планировщик, питание, тачскрин и USB
- `kernel/sched/cpufreq_schedutil.c`: отложенное выполнение `power_profile_store()` через `sched_profile_work` во избежание дедлока на `attr_set->update_lock`; блокировка `policy->rwsem` через `cpufreq_cpu_get()` в `sugov_notify_eeff_cap_changed()`; быстрый выход из `sugov_apply_eeff_cap()` при `freq <= cap`; обновление задержек при включении оффлайн-кластера в `sugov_start()` через `sugov_profile_rate_limits()`; очистка `sg_cpu->sg_policy` перед `synchronize_sched()` в `sugov_stop()`.
- `kernel/sched/rt.c`: исправление целочисленного округления `sysctl_sched_rr_timeslice` при `CONFIG_HZ=360` (`(MSEC_PER_SEC * RR_TIMESLICE) / HZ`).
- `drivers/input/input.c`: учёт владения бустом (`touch_boost_own_input`, `touch_boost_own_scene`, `touch_boost_deadline_ms`) под `touch_boost_lock` для сохранения активного вендорного буста ORMS.
- `scripts/build/patches/0003-vendor-touchpanel-persist-360hz-on-resume.patch`: чтение/запись `g_tp` через `READ_ONCE`/`WRITE_ONCE`, пропуск записи по I2C в `oplus_touch_set_high_frame_rate()` во сне и при прошивке контроллера, блокировка `ts->mutex` при инициализации.
- `drivers/misc/mediatek/pmic/mt6359/v1/pmic_throttling_dlpt.c`, `mt6359p/v1/pmic_throttling_dlpt.c`: защита переходов `bat_percent_notify` спинлоком `bat_percent_notify_spinlock`, дренирование отложенных уведомлений в цикле и выход из троттлинга при `mtk_bat_percent_limit == 0`.
- `drivers/misc/mediatek/base/power/ppm_v3/src/mtk_ppm_policy_pwr_thro.c`: раздельный учёт бюджетов `bat_per`, `bat_oc` и `low_bat` через `ppm_pwrthro_effective_budget()` (минимальный ненулевой лимит) и инициализация лимитов кластеров до регистрации политики.
- `drivers/power/supply/{mediatek/battery/mtk_battery.c,mediatek/battery_common.c,mtk_battery.c}`, `charger_type.h`: запись через `WRITE_ONCE` в `batt_design_capacity_mah_set()` и предварительное объявление `struct device`.
- `drivers/usb/gadget/function/f_ncm.c`, `u_ether.c`, `drivers/usb/host/xhci-mtk.c`: обновление `ncm->netdev` через `WRITE_ONCE`, отмена `task_timer` и очистка отложенных TX skb в `ncm_set_alt()` / `ncm_disable()`, защита псевдонима `rndis` условием `#if !IS_ENABLED(CONFIG_USB_CONFIGFS_RNDIS)`, освобождение `req->context`/`req->buf` при отключении в `tx_complete()`, зануление `proc_files[idx]` после `proc_remove()`.
- `mm/damon/core.c`, `scripts/mkcompile_h`: добавлен `<linux/sched/task.h>` и кавычки для шаблона grep `' version '`.

#### Усиление конфигурации, сборка, модуль-компаньон и CI
- `arch/arm64/configs/custom_rmx3357.config`: включены `CONFIG_NF_TABLES`, `CONFIG_NFT_*`, `CONFIG_NF_FLOW_TABLE`, `CONFIG_NFT_FLOW_OFFLOAD`, `CONFIG_BLK_WBT_SQ`, `CONFIG_CGROUP_PIDS`, `CONFIG_CFS_BANDWIDTH`, `CONFIG_NETFILTER_XT_MATCH_ADDRTYPE` и `CONFIG_TMPFS_POSIX_ACL`; явно отключён `CONFIG_CGROUP_NET_PRIO` вместе с `CONFIG_IPVLAN` и `CONFIG_NET_L3_MASTER_DEV` для сохранения смещения `net_device.dev_addr` (752 байта).
- `kernel/user_namespace.c`: требование `ns_capable(current_user_ns(), CAP_SYS_ADMIN)` в `create_user_ns()` и `unshare_userns()` с возвратом `-EPERM` непривилегированным процессам.
- `scripts/build/build_kernel.sh`: сверка SHA-256 образов `boot-rmx3357-stock-500.img` и `magiskboot`, идемпотентное наложение вендорных патчей, проверка KABI-структур и сильного символа `T oplus_touch_set_high_frame_rate`, упаковка очищенных модулей `.ko` и индекса `depmod` в `rmx3357-neocore-modules.tar.gz`, сборка пары образов `boot-rmx3357-neocore.img` (SELinux Enforcing) и `boot-rmx3357-neocore-permissive.img` (SELinux Permissive) с параметрами `phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1` и генерация `SHA256SUMS.txt`.
- `userspace/module/`: добавлена утилита `/system/bin/neocore-modprobe`, стейджинг распаковки в `update-binary` через `/dev/tmp_rmx3357_neocore_companion_<pid>` до очистки `$MODPATH`, перенос файлов состояния `power_sync.sh` в `/dev/.power_sync_*` с динамическим поиском IRQ BT/BTIF в `/proc/interrupts` и экспоненциальным отступом при сбоях, включение `kernel.unprivileged_bpf_disabled=1` в `service.sh`, обновление `module.prop` / `update.json` до `v2026.12.10` (`versionCode=20261210`).
- `.github/workflows/ci.yml`: фиксация всех GitHub Actions, вендорного дерева (`d345e9be`) и git-fallback для Clang (`1071abe7`) по SHA коммитов, сверка 64-символьных SHA-256 бинарников `bin/clang` и `bin/ld.lld`, проверка fallback-модулей по `SHA256SUMS.txt`, линтинг скриптов через `bash -n` и `shellcheck -s sh`, включение `rmx3357-neocore-modules.tar.gz` в `rmx3357-neocore-companion.zip` с синхронизацией `versionCode` по формату `YYYYMMDD`, публикация всех артефактов и `SHA256SUMS.txt`.

### [v2026.11.04] - 04.11.2026

- В `Kbuild` возвращён `ifdef KSU_MANAGER_PACKAGE` без значения по умолчанию: ядро проверяет только подпись APK v2 (`KSU_NEXT_MANAGER_HASH`) без привязки к `com.rifsxd.ksunext`.
- В `throne_tracker.c` функция `my_actor` проверяет `KernelSU.apk` наряду с `base.apk`, копирование пути переведено на `strscpy()`.

### [v2026.10.30] - 30.10.2026

#### Обновление KernelSU-Next до v3.4.2 (dev `b427a3f9`, UAPI 5, сборка `33605`)
- Синхронизация с веткой dev (`b427a3f9`) и возврат объявления протокола UAPI v5 для совместимости с Manager v3.4.2.
- Отмена жёсткой привязки имени пакета (`KSU_MANAGER_PACKAGE`) в сборочных файлах и ядре.
- Добавлен ioctl `KSU_IOCTL_LOOKUP_SYMBOLS` (`#22`) и пакетный бинарный поиск по `kallsyms` (`ksu_lookup_kernel_symbols`).
- Сохранены макросы `#define` для кодов ioctl и констант UAPI ради совместимости с `switch`/`case` в C.
- Усилена проверка `is_init_rc()`: фильтр по имени `init.rc` до вызова `d_path()` и проверка `dentry` на NULL.
- Устранён UAF при освобождении меток `fsnotify` в `pkg_observer` через `.free_mark = ksu_free_mark` и `fsnotify_wait_marks_destroyed()`.
- Переключение пространств имён в `su_mount_ns` (`setns`, `unshare`) переведено на общий хелпер `ksyscall`.
- Подключён раннер `preinit` с заглушками `KSU_NO_PREINIT` для деревьев без установленных заголовков UAPI.
- Возврат `false` при ошибке `kern_path()` в `throne_tracker`, чтобы счётчик попыток не сгорал до монтирования `/data`.
- Сохранено 16-байтовое выравнивание стека ARM64 с запасом 256 байт в `userspace_stack_buffer()`.
- Добавлена подстановка `androidboot.selinux=permissive enforcing=0` в cmdline при перепаковке `boot.img` для обхода паники Phoenix Watchdog.

### [v2026.10.13] - 13.10.2026

#### Обновление KernelSU-Next до v3.4.1+ (dev `0a77550c`, UAPI 5, сборка `33333`)
- Обновление KernelSU-Next до `0a77550c` (UAPI v5), поддержка изолированных дескрипторов с `EVENT_SERVICES`, отложенный поиск менеджера через `task_work`, `kernelsu.block_modules`, ограничение `su` сессиями ADB и фиксация `kernel_umount:1` через cmdline.

#### Скрытие SELinux и динамические LSM-хуки (BakaSU)
- Бэкпортирован `selinux_hide` для сокрытия статуса SELinux и добавленных правил политики.
- Добавлены динамический резолвер символов (`symbol_resolver.c`) и патчер памяти AArch64 (`patch_memory.c`, `lsm_hooks.c`) для перехвата таблиц LSM без экспорта `security_hook_heads`.
- Поддержка `adb_root`, проверка сертификата менеджера (`apk_sign.c`), отслеживание пакетов (throne tracker) и перенос сессий в группу процессов init (`KSU_IOCTL_SET_INIT_PGRP`).

#### Виртуальная память, ZRAM, UFS 3.1 и Clang 12
- Установлены значения по умолчанию `vm_swappiness = 100` и `watermark_scale_factor = 150`.
- Выбран планировщик ввода-вывода `noop` (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`), из `service.sh` убраны дублирующие вызовы sysctl.
- Включена 64-битная компиляция `dex2oat` (`dalvik.vm.dex2oat64.enabled=true`) в `system.prop`.
- Исправлены предупреждения Clang 12 о типах и знаковости в `eas_plus.c`, `hybridswap_stats.c` и `kernel/sysctl.c`.

#### Диагностика, Ramoops, USB-консоль и `Image.gz`
- Включены `CONFIG_SECURITY_SELINUX_BOOTPARAM=y` и `CONFIG_PSTORE_RAM=y` для сохранения дампов паник и `dmesg` в Ramoops при тёплой перезагрузке через MediaTek `mboot_params`.
- Включены `CONFIG_USB_SERIAL_CONSOLE=y`, виртуальный COM-порт Android ConfigFS (`CONFIG_USB_CONFIGFS_SERIAL=y`, `CONFIG_U_SERIAL_CONSOLE=y`), модуль `g_serial.ko` (`CONFIG_USB_G_SERIAL=m`), `CONFIG_PRINTK_TIME=y` и `CONFIG_DYNAMIC_DEBUG=y`.
- В сборочный скрипт и CI добавлена выгрузка чистого `Image.gz` для установщиков AnyKernel3 и ручной перепаковки.

### [v2026.10.04] - 04.10.2026

- Включена передача паспортной ёмкости 4500 мА·ч (`charge_full_design`) и узлов OPlus Smart Charge SOH (`smart_chg_soh_support`).
- Настроено ограничение частот через DLPT на PMIC MT6359/MT6359P (порог `bat_percent_limit=15`) для защиты от просадки ниже 3.4 В; исправлена ошибка MediaTek PPM v3, снижавшая бюджет CPU до 600 мВт (ограничение Little 1.625 ГГц, Mid 1.985 ГГц, Prime 2.141 ГГц при 8 активных ядрах); `cpufreq_schedutil` связан с `ppm_low_bat_throttle_active`.
- Реализовано кэширование и восстановление частоты опроса тачскрина 360 Гц при выходе из сна в драйвере ядра.
- Перевод замера времени в `walt_suspend()` на `ktime_get_mono_fast_ns()` для устранения предупреждений `WARN_ON`.
- Глушение отладочных масок MediaTek gen4m Wi-Fi через `/proc/net/wlan/dbgLevel` в `service.sh`.

### [v2026.09.27] - 27.09.2026

- Устранена паника ядра (`sugov_update_shared+0x160` data abort) при отключении средних ядер подсистемой MediaTek PPM в глубоком сне:
  - В `sugov_stop()` обнуление `WRITE_ONCE(sg_cpu->sg_policy, NULL)` перенесено за `synchronize_sched()`, добавлены ранние проверки на NULL в `sugov_update_shared()` и `sugov_update_single()`, в `sugov_next_freq_shared()` передаётся проверенный указатель `sg_policy`, а вызов `sugov_notify_eeff_cap_changed()` в `apply_sched_power_profile()` вынесен за `mutex_unlock(&sched_profile_mutex)`.

### [v2026.09.26] - 26.09.2026

- Удалён драйвер ZeroMount и связанные хуки VFS (`fs/zeromount.c`, `fs/namei.c`, `fs/open.c`), нарушавшие блокировки POSIX и журналы SQLite WAL (`-wal` / `-shm`). Системлесс-монтирование перенесено в пространство пользователя ([Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) и [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)).
- Обновлены `kernel/sched/cpufreq_schedutil.c` и `kernel/sched/cpufreq_schedutil_plus.c` с lockless-потолками кластеров (`sched_power_profile`) и `CPUFREQ_RELATION_H` при `CONFIG_NONLINEAR_FREQ_CTL=y`:
  - `0` Суперэнергосбережение: Little 1.625 ГГц @ 906 мВ, Mid 1.855 ГГц @ 900 мВ (отключаются через PPM), Prime 1.998 ГГц @ 875 мВ; `1` Энергосбережение: Little 1.625 ГГц @ 906 мВ, Mid 1.985 ГГц @ 950 мВ, Prime 2.141 ГГц @ 900 мВ; `2` Баланс: Little 1.800 ГГц @ 950 мВ, Mid 2.354 ГГц @ 1000 мВ, Prime 2.463 ГГц @ 956 мВ; `3` Режим GT: сняты ограничения (`2000 / 2600 / 3000 МГц`). Задержка роста частоты выставлена в `1000 / 1000 / 500 / 250 мкс` для профилей 0–3, задержка сброса — `20–30 мс`.
- Частота системного таймера переведена на `CONFIG_HZ=360` (период $1000 / 360 \approx 2.777\text{ мс}$: 3 тика на кадр 120 Гц и 6 тиков на кадр 60 Гц).
- Тач-буст в `drivers/input/input.c` ограничен событиями `EV_ABS` (`BTN_TOUCH` или `INPUT_PROP_DIRECT`) с атомарным дебаунсом 60 мс (`atomic_long_cmpxchg()`) и 35-мс бустом Oplus EAS.
- Протокол RNDIS заменён на USB CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`), исправлен UAF в `u_ether.c` при переполнении очереди (освобождение skb и возврат `NETDEV_TX_OK`), добавлена отмена `hrtimer` до удаления сетевого интерфейса.
- Стабилизирована подсистема SuSFS v1.5.5: добавлен `drop_super(s)` в `fs/statfs.c:vfs_ustat()`, заполнены все поля `generic_fillattr()` до подмены, хэш-таблицы переведены на RCU, вызовы `kern_path` и `GFP_KERNEL` вынесены из спинлоков, суперколлы `prctl`/`reboot` ограничены `current_uid().val == 0`.
- Интегрирован KernelSU-Next v3.4.0-legacy (`CONFIG_KSU_MANUAL_HOOK=y`), исправлена валидация путей в `ksu_try_umount()`, флаг `TASK_STRUCT_NON_ROOT_USER_APP_PROC` ограничен UID `>= 10000`, `ksu_handle_slow_avc_audit()` подключён к AVC SELinux.
- Восстановлены `cubic` + `fq_codel`, отключён `CONFIG_NFS_FS`, включён `CONFIG_CIFS=y`, глубина очереди UFS 3.1 увеличена до 256.
- В модуле `rmx3357-neocore-companion` добавлена маска `:cy` для `inotifyd` в `power_sync.sh`, настройки кучи ART вынесены в `system.prop`, а привязка потоков Bluetooth переведена на встроенные конструкции оболочки без форков.
