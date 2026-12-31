# Catatan Perubahan

[🇺🇸 English](CHANGELOG.md) | [🇷🇺 Русский](CHANGELOG-ru.md) | [🇨🇳 中文](CHANGELOG-zh.md) | [🇮🇩 Bahasa Indonesia](CHANGELOG-id.md)

## [Unreleased]

### Kompresi (zram) dan jaringan
- Backport `lzo-rle` dan jalur cepat ARM64 64-bit LZO dengan penegakan batas `dst` Crypto API serta penjaga `ir < limit` pada pemindai nol.
- Menambahkan kompresor 4 KB non-delta `lz4kd` (`CONFIG_CRYPTO_LZ4KD=y`) dengan perbaikan UB `memcpy` tumpang tindih, jalur cepat offset pendek, dan validasi `dst`.
- Backport kompresor/dekompresor LZ4 v1.10.0 (`lib/lz4/lz4_v110.*`).
- Memperbaiki UB basis null `zstd` (`lib/zstd/compress.c`) dan mewajibkan keluaran penuh `PAGE_SIZE` pada `zcomp_decompress()`.
- Menambahkan harness ASan/UBSan mandiri (`tools/testing/neocore/zram_algos_test.c` dan `zram_shim/`).
- Mengaktifkan ekspresi `nf_tables` yang kurang di `arch/arm64/configs/custom_rmx3357.config` (`CONFIG_NFT_DUP_IPV4`, `CONFIG_NFT_DUP_IPV6`, `CONFIG_NFT_DUP_NETDEV`, `CONFIG_NFT_FWD_NETDEV`, `CONFIG_NFT_OSF`, `CONFIG_NFT_TUNNEL`).

### KernelSU-Next, SuSFS, layar, layar sentuh, dan daya
- Memperbarui versi fallback KernelSU-Next ke `v3.5.0` / `33808` (`30000 + 3808` commit pada tag `v3.5.0`), mem-port UID policy snapshots (`policy/uid_policy.{c,h}`, `KSU_IOCTL_GET_UID_POLICY_SNAPSHOT`, `KSU_IOCTL_GET_UID_POLICY_EVENT_FD`), menaikkan `KERNEL_SU_UAPI_VERSION` ke `7`, dan mem-backport perbaikan `legacy` (`require_load_policy_perm()`, `pr_warn_ratelimited()`, penghentian pencarian kallsyms tepat, pemindaian ulang saat penggantian manajer, `READ_ONCE`/`WRITE_ONCE` `ksu_manager_appid`, `ksu_execveat_hook = false` saat late-load, serta penjaga `ksu_observer_exit()`).
- Menjaga `susfs_spoof_uname()` dengan static branch `susfs_uname_spoof_active` di `sys_newuname()`; menyerialisasi `selinux_hide_enabled` dan menginisialisasi `fake_status`; melaporkan akhiran `init.rc` di `newfstat`.
- Backport `close_range` untuk ARM64/compat; memperkuat reclaim MM, helper namespace, GCE client MTK DRM, nanohub, `mtk-vcodec`, regulator `imgsensor`, `imx355`, pembatalan `infrared_power_work`/OC, dan kunci pengecekan UID `oplus_connectivity_sla` / `oplus_score`.
- Menyetel batas laju per-cluster `schedutil` (`1000-2000-3000`/`15-10-10`, `1000-2000-2500`/`15-10-10`, `500-1500-2000`/`15-12-12`, `250-250-250`/`30-30-30`), melindungi parkir inti PPM, membatasi boost floor, dan menambah stub `set_ui_ctrl`.
- Menambahkan `FLASH_IOC_SET_TORCH_RAW` 31 langkah MT6360, gating dual-ALS, soft-start gelap, batas PT daya rendah, dan serialisasi kesalahan torch/strobe.
- Menambahkan jalur cepat `ON->DOZE`, `DISPLAY_P3` `lcm_color_mode`, dan `seed_mode` pada `ams643ye01`; mendukung bentuk gelombang sentuhan lembut AW8697 0832.
- Menjaga perangkat USB configfs Android tetap aktif saat teardown gadget; menambahkan `0005-vendor-charger-real-fcc-and-cycle-count.patch` dan `0009-vendor-touchpanel-preserve-high-frame-in-game-mode.patch`.
- Menyerahkan sinkronisasi profil ke daemon bawaan `/system_ext/bin/neocore-power-sync` bila dideklarasikan di `init.rmx3357_defaults.rc`; membaca `sched_power_profile` dengan `cat` di `power_sync.sh`.

### Catatan cabang ColorOS 17 (`coloros-17`)
- Berbeda dari `main`, `arch/arm64/configs/release_rmx3357.config` menyetel `# CONFIG_DYNAMIC_DEBUG is not set` (menggunakan stub MT6893 `__dynamic_pr_debug` `0x44b1d426` di `kernel/printk/printk.c`) dan `kernel/module.c` menegakkan pemeriksaan CRC `CONFIG_MODVERSIONS` secara ketat.
- Menambahkan driver konektivitas MT6893 bawaan dengan pengerasan BTIF (waitq berbasis `seq` dan batas drain), prediktor `open_xgf` bawaan, jembatan SchedAssist `/proc/oplus_binder/ux_flag` (`0660 root:system`), kompatibilitas `uname` `5.10.246` (`override_release()` dan `coloros17_bpf_service()` di balik `neocore.coloros17_bpf`), `CONFIG_BLK_CGROUP=y`, serta patch vendor `0004`, `0006`, `0007`, `0008`.
- Menghapus penulisan `persist.sys.hans.enable` dan `sys.hans.enable` dari `userspace/module/service.sh`.

## [v2026.12.23] - 2026-12-23

### KernelSU-Next, BakaSU, dan SuSFS
- `KernelSU-Next/kernel/Kbuild`: menyelaraskan `KSU_VERSION_FALLBACK` (`33355`) dengan `KernelSU_Next_v3.4.2_33355-release.apk` agar Manager dan modul membaca kode versi yang sama.
- `KernelSU-Next/kernel/core/init.c`: menghapus panggilan duplikat `ksu_selinux_hide_init()` dan `ksu_selinux_hide_exit()` yang sudah dijalankan dari `hook_manager.c`.
- `KernelSU-Next/kernel/feature/adb_root.c`: membatasi intersepsi `execve` `adb_root` pada `init_user_ns`, kredensial root/init, dan jalur persis `/apex/com.android.adbd/bin/adbd`; membatasi pembacaan `envp` pada `kMaxEnvCount` (`4096`); mengganti ke `strnstr()` dengan batas panjang.
- `KernelSU-Next/kernel/feature/selinux_hide.c`: mempublikasikan `fake_state.ss` dengan `rcu_assign_pointer()`, menginisialisasi `policy_rwlock`, membaca di bawah `rcu_read_lock()` dengan `GFP_ATOMIC` dan pemeriksaan `SIMPLE_TRANSACTION_LIMIT`, menunda pemasangan hook `sel_handle_status_ops.open` hingga alokasi selesai dan memulihkannya saat lepas, menyimpan cadangan `policydb`/`sidtab`, serta melepas hook dan `synchronize_rcu()` sebelum membebaskan `old_ss`.
- `KernelSU-Next/kernel/hook/arm64/patch_memory.c`: memeriksa `pud_sect()` sebelum `pud_bad()` di `phys_from_virt()` dan menghapus log `pr_info`/`pr_err` berlebih.
- `KernelSU-Next/kernel/hook/lsm_hooks.c`: mengambil snapshot nama dentry dengan `take_dentry_name_snapshot()` di `is_ksud_dentry()` dan `ksu_key_permission()`; menghapus stub `ksu_inode_permission()` yang tidak terpakai.
- `KernelSU-Next/kernel/manager/apk_sign.c`: memvalidasi seluruh jumlah byte `ksu_kernel_read_compat()`, batas `u64` tanpa overflow, offset EOCD / APK Sig Block 42, serta pembacaan penuh blok tanda tangan agar entri tambahan tidak menyembunyikan tanda tangan v3/v3.1.
- `KernelSU-Next/kernel/manager/throne_tracker.c`: mengumpulkan hingga 2 kandidat APK (`base.apk`, `KernelSU.apk`, termasuk `DT_UNKNOWN`) per direktori dan memverifikasi tanda tangan setelah `iterate_dir()`; melindungi `throne_data` dengan `throne_data_lock`.
- `KernelSU-Next/kernel/policy/allowlist.c`, `app_profile.c`: menyinkronkan `allow_list_arr` dengan `allow_list_arr_lock` (`spin_lock_irqsave`) dan menyetel `BIT_ULL(CAP_DAC_READ_SEARCH)` di `escape_with_root_profile()`.
- `KernelSU-Next/kernel/selinux/rules.c`: mengganti peningkatan prioritas RT dan workaround `set_cpus_allowed_ptr()` dengan kloning-modifikasi tanpa kunci (`ksu_policydb_mutex` + `ksu_dup_policydb()`) dan pertukaran `memcpy` murni di bawah `write_lock_irq()`.
- `KernelSU-Next/kernel/{runtime/ksud_integration.c,policy/app_profile.c,selinux/sepolicy.c}`: mengambil tiga perbaikan dari upstream `legacy`: menghapus pemeriksaan `short_name` di `is_init_rc()`, mengembalikan `-ENOMEM` saat `set_cred_ucounts()` gagal di `escape_with_root_profile()` (5.14+), dan menambahkan `KSU_SEPOL_GFP` sembari menunda pembaruan `symtab`/`nprim` hingga alokasi array selesai di `add_type()`.
- `KernelSU-Next/kernel/supercall/dispatch.c`, `supercall.c`: mengalokasikan buffer allowlist dengan `kvmalloc_array()` / `kvfree()`, menyalin `KSU_UMOUNT_GETLIST` di luar `mount_list_lock`, serta menambahkan `spoof_uname_lock` + `uts_sem` dan pengembalian `-EFAULT` di `ksu_handle_sys_reboot()`.
- `fs/namei.c`, `fs/namespace.c`, `fs/proc/fd.c`, `fs/proc/task_mmu.c`, `fs/statfs.c`, `fs/susfs.c`: melewati berkas `FMODE_OPENED` di `lookup_open()`; membatasi penyembunyian/umount bind-mount pada `!err`; menyelesaikan `mnt_id` di bawah `rcu_read_lock()`; membatasi spoofing `INODE_STATE_SUS_KSTAT` di `maps` untuk `TASK_STRUCT_NON_ROOT_USER_APP_PROC`; mem-pin parent mount di `vfs_statfs()` via `legitimize_mnt()` + `dget()`; menunda pembaruan `SUS_PATH_HLIST`/`OPEN_REDIRECT_HLIST` setelah alokasi `GFP_KERNEL`; menukar `fake_cmdline_or_bootconfig` di bawah RCU; memeriksa hasil `copy_to_user`/`copy_from_user` di `susfs_handle_reboot()`.

### Kontainer, KABI, dan kompatibilitas VINTF
- `arch/arm64/configs/custom_rmx3357.config`: mengaktifkan `CONFIG_SYSVIPC`, `CONFIG_IP6_NF_NAT`, `CONFIG_IP6_NF_TARGET_MASQUERADE`, `CONFIG_NETFILTER_XT_SET`, `CONFIG_NETFILTER_XT_TARGET_LOG=y` (diubah dari `=m`), `CONFIG_NETFILTER_XT_TARGET_CHECKSUM`, `CONFIG_AUTOFS_FS`, `CONFIG_FANOTIFY`, dan `CONFIG_CGROUP_NET_CLASSID` untuk Droidspaces, LXC, Docker, dan Podman (systemd ≤ 257). Membiarkan `# CONFIG_FHANDLE is not set` untuk VINTF Android 13 dan `# CONFIG_CGROUP_NET_PRIO is not set` untuk KABI `net_device`.
- `arch/arm64/configs/release_rmx3357.config`: mempertahankan `CONFIG_DYNAMIC_DEBUG=y` karena modul vendor Realme/MediaTek mengimpor `__dynamic_pr_debug`.
- `include/linux/sched.h`: memindahkan `sysvsem` dan `sysvshm` ke ekor `struct task_struct` pada `CONFIG_ARM64` di bawah `!defined(__GENKSYMS__)` agar `task_struct.thread == 3168` dan CRC genksyms tetap terjaga.
- `kernel/cgroup/cgroup.c`: menambahkan `cgroup_noprefix_link_name()` untuk menjaga symlink berawalan subsistem pada mount `CGRP_ROOT_NOPREFIX`, memeriksa `IS_ERR()` sebelum `cfile->kn`, dan menghapus symlink di `cgroup_rm_file()`.
- `kernel/Makefile`: menyembunyikan `CONFIG_SYSVIPC` dan `CONFIG_IP6_NF_NAT` di `config_data.gz` (`/proc/config.gz`) lewat `cmd_ikconfig_gzip` agar Android 13 VINTF (`target-level="5"`) lolos tanpa modul VINTF userspace.

### Scheduler, daya, layar sentuh, dan USB
- `kernel/sched/cpufreq_schedutil.c`: menunda `power_profile_store()` ke `sched_profile_work` untuk menghindari deadlock `attr_set->update_lock`; mengunci `policy->rwsem` via `cpufreq_cpu_get()` di `sugov_notify_eeff_cap_changed()`; kembali lebih awal di `sugov_apply_eeff_cap()` saat `freq <= cap`; menyegarkan batas laju di `sugov_start()`; membersihkan `sg_cpu->sg_policy` sebelum `synchronize_sched()` di `sugov_stop()`.
- `kernel/sched/rt.c`: memperbaiki pemotongan bilangan bulat `sysctl_sched_rr_timeslice` pada `CONFIG_HZ=360`.
- `drivers/input/input.c`: melacak kepemilikan boost (`touch_boost_own_input`, `touch_boost_own_scene`, `touch_boost_deadline_ms`) di bawah `touch_boost_lock` agar boost ORMS vendor tidak terhapus lebih awal.
- `scripts/build/patches/0003-vendor-touchpanel-persist-360hz-on-resume.patch`: mengakses `g_tp` dengan `READ_ONCE`/`WRITE_ONCE`, melewati penulisan I2C saat tidur atau flashing firmware, dan mengunci `ts->mutex` saat probe.
- `drivers/misc/mediatek/pmic/mt6359/v1/pmic_throttling_dlpt.c`, `mt6359p/v1/pmic_throttling_dlpt.c`: menyinkronkan transisi `bat_percent_notify` dengan `bat_percent_notify_spinlock`, menguras callback tertunda, dan menghentikan throttling saat `mtk_bat_percent_limit == 0`.
- `drivers/misc/mediatek/base/power/ppm_v3/src/mtk_ppm_policy_pwr_thro.c`: melacak anggaran `bat_per`, `bat_oc`, dan `low_bat` secara terpisah via `ppm_pwrthro_effective_budget()` dan menginisialisasi batas cluster sebelum mendaftarkan kebijakan.
- `drivers/power/supply/{mediatek/battery/mtk_battery.c,mediatek/battery_common.c,mtk_battery.c}`, `charger_type.h`: memakai `WRITE_ONCE` di `batt_design_capacity_mah_set()` dan forward-declare `struct device`.
- `drivers/usb/gadget/function/f_ncm.c`, `u_ether.c`, `drivers/usb/host/xhci-mtk.c`: memperbarui `ncm->netdev` dengan `WRITE_ONCE`, membatalkan `task_timer` dan membebaskan TX skb tertunda di `ncm_set_alt()`/`ncm_disable()`, melindungi alias `rndis`, membebaskan `req->context`/`req->buf` saat terputus, dan membersihkan `proc_files[idx]` setelah `proc_remove()`.
- `mm/damon/core.c`, `scripts/mkcompile_h`: menyertakan `<linux/sched/task.h>` dan mengutip pola grep `' version '`.

### Penguatan konfigurasi, pengemasan, modul pendamping, CI, dan dokumentasi
- `arch/arm64/configs/custom_rmx3357.config`: mengaktifkan `CONFIG_NF_TABLES`, `CONFIG_NFT_*`, `CONFIG_NF_FLOW_TABLE`, `CONFIG_NFT_FLOW_OFFLOAD`, `CONFIG_BLK_WBT_SQ`, `CONFIG_CGROUP_PIDS`, `CONFIG_CFS_BANDWIDTH`, `CONFIG_NETFILTER_XT_MATCH_ADDRTYPE`, dan `CONFIG_TMPFS_POSIX_ACL`; membiarkan `CONFIG_CGROUP_NET_PRIO`, `CONFIG_IPVLAN`, dan `CONFIG_NET_L3_MASTER_DEV` nonaktif agar `net_device.dev_addr` tetap di offset 752 byte.
- `kernel/user_namespace.c`: mewajibkan `ns_capable(current_user_ns(), CAP_SYS_ADMIN)` di `create_user_ns()` dan `unshare_userns()`.
- `scripts/build/build_kernel.sh`: memverifikasi SHA-256 `boot-rmx3357-stock-500.img` dan `magiskboot`, menerapkan patch vendor secara idempoten, memvalidasi KABI dan simbol `T oplus_touch_set_high_frame_rate`, mengemas modul `.ko` beserta indeks `depmod`, membangun `boot-rmx3357-neocore.img` (Enforcing) serta `boot-rmx3357-neocore-permissive.img` (Permissive, profil pengembangan), dan menulis `SHA256SUMS.txt`.
- `userspace/module/`: menambahkan `/system/bin/neocore-modprobe`, ekstraksi bertahap `update-binary`, memindahkan state `power_sync.sh` ke `/dev/.power_sync_*` dengan deteksi IRQ BT/BTIF dinamis dan backoff eksponensial; membiarkan `kernel.unprivileged_bpf_disabled` pada nilai default untuk ColorOS App Freeze; memperbarui `module.prop` ke `v2026.12.23` (`versionCode=1797979500`) dengan `updateJson` mengarah ke `releases/latest/download/update.json`.
- `.github/workflows/ci.yml`, `scripts/ci/rmx3357_stock/gate.py`, `.github/dependabot.yml`: membangun profil `release` dan `development` beserta verifikasi ekspor `gate.py` (515 ekspor wajib, cek `P` non-GPL, tabrakan `X`, konsistensi `Image`/`Module.symvers`, integritas bundel modul) di setiap build; menambahkan `python-tests` (termasuk `diagnostics/test_collect.py`); menonaktifkan PR Dependabot `/Documentation/sphinx`; mempublikasikan `update.json` sebagai aset rilis sembari mempertahankan sementara `userspace/module/update.json` di git untuk migrasi dari `v2026.11.04`; menautkan keempat berkas changelog di isi rilis.
- Dokumentasi: memisahkan `README.md`, `userspace/README.md`, dan `CHANGELOG.md` ke bahasa Inggris, Rusia (`-ru`), Mandarin (`-zh`), dan Indonesia (`-id`); menghapus badge README dan memindahkan lisensi ke bagian bawah sesuai `CONTRIBUTING.md`.

## [v2026.11.04] - 2026-11-04

- Memulihkan `ifdef KSU_MANAGER_PACKAGE` di `Kbuild` tanpa nama paket default sehingga kernel hanya memverifikasi tanda tangan APK v2 (`KSU_NEXT_MANAGER_HASH`).
- Memperbarui `my_actor` di `throne_tracker.c` untuk mencocokkan `base.apk` dan `KernelSU.apk`, serta beralih ke `strscpy()`.

## [v2026.10.30] - 2026-10-30

### KernelSU-Next v3.4.2 bawaan (dev `b427a3f9`, UAPI 5, build `33605`)
- Menyelaraskan driver dengan dev upstream (`b427a3f9`) dan mendeklarasikan UAPI v5 untuk Manager v3.4.2.
- Melepas pin `KSU_MANAGER_PACKAGE` di skrip build dan tracker.
- Menambahkan ioctl `KSU_IOCTL_LOOKUP_SYMBOLS` (`#22`) dan pencarian biner `kallsyms` batch.
- Mempertahankan makro `#define` UAPI untuk kompatibilitas `switch`/`case` C.
- Memfilter nama `init.rc` di `is_init_rc()` sebelum `d_path()` dan menambahkan pemeriksaan NULL pada `dentry`.
- Memperbaiki UAF mark `fsnotify` di `pkg_observer` lewat `.free_mark = ksu_free_mark` dan `fsnotify_wait_marks_destroyed()`.
- Mengarahkan `setns`/`unshare` di `su_mount_ns` melalui helper `ksyscall`.
- Menyertakan runner `preinit` dengan stub `KSU_NO_PREINIT`.
- Mengembalikan `false` pada kegagalan `kern_path()` di `throne_tracker` sebelum `/data` ter-mount.
- Menjaga perataan stack ARM64 16-byte dengan celah 256-byte di `userspace_stack_buffer()`.
- Menyisipkan `androidboot.selinux=permissive enforcing=0` pada cmdline repack untuk menghindari panic watchdog Phoenix.

## [v2026.10.13] - 2026-10-13

### KernelSU-Next v3.4.1+ (dev `0a77550c`, UAPI 5, build `33333`)
- Memperbarui KernelSU-Next ke `0a77550c` (UAPI v5) dengan deskriptor terbatas `EVENT_SERVICES`, `task_work`, `kernelsu.block_modules`, `su` khusus ADB, dan kunci `kernel_umount:1`.

### Penyembunyian SELinux BakaSU dan hook LSM dinamis
- Mem-backport `selinux_hide` untuk menyembunyikan status SELinux dan aturan kustom.
- Menambahkan resolusi simbol dinamis (`symbol_resolver.c`) dan patching memori AArch64 (`patch_memory.c`, `lsm_hooks.c`).
- Menambahkan `adb_root`, validasi tanda tangan APK (`apk_sign.c`), pemantau paket, dan `KSU_IOCTL_SET_INIT_PGRP`.

### Perbaikan VM, ZRAM, UFS 3.1, dan toolchain
- Menetapkan default `vm_swappiness = 100` dan `watermark_scale_factor = 150`.
- Mengalihkan scheduler I/O default ke `noop` (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`).
- Mengaktifkan `dex2oat` 64-bit (`dalvik.vm.dex2oat64.enabled=true`) di `system.prop`.
- Memperbaiki peringatan Clang 12 di `eas_plus.c`, `hybridswap_stats.c`, dan `kernel/sysctl.c`.

### Diagnostik, Ramoops, konsol serial USB, dan `Image.gz`
- Mengaktifkan `CONFIG_SECURITY_SELINUX_BOOTPARAM=y` dan `CONFIG_PSTORE_RAM=y` (Ramoops via MediaTek `mboot_params`).
- Mengaktifkan `CONFIG_USB_SERIAL_CONSOLE=y`, serial ConfigFS, `g_serial.ko`, `CONFIG_PRINTK_TIME=y`, dan `CONFIG_DYNAMIC_DEBUG=y`.
- Mengemas `Image.gz` bersama `boot.img`.

## [v2026.10.04] - 2026-10-04

- Melaporkan kapasitas desain sel ganda 4500 mAh (`charge_full_design`) dan mengaktifkan OPlus Smart Charge SOH (`smart_chg_soh_support`).
- Mengaktifkan pembatasan DLPT MT6359/MT6359P (`bat_percent_limit=15`) untuk mencegah tegangan turun di bawah 3,4 V; memperbaiki anggaran PPM v3 yang tertahan di 600 mW; mengoordinasikan `cpufreq_schedutil` dengan `ppm_low_bat_throttle_active`.
- Menyimpan dan memulihkan touch sampling 360 Hz saat bangun di driver layar sentuh.
- Mengalihkan `walt_suspend()` ke `ktime_get_mono_fast_ns()` untuk menghilangkan `WARN_ON`.
- Meredam log debug Wi-Fi MediaTek gen4m lewat `/proc/net/wlan/dbgLevel` di `service.sh`.

## [v2026.09.27] - 2026-09-27

- Memperbaiki data abort `sugov_update_shared+0x160` akibat PPM MediaTek menonaktifkan inti mid saat deep sleep dengan memindahkan `WRITE_ONCE(sg_cpu->sg_policy, NULL)` ke setelah `synchronize_sched()`, menambahkan penjagaan NULL, dan mengeluarkan `sugov_notify_eeff_cap_changed()` dari `sched_profile_mutex`.

## [v2026.09.26] - 2026-09-26

- Menghapus ZeroMount yang merusak kunci berkas POSIX dan SQLite WAL serta memulihkan VFS Linux standar (overlay dipindahkan ke [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) dan [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)).
- Memperbarui `cpufreq_schedutil.c` / `cpufreq_schedutil_plus.c` dengan batas frekuensi per-cluster tanpa kunci (`sched_power_profile` 0–3) dan pencarian `CPUFREQ_RELATION_H`.
- Mengalihkan frekuensi timer sistem ke `CONFIG_HZ=360` ($1000 / 360 \approx 2.777\text{ ms}$).
- Membatasi touch boost di `drivers/input/input.c` ke `EV_ABS` dengan debounce 60 ms `atomic_long_cmpxchg()` dan boost EAS 35 ms.
- Mengganti RNDIS dengan USB CDC NCM, memperbaiki UAF Qdisc di `u_ether.c`, dan membatalkan `hrtimer` sebelum pelepasan netdev.
- Menstabilkan SuSFS v1.5.5 (`drop_super(s)`, inisialisasi penuh `generic_fillattr()`, tabel hash RCU, pemindahan `kern_path`/`GFP_KERNEL` dari spinlock, pembatasan supercall `prctl`/`reboot` ke `current_uid().val == 0`).
- Mengintegrasikan KernelSU-Next v3.4.0-legacy (`CONFIG_KSU_MANUAL_HOOK=y`), memperbaiki validasi jalur `ksu_try_umount()`, membatasi `TASK_STRUCT_NON_ROOT_USER_APP_PROC` ke UID `>= 10000`.
- Memulihkan `cubic` + `fq_codel`, menonaktifkan `CONFIG_NFS_FS`, mengaktifkan `CONFIG_CIFS=y`, dan menaikkan kedalaman antrean UFS 3.1 ke 256.
- Memperbarui `rmx3357-neocore-companion` dengan mask `:cy` pada `inotifyd`, properti ART di `system.prop`, dan builtin shell untuk afinitas Bluetooth.
