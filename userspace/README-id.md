# Modul pendamping Realme GT Neo 2T (RMX3357)

[🇺🇸 English](README.md) | [🇷🇺 Русский](README-ru.md) | [🇨🇳 中文](README-zh.md) | [🇮🇩 Bahasa Indonesia](README-id.md)

Modul pendamping userspace (`rmx3357-neocore-companion.zip`) untuk KernelSU-Next dan Magisk pada `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / Android 13). Versi: `v2026.12.23`.

### Struktur direktori

```text
userspace/
├── README.md
└── module/
    ├── META-INF/com/google/android/
    │   ├── update-binary             # Installer bertahap dan pelabelan SELinux
    │   └── updater-script
    ├── module.prop                   # Metadata modul dan URL updateJson
    ├── update.json                   # Manifes lama sementara untuk migrasi dari v2026.11.04
    ├── system.prop                   # Properti heap ART Dalvik VM pra-Zygote
    ├── service.sh                    # Pengaturan sistem sekali jalan saat boot
    ├── power_sync.sh                 # Daemon inotifyd profil daya dan afinitas BT
    └── system/bin/neocore-modprobe   # Wrapper modprobe untuk modul .ko bawaan
```

Zip rilis dari CI juga menyertakan modul kernel (`=m`) yang telah di-strip dan indeks `depmod` di `modules/lib/modules/<krel>/`. CI membuat `update.json` dan mempublikasikannya sebagai aset rilis GitHub (`releases/latest/download/update.json`). Gunakan versi yang sama dan timestamp Unix yang meningkat sebagai `versionCode` di `module.prop`.

### Installer (`update-binary`)

`update-binary` memeriksa berkas wajib dan mengatur izin di direktori staging pada filesystem yang sama dengan modul terpasang. Cadangan versi lama disimpan sampai penggantian selesai, lalu label SELinux dipulihkan dan skrip lama dihapus.

### Properti ART pra-Zygote (`system.prop`)

`system.prop` menetapkan batas Dalvik VM melalui `resetprop` sebelum `zygote64` berjalan:

```ini
dalvik.vm.heapstartsize=12m
dalvik.vm.heapgrowthlimit=512m
dalvik.vm.heapsize=768m
dalvik.vm.heaptargetutilization=0.70
dalvik.vm.heapminfree=12m
dalvik.vm.heapmaxfree=48m
dalvik.vm.dex2oat64.enabled=true
```

### Layanan pasca-boot (`service.sh`)

Jika daemon bawaan `/system_ext/bin/neocore-power-sync` dapat dieksekusi dan `service neocore_power_sync ` dideklarasikan di `/system_ext/etc/init/init.rmx3357_defaults.rc`, `service.sh` langsung keluar dan menyerahkan penyetelan boot serta sinkronisasi profil kepadanya. Jika tidak, `service.sh` menunggu `sys.boot_completed=1` ditambah 5 detik, menyiapkan margin GED untuk profil Seimbang/GT, menjalankan `power_sync.sh --boot-ready` di latar belakang, melakukan konfigurasi sekali jalan, lalu memanggil `power_sync.sh --sync-bt`:

- Menghentikan logger MediaTek dan ColorOS (`emdlogger`, `connsyslogger`, `mobile_log_d`, `bt_dump`, `wifi_dump`, `lbs_dbg`, `netdiag`, `common_dcs`, `criticallog`, `phoenix_log_manager`, `aee_aed*`), menonaktifkan `persist.vendor.aee.log.status`, dan meredam `/proc/net/wlan/dbgLevel` (`0xff:0x00`). `oiface` tetap aktif untuk frame pacing dan DVFS GPU.
- Mengaktifkan proteksi tautan VFS (`protected_symlinks=1`, `protected_hardlinks=1`, `protected_fifos=2`, `protected_regular=2`) serta mengatur `/proc/config.gz` ke `root:system` dengan mode `0440`.
- Mengatur `/dev/cpuset/restricted/cpus` (`0-3`), `/dev/cpuset/foreground/cpus` (`0-7`), `sched_boost=0`, `sched_migration_cost_ns=200000`, `timer_migration=1`, dan node GED GPU (`gx_force_cpu_boost=0`, `boost_amp=1`). Sebelum setiap penulisan cadangan (`dvfs_margin_value=15`, `gx_fb_dvfs_margin=150`), layanan memeriksa apakah profil adalah Seimbang/GT atau node tidak ada; profil hemat daya melewati penulisan tersebut.
- Menerapkan ulang pengaturan antrean UFS `/sys/block/sd*/queue` (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`), sysctl VM (`swappiness=100`, `watermark_scale_factor=150`, `vfs_cache_pressure=100`), dan TCP (`tcp_congestion_control=cubic`, `tcp_ecn=2`, `tcp_slow_start_after_idle=0`, `tcp_autocorking=0`, `tcp_fastopen=3`). Scheduler I/O `noop` sudah built-in di kernel (`CONFIG_DEFAULT_IOSCHED="noop"`).

### Daemon profil daya dan afinitas Bluetooth (`power_sync.sh`)

Jika `/system_ext/bin/neocore-power-sync` dapat dieksekusi, `power_sync.sh` keluar saat `service neocore_power_sync ` ada di `/system_ext/etc/init/init.rmx3357_defaults.rc` (kecuali `--sync-bt`) atau menjalankan `exec /system_ext/bin/neocore-power-sync "$@"`. Pada mode fallback shell, `power_sync.sh` memantau `/data/system/users/0` (`settings_system.xml`, `settings_global.xml`) dan `/data/misc/bluetooth` (`cached_hci*`, `*bt*`, `*blue*`) lewat Toybox `inotifyd` dengan mask `:cy` (`close_write` / `moved_to`) agar pembacaan `settings get` tidak memicu loop. Jika `inotifyd` tidak tersedia, skrip sinkronisasi sekali lalu keluar; jika keluar kurang dari 10 detik, skrip menerapkan backoff 2–32 detik dan berhenti pada kegagalan cepat ke-6 berturut-turut.

Timestamp debounce dan state profil disimpan di `/dev/.power_sync_last` dan `/dev/.power_sync_deferred`, bukan di cgroupfs `/dev/cpuset`.

| Pengaturan ColorOS | Profil kernel | Batas inti PPM (`forcelimit_cpu_core`) | Margin GED GPU (`hal` / `gx_fb`) |
| :--- | :---: | :--- | :---: |
| `gt_mode_state_setting=1` | `3` (Mode GT) | `-1 -1 -1 -1 -1 -1` | `15` / `150` |
| `super_powersave_mode_state=1` | `0` (Super Hemat Daya) | `-1 -1 0 0 -1 -1` (Mid offline) | `10` / `100` |
| `low_power=1` | `1` (Hemat Daya) | `-1 -1 -1 -1 -1 -1` | `10` / `100` |
| Default | `2` (Seimbang) | `-1 -1 -1 -1 -1 -1` | `15` / `150` |

Saat dipanggil dengan `--sync-bt` atau ketika status Bluetooth berubah, skrip memindahkan thread audio `com.android.bluetooth` (`bt_a2dp_source_*`, `bt_stack_manage*`, `bta_media_*`, `BluetoothA2dp*`), `android.hardware.bluetooth@1.1-service-mediatek`, HAL health/power/thermal, dan `mtkfusionrild` ke `/dev/cpuset/system-background` serta mengikat thread pekerja ke inti `0-3` (`taskset -p 0f`). IRQ Bluetooth dibaca dinamis dari `/proc/interrupts`:

- `mtk btif tx dma irq` -> `01` (Core 0)
- `mtk btif rx dma irq` -> `02` (Core 1)
- `BTIF_WAKEUP_IRQ` -> `04` (Core 2)
- `mtk btif irq` dan `BTCVSD_ISR_Handle` -> `08` (Core 3)

### Wrapper pemuat modul (`neocore-modprobe`)

`/system/bin/neocore-modprobe` hanya mencari `modules.dep` yang dapat dibaca dan tidak kosong di `/data/adb/modules/rmx3357_neocore_companion/modules/lib/modules/$(uname -r)`. Versi harus cocok persis termasuk akhiran `+` jika ada. Symlink pada direktori rilis maupun indeks ditolak. Wrapper meneruskan direktori rilis ke Toybox dan root tree modul ke BusyBox.

```bash
su -c neocore-modprobe ath9k_htc
su -c neocore-modprobe can_raw
su -c neocore-modprobe dvb_usb_rtl28xxu
su -c neocore-modprobe snd_aloop
su -c neocore-modprobe g_serial
su -c neocore-modprobe algif_aead
```

### Pemasangan

Flash `rmx3357-neocore-companion.zip` di KernelSU-Next Manager atau Magisk lalu reboot.

> **ColorOS 17 F20:** Modul ini **opsional** di F20 dan hanya diperlukan bila Anda memuat driver USB `.ko` tambahan (`ath9k_htc`, `can_raw`, `dvb_usb_rtl28xxu`, `snd_aloop`, `g_serial`, `algif_aead`, dll.) melalui `neocore-modprobe`:
> - `service.sh` dan `power_sync.sh` langsung keluar dan menyerahkan penyetelan boot, penghentian logger, pengaturan UFS/TCP/VM, afinitas Bluetooth, serta sinkronisasi profil ke daemon bawaan ROM `/system_ext/bin/neocore-power-sync` (`init.rmx3357_defaults.rc`).
> - `system.prop` juga sudah tidak diperlukan di F20: `dalvik.vm.dex2oat64.enabled=true`, `dalvik.vm.dex2oat-Xms=64m`, `dalvik.vm.dex2oat-Xmx=512m` (mencegah OOM `dex2oat` 32-bit sekaligus menjaga invarian `low_4gb` RegionSpace), `heapstartsize=12m`, `heapminfree=12m`, `heapmaxfree=48m`, dan `heaptargetutilization=0.70` sudah aktif secara bawaan.
> - F20 sengaja memakai `dalvik.vm.heapgrowthlimit=384m` dan `dalvik.vm.heapsize=512m` (sesuai `vendor.oplus.dalvik.vm.*`) demi keseimbangan RAM/LMK pada varian 8 GB dan 12 GB serta jeda GC yang lebih singkat; override `512m`/`768m` ditujukan untuk realme UI 4.0 12 GB bawaan dan tidak diperlukan di F20.
