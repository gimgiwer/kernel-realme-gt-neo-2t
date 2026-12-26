# Kernel NeoCore untuk Realme GT Neo 2T (RMX3357 / MT6893)

[🇺🇸 English](README.md) | [🇷🇺 Русский](README-ru.md) | [🇨🇳 中文](README-zh.md) | [🇮🇩 Bahasa Indonesia](README-id.md)

Kernel Linux 4.19.191 untuk **Realme GT Neo 2T** (`RMX3357` / `RE5469`) dengan chipset **MediaTek Dimensity 1200 5G** (`MT6893`), ditargetkan untuk firmware bawaan `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / Android 13). Rilis saat ini: `v2026.12.23`. Menyertakan KernelSU-Next v3.5.0, BakaSU, dan SuSFS v1.5.5 dalam mode SELinux Enforcing, serta dukungan kontainer bawaan untuk Droidspaces, LXC, Docker, dan Podman tanpa modul VINTF tambahan.

> **Cabang: `coloros-17` (port eksperimental)**
> Cabang ini melacak port **ColorOS 17 / Android 17** di atas `main` (`v2026.12.23`). Rilis publik `releases/latest` dibangun dari `main`, bukan cabang ini.
>
> Perbedaan utama dari `main`:
> - Backport kernel ColorOS 17: BPF (map/helper/ringbuf/batch-read dan BTF), kompatibilitas `uname` `5.10.246`, `close_range`, binder oneway spam ABI, `CONFIG_BLK_CGROUP=y`, serta perbaikan DAMON dan asynchronous slab reclaim.
> - Driver konektivitas MT6893 bawaan (`CONFIG_WLAN_DRV_BUILD_IN=y`, `CONFIG_MODULE_FORCE_LOAD=y`) menggantikan modul `.ko` Wi-Fi/BT/GPS/FM bawaan vendor (semua 97 tabrakan `X` pada `gate.py` berasal dari simbol bawaan ini; 515/515 ekspor wajib tetap cocok).
> - Jalur cepat `ON->DOZE` hangat untuk panel `ams643ye01` dan patch prototipe sensor notifier (`0004-vendor-sensor-notifier-prototype.patch`).
> - Profil rilis mempertahankan `# CONFIG_DYNAMIC_DEBUG is not set` dan memakai stub MT6893 `__dynamic_pr_debug` (`0x44b1d426`) di `kernel/printk/printk.c`; `kernel/module.c` menegakkan pemeriksaan CRC `CONFIG_MODVERSIONS` secara ketat.
> - Pemeriksaan build mencakup `check_coloros17_uapi.c`, verifikasi CRC `__dynamic_pr_debug`, dan `board_gate.py`. Skrip verifikasi offline (`verify_cgroups419.py`, `verify_vendor419.py`) berada di `scripts/ci/rmx3357_stock/`; `verify_vendor419.py` menargetkan tata letak lama 9/10 modul eksternal, dan `lpdump` membutuhkan `super.img` berformat raw (bukan sparse).

[Laporkan bug](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_en.yml) · [Unduh collect.py](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/raw/refs/heads/main/diagnostics/collect.py)

### Daftar isi

- [Berkas rilis](#berkas-rilis)
- [Mulai cepat dan rollback](#mulai-cepat-dan-rollback)
- [Root dan penyembunyian (KernelSU-Next, BakaSU, SuSFS 1.5.5)](#root-dan-penyembunyian-kernelsu-next-bakasu-susfs-155)
- [Profil daya, scheduler, dan termal](#profil-daya-scheduler-dan-termal)
- [Jaringan, penyimpanan, audio, dan periferal](#jaringan-penyimpanan-audio-dan-periferal)
- [Laporan bug dan diagnostik](#laporan-bug-dan-diagnostik)
- [Persyaratan sistem](#persyaratan-sistem)
- [Kompilasi dari sumber](#kompilasi-dari-sumber)
- [Sumber](#sumber)
- [Lisensi](#lisensi)

### Berkas rilis

| Berkas | Deskripsi |
| :--- | :--- |
| `boot-rmx3357-neocore-dev-permissive.img` | Kernel pengembangan dengan SELinux Permissive khusus debugging. |
| `boot-rmx3357-neocore-dev.img` | Kernel pengembangan dengan SELinux Enforcing. |
| `boot-rmx3357-neocore.img` | Image boot fastboot 32 MiB untuk ColorOS / realme UI bawaan dalam mode SELinux Enforcing (`phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`). |
| `boot-rmx3357-stock-500.img` | Image boot bawaan `RMX3357_13.1.0.500(CN01)` untuk rollback. |
| `Image-dev.gz` | Kernel pengembangan terkompresi. |
| `Image.gz` | Image kernel ARM64 terkompresi mandiri untuk installer AnyKernel3 atau repack manual. |
| `rmx3357-neocore-companion-dev.zip` | Modul pendamping untuk kedua image pengembangan. Perbarui manual bersama kernel yang cocok. |
| `rmx3357-neocore-companion.zip` | Modul pendamping KernelSU-Next / Magisk (`service.sh`, `power_sync.sh`, `system.prop`, `/system/bin/neocore-modprobe`, dan modul `.ko` yang sudah di-strip). |
| `rmx3357-neocore-modules-dev.tar.gz` | Modul yang dapat dimuat untuk kernel pengembangan. |
| `rmx3357-neocore-modules.tar.gz` | Modul kernel `=m` yang telah di-strip beserta indeks `depmod` di `lib/modules/<krel>/`. |
| `update.json` | Manifes pembaruan modul pendamping yang dipublikasikan bersama setiap rilis. |
| `SHA256SUMS.txt` | Checksum SHA-256 untuk semua berkas rilis. |

Gunakan kernel dan modul pendamping dari rilis serta profil yang sama. Build lokal secara default memakai profil pengembangan. Untuk build profil rilis secara lokal, atur `NEOCORE_BUILD_PROFILE=release` dan gunakan `OUT_DIR` terpisah.

### Mulai cepat dan rollback

Buka kunci bootloader dan cadangkan `boot.img` bawaan sebelum melakukan flashing.

1. Masuk ke bootloader dan pastikan perangkat terdeteksi:
   ```bash
   adb reboot bootloader
   fastboot devices
   ```
2. Flash image boot NeoCore sesuai ROM Anda:
   ```bash
   # ColorOS / realme UI bawaan (SELinux Enforcing)
   fastboot flash boot boot-rmx3357-neocore.img

   # Pengujian / bring-up custom ROM (SELinux Permissive)
   fastboot flash boot boot-rmx3357-neocore-dev-permissive.img
   ```
   `phx_rus_conf.main_on=0` menonaktifkan watchdog boot Phoenix secara langsung sehingga firmware bawaan dapat boot dalam mode SELinux Enforcing tanpa panic.
3. Reboot dan pasang pengelola root:
   ```bash
   fastboot reboot
   ```
   Pasang [KernelSU-Next Manager APK (v3.5.0)](https://github.com/KernelSU-Next/KernelSU-Next/releases), flash `rmx3357-neocore-companion.zip` dari dalam manajer (dokumentasi modul ada di [`userspace/README-id.md`](userspace/README-id.md)), lalu reboot sekali lagi.
4. Mode aman perangkat keras — jika ada modul menyebabkan bootloop, tekan **Volume Bawah** (`KEY_VOLUMEDOWN`) tiga kali saat proses boot. Driver input (`drivers/input/input.c` → `ksu_handle_input_handle_event()` di `KernelSU-Next/kernel/runtime/ksud_integration.c`) akan mencegat urutan tersebut dan menonaktifkan pemuatan modul untuk boot itu.
5. Rollback ke kernel bawaan:
   ```bash
   adb reboot bootloader
   fastboot flash boot boot-rmx3357-stock-500.img
   fastboot reboot
   ```

### Root dan penyembunyian (KernelSU-Next, BakaSU, SuSFS 1.5.5)

KernelSU-Next v3.5.0 (UAPI 7, build cadangan `33808`) berada di `KernelSU-Next/kernel/` dengan hook VFS manual (`CONFIG_KSU_MANUAL_HOOK=y`), sehingga tidak bergantung pada kprobes runtime untuk hook root utama. Pemberian akses root memakai deskriptor terbatas `[ksu_driver_su]`, `KSU_IOCTL_LOOKUP_SYMBOLS`, `EVENT_SERVICES`, dan `KSU_IOCTL_SET_INIT_PGRP` untuk memindahkan `ksud` dan sesi root ke grup proses `init` agar tidak dihentikan `killProcessGroup`. Verifikasi manajer (`apk_sign.c`, `throne_tracker.c`) memeriksa tanda tangan APK v2 (`KSU_NEXT_MANAGER_HASH`) tanpa mengunci nama paket dan memindai `base.apk` maupun `KernelSU.apk`. `CHANGE_SPOOF_UNAME` di `supercall.c` memperbarui `utsname()` di bawah `spoof_uname_lock` dan `uts_sem`. Kunci cmdline kernel (`kernelsu.force_feature=kernel_umount:1`), `kernelsu.block_modules`, `su` khusus ADB, serta `adb_root` (dibatasi pada `init_user_ns`, kredensial root/init, dan `/apex/com.android.adbd/bin/adbd`) didukung.

BakaSU (`selinux_hide.c`, `patch_memory.c`, `lsm_hooks.c`) menyelesaikan simbol Linux 4.19 yang tidak diekspor saat boot dan menambal pointer hook LSM di memori kernel tanpa memerlukan ekspor `security_hook_heads`. Status SELinux dan aturan kebijakan kustom disembunyikan melalui `fake_state.ss` yang dilindungi RCU sementara pemeriksaan Enforcing tetap aktif bagi aplikasi non-root.

SuSFS 1.5.5 (`fs/susfs.c`) menangani penyembunyian VFS bagi proses bertanda `TASK_STRUCT_NON_ROOT_USER_APP_PROC`, menjaga jalur VFS Linux standar dan kunci berkas POSIX tetap utuh tanpa merusak database SQLite WAL.

Penyembunyian dentry dan direktori mengandalkan `__d_lookup_rcu()` di `fs/dcache.c` yang melewati inode `INODE_STATE_SUS_PATH` di dalam bagian kritis RCU, serta `susfs_sus_ino_for_filldir64()`. Mount ber-ID `DEFAULT_SUS_MNT_ID` (`susfs_mnt_alloc_id`) disembunyikan dari `/proc/mounts`, `/proc/mountinfo`, `/proc/mountstats`, dan `/proc/[pid]/fdinfo/`. Pada `fs/statfs.c`, `vfs_statfs()` menelusuri `mnt_parent` melewati mount tersembunyi melalui `legitimize_mnt()` di bawah `rcu_read_lock()`.

Penyembunyian metadata, map, dan procfs menggunakan tabel hash RCU `sus_path`, `sus_kstat`, dan `open_redirect`; spoofing `dev`/`ino` `/proc/[pid]/maps` via `susfs_sus_ino_for_show_map_vma()`; filter `kallsyms` (`CONFIG_KSU_SUSFS_HIDE_KSU_SUSFS_SYMBOLS=y`, menghapus `ksu_`, `susfs_`, dan `ksud`); `susfs_spoof_uname()` (dijaga static branch `susfs_uname_spoof_active` di bawah `susfs_uname_spin_lock`); serta spoofing `cmdline`/`bootconfig` yang dilindungi RCU (`fs/proc/cmdline.c`).

Untuk overlay modul systemless dan Zygisk, gunakan [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) (`disable_umount = true`, karena `kernelsu.force_feature=kernel_umount:1` dan NeoZygisk sudah menangani unmount) dan [NeoZygisk](https://github.com/JingMatrix/NeoZygisk).

### Profil daya, scheduler, dan termal

Pada realme UI bawaan, `schedutil` MediaTek sering mendorong inti Cortex-A78 ke 2,6–3,0 GHz saat aktivitas UI ringan sehingga menaikkan konsumsi daya dan panas. NeoCore menambahkan batas frekuensi per-cluster tanpa kunci (`smp_load_acquire(&sched_power_profile)`) di `get_next_freq()` pada `kernel/sched/cpufreq_schedutil.c` dan menyediakan empat profil melalui `/proc/sys/kernel/sched_power_profile` (serta sysfs `power_profile` yang diantrekan secara asinkron lewat `sched_profile_work` untuk menghindari deadlock `attr_set->update_lock`).

| ID | Profil | Little (CPU 0–3) | Mid (CPU 4–6) | Prime (CPU 7) | Batas laju (naik / turun L-M-P) | Catatan |
| :---: | :--- | :---: | :---: | :---: | :---: | :--- |
| `0` | Super Hemat Daya | 1.625 GHz @ 906.25 mV | Offline via PPM (batas 1.855 GHz @ 893.75 mV) | 1.998 GHz @ 875 mV | 1000-2000-3000 µs / 15-10-10 ms | Cluster mid dikendalikan `mt_ppm_forcelimit_cpu_core`; margin GPU 10% (`10`/`100`); sentuh 180 Hz. |
| `1` | Hemat Daya | 1.625 GHz @ 906.25 mV | 1.985 GHz @ 918.75 mV | 2.141 GHz @ 900 mV | 1000-2000-2500 µs / 15-10-10 ms | Seluruh 8 inti aktif; margin GPU 10% (`10`/`100`); sentuh 360 Hz. |
| `2` | Seimbang *(default)* | 1.800 GHz @ 950 mV | 2.354 GHz @ 1000 mV | 2.713 GHz @ 1000 mV | 500-1500-2000 µs / 15-12-12 ms | Standar harian; margin GPU 15% (`15`/`150`); sentuh 360 Hz. |
| `3` | Mode GT | 2.000 GHz (tanpa batas) | 2.600 GHz (tanpa batas) | 3.000 GHz (tanpa batas) | 250-250-250 µs / 30-30-30 ms | Tanpa batas cluster (`0` di tabel); margin GPU 15% (`15`/`150`); sentuh 360 Hz. |

Mengganti profil secara manual dari shell root:
```bash
cat /proc/sys/kernel/sched_power_profile
su -c sysctl -w kernel.sched_power_profile=2
```

#### Touch boost, timer harmonik, dan kontrol brownout

`drivers/input/input.c` memicu boost EAS 35 ms pada event `EV_ABS` (`BTN_TOUCH` atau `INPUT_PROP_DIRECT`) dengan debounce 60 ms `atomic_long_cmpxchg()` dan pelacakan kepemilikan di bawah `touch_boost_lock` agar boost ORMS vendor tidak dibersihkan terlalu cepat. Patch layar sentuh `0003-vendor-touchpanel-persist-360hz-on-resume.patch` menyimpan `high_frame_value` di bawah `ts->mutex` dan menerapkannya kembali saat bangun (360 Hz di Profil 1–3, 180 Hz di Profil 0), serta `0009-vendor-touchpanel-preserve-high-frame-in-game-mode.patch` menjaga `high_frame_value` saat penulisan mode game dan mencetak register FT3518 `0x88`/`0x8A`.

Dengan `CONFIG_HZ=360`, interval tick adalah $1000 / 360 \approx 2.777\text{ ms}$, tepat membagi frame 120 Hz (8,333 ms, 3 tick) dan frame 60 Hz (16,666 ms, 6 tick). `kernel/sched/rt.c` mengatur `sysctl_sched_rr_timeslice = (MSEC_PER_SEC * RR_TIMESLICE) / HZ` (100 ms pada 360 Hz).

PMIC MT6359/MT6359P DLPT (`pmic_throttling_dlpt.c`) aktif pada `bat_percent_limit=15` untuk mencegah penurunan tegangan di bawah 3,4 V dan nonaktif pada ≥ 18%, saat pengisi daya terpasang, atau saat `bat_percent_limit` diatur ke `0` (`bat_percent_notify_spinlock` mencegah terlewatnya transisi `LEVEL_0`). `mtk_ppm_policy_pwr_thro.c` melacak anggaran `bat_per`, `bat_oc`, dan `low_bat` secara terpisah dan memilih batas aktif non-nol terendah alih-alih tertahan di 600 mW. Patch pengisian daya (`0001`, `0002`, `0005`) melaporkan kapasitas sel ganda 4500 mAh (`4500000` µAh) melalui `POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN` (dibatasi 100–20000 mAh dengan cadangan 4500 mAh), menampilkan FCC nyata (`charge_counter`) dan `cycle_count`, serta mengaktifkan `smart_chg_soh_support`.

Di userspace, `power_sync.sh` mengikat mode daya ColorOS ke `sched_power_profile` via Toybox `inotifyd` (filter `:cy`) dan memisahkan thread audio Bluetooth, HAL BT MediaTek, serta IRQ BTIF/BTCVSD ke inti Little 0–3. `service.sh` menghentikan logger debug MediaTek/ColorOS sembari mempertahankan `oiface`. Lihat [`userspace/README-id.md`](userspace/README-id.md).

### Jaringan, penyimpanan, audio, dan periferal

#### USB CDC NCM dan stack jaringan

RNDIS dinonaktifkan (`CONFIG_USB_CONFIGFS_RNDIS=n`) dan digantikan CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`) dengan alias `rndis` di `f_ncm.c` agar skrip `init.rc` bawaan tetap berjalan tanpa diubah. `u_ether.c` membebaskan `req->context` atau `req->buf` saat terputus ketika `dev->port_usb` bernilai NULL; `f_ncm.c` membersihkan `ncm->netdev` dengan `WRITE_ONCE` dan membatalkan `task_timer` secara aman di `ncm_disable()`, `ncm_set_alt()`, dan `ncm_unbind()`.

Kontrol kongesti TCP default adalah `cubic` (`CONFIG_TCP_CONG_BBR=y` dan `CONFIG_TCP_CONG_WESTWOOD=y` juga tersedia) di atas `fq_codel` (`CONFIG_NET_SCH_FQ=y` dan `CONFIG_NET_SCH_CAKE=y` tersedia). Kernel menyertakan `CONFIG_WIREGUARD=y`, `CONFIG_NETFILTER_XT_TARGET_TPROXY=y`, target mangle `TTL`/`HL`, dan `nf_tables` dengan flow offload dan ekspresi tambahan (`CONFIG_NF_TABLES=y`, `CONFIG_NFT_NAT=y`, `CONFIG_NFT_MASQ=y`, `CONFIG_NFT_TPROXY=y`, `CONFIG_NFT_DUP_IPV4=y`, `CONFIG_NFT_DUP_IPV6=y`, `CONFIG_NFT_DUP_NETDEV=y`, `CONFIG_NFT_FWD_NETDEV=y`, `CONFIG_NFT_OSF=y`, `CONFIG_NFT_TUNNEL=y`, `CONFIG_NF_FLOW_TABLE=y`, `CONFIG_NFT_FLOW_OFFLOAD=y`). SMB3/CIFS (`CONFIG_CIFS=y`) aktif; `CONFIG_NFS_FS` tetap nonaktif demi kompatibilitas Android 13 VINTF.

```bash
# Contoh: tetapkan TTL/HL keluar ke 64 atau mount share SMB3
su -c iptables -t mangle -A POSTROUTING -j TTL --ttl-set 64
su -c ip6tables -t mangle -A POSTROUTING -j HL --hl-set 64
su -c mount -t cifs //192.168.1.100/Data /mnt/share -o username=user,password=pass,vers=3.0,iocharset=utf8
```

#### Kontainer, UserNS diperketat, dan penyimpanan

Opsi namespace dan cgroup mencakup `PID_NS`, `NET_NS`, `IPC_NS`, `UTS_NS`, `CGROUP_DEVICE`, `CGROUP_FREEZER`, `CGROUP_PIDS`, `CFS_BANDWIDTH`, `CGROUP_NET_CLASSID`, `VETH`, `BRIDGE`, `BRIDGE_NETFILTER`, `MACVLAN`, `NETFILTER_XT_MATCH_ADDRTYPE`, `SYSVIPC`, `IP6_NF_NAT`, `IP6_NF_TARGET_MASQUERADE`, `NETFILTER_XT_SET`, `NETFILTER_XT_TARGET_LOG`, `NETFILTER_XT_TARGET_CHECKSUM`, `AUTOFS_FS`, `FANOTIFY`, dan `USER_NS`, disertai symlink berawalan untuk `CGRP_ROOT_NOPREFIX` di `kernel/cgroup/cgroup.c` untuk dukungan Droidspaces, LXC, Docker, dan Podman (systemd ≤ 257). `CONFIG_SYSVIPC` dan `CONFIG_IP6_NF_NAT` tetap dibangun dan aktif saat runtime, tetapi disembunyikan di `/proc/config.gz` (`kernel/Makefile`) untuk memenuhi Android 13 VINTF (`target-level="5"`) tanpa modul VINTF userspace. `create_user_ns()` dan `unshare_userns()` di `kernel/user_namespace.c` mewajibkan `CAP_SYS_ADMIN` pada namespace pengguna saat ini dan mengembalikan `-EPERM` bagi pemanggil non-privilese. `CONFIG_IPVLAN`, `CONFIG_NET_L3_MASTER_DEV`, dan `CONFIG_CGROUP_NET_PRIO` tetap nonaktif agar tidak menggeser offset KABI MediaTek `net_device.dev_addr` (752 byte), sedangkan `CONFIG_FHANDLE` tetap nonaktif demi VINTF.

UFS 3.1 pada MT6893 berjalan single-queue (`use_blk_mq = false` di `drivers/scsi/ufs/ufshcd.c`) dengan scheduler I/O `noop` (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`) dan writeback throttling (`CONFIG_BLK_WBT=y`, `CONFIG_BLK_WBT_SQ=y`, `CONFIG_BLK_WBT_MQ=y`), dipadukan parameter antrean `service.sh` (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`). Nilai default VM adalah `vm_swappiness=100` dan `watermark_scale_factor=150`; `CONFIG_ZRAM_WRITEBACK` dinonaktifkan. Zram (`zcomp.c`) mendukung `lzo`, `lzo-rle` (jalur cepat ARM64 64-bit), `lz4` (backport v1.10.0), `lz4hc`, `lz4kd` (inti 4 KB non-delta bersih, `CONFIG_CRYPTO_LZ4KD=y`), dan `zstd` (perbaikan UB basis null), memvalidasi ukuran halaman penuh saat dekompresi, serta menyertakan harness ASan/UBSan di `tools/testing/neocore/zram_algos_test.c`.

#### Audio, periferal USB, dan modul `.ko`

Audio USB UAC1/UAC2 (`CONFIG_SND_USB_AUDIO=y`), gadget UAC2 (`CONFIG_USB_CONFIGFS_F_UAC2=y`), USB MIDI, dan driver serial USB-UART (CH341, CP210x, FTDI, PL2303) sudah built-in. Modul `=m` eksternal di-strip, diindeks dengan `depmod`, dikemas ke `rmx3357-neocore-modules.tar.gz`, dan disatukan dalam `rmx3357-neocore-companion.zip`. Muat dengan `su -c neocore-modprobe <modul>`:

- Adaptor USB Wi-Fi 802.11a/b/g/n (`mac80211`, `ath9k_htc`, `carl9170`, `rt2800usb`, `rtl8187`, `rtl8xxxu`, `rndis_wlan`) dengan dukungan monitor mode dan injeksi bila didukung chipset (Wi-Fi 6 internal memakai driver vendor `wlan_drv_gen4m`).
- SocketCAN (`can`, `can_raw`, `can_bcm`, `vcan`, `slcan`) untuk antarmuka OBD-II / CAN.
- Realtek RTL2832U SDR (`dvb_usb_rtl28xxu`).
- ALSA loopback (`snd_aloop`), gadget serial USB (`g_serial`), modem seluler USB (`option`), Bluetooth HCI (`btusb`, `bt_6lowpan`, `hci_vhci`, `bnep`, `hidp`), kripto `AF_ALG` (`algif_aead`, `algif_hash`), dan `null_blk`.

#### Invarian KABI, eBPF, dan diagnostik

`build_kernel.sh` memeriksa invarian tata letak `pahole` (`net_device.dev_addr == 752`, `task_struct.thread == 3168`, `vfsmount == 64`, `sk_buff == 248`, `tcp_sock == 2248`, `inet_connection_sock == 1440`) dan simbol kuat `T oplus_touch_set_high_frame_rate`. `kernel/module.c` menandai `TAINT_FORCED_MODULE` pada ketidakcocokan CRC untuk blob vendor tertutup, `wmt_build_in_adapter.c` mengekspor `conn_dbg_add_log` bagi `wlan_drv_gen4m`, dan `security/selinux/include/objsec.h` melindungi `selinux_inode()`/`selinux_cred()` dari pointer NULL. Kernel mencakup AArch64 BPF JIT (`CONFIG_BPF_JIT_ALWAYS_ON=y`; `kernel.unprivileged_bpf_disabled` dibiarkan pada default kernel agar ColorOS App Freeze dapat membuka map BPF yang di-pin dari `system_server`), `kprobes`/`uprobes`, `CONFIG_PSTORE_RAM=y` (Ramoops via MediaTek `mboot_params`), `CONFIG_PRINTK_TIME=y`, dan `CONFIG_DYNAMIC_DEBUG=y` (dipertahankan di profil `release` dan `development` karena modul `.ko` vendor mengimpor `__dynamic_pr_debug`). Konsol serial dan USB (`CONFIG_USB_SERIAL_CONSOLE`, `CONFIG_U_SERIAL_CONSOLE`, `CONFIG_SERIAL_8250_CONSOLE`, `CONFIG_PRINTK_MTK_UART_CONSOLE`) diaktifkan hanya pada build `development` dan dinonaktifkan pada `release` (`arch/arm64/configs/release_rmx3357.config`).

### Laporan bug dan diagnostik

Pada komputer dengan Python 3.11+ dan ADB, sambungkan satu ponsel dan izinkan USB debugging. Reproduksi masalah, lalu jalankan `python3 collect.py` dari direktori unduhan (di Windows gunakan `py -3 collect.py`). Untuk masalah audio Bluetooth, biarkan pemutaran tetap aktif. Periksa `report.json` di dalam ZIP lalu lampirkan secara manual ke [formulir laporan bug](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_en.yml). Skrip ini tidak memerlukan root dan hanya menyimpan kolom sistem terpilih serta jumlah kejadian; log mentah, nama perangkat, dan alamat tidak disertakan. Nilai yang kosong dapat menandakan pembatasan akses. Cantumkan versi ROM, kernel, dan modul pendamping secara tepat di formulir.

### Persyaratan sistem

- Perangkat: Realme GT Neo 2T (`RMX3357` / `RE5469`), MediaTek Dimensity 1200 5G (`MT6893`)
- Firmware: `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / ColorOS 13.1, Android 13)
- Bootloader: tidak terkunci (unlocked)

### Kompilasi dari sumber

- Toolchain: AOSP Clang 12 (`clang-r416183b`), `ld.lld`, LLVM binutils (`llvm-ar`, `llvm-nm`, `llvm-objcopy`, `llvm-objdump`, `llvm-strip`), GNU binutils (`aarch64-linux-gnu-`, `arm-linux-gnueabi-`)
- Konfigurasi: `arch/arm64/configs/stock.config` digabung dengan `arch/arm64/configs/custom_rmx3357.config` melalui `scripts/kconfig/merge_config.sh -m`
- Dependensi: `bc`, `bison`, `flex`, `libssl-dev`, `pahole`, `zip`, `kmod`, `binutils-aarch64-linux-gnu`, `binutils-arm-linux-gnueabi`, `libelf-dev`, `ccache` (opsional)

```bash
# Kloning kernel dan tree vendor yang dipin berdampingan
git clone --recursive <url-repo-ini> kernel-4.19
git clone https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source vendor_repo
git -C vendor_repo checkout d345e9bed403a56e954104f08407605e82b2181e
mv vendor_repo/vendor ./vendor && rm -rf vendor_repo
ln -sfn "$PWD/kernel-4.19/drivers" ./drivers

# Jalankan build dan pengemasan
cd kernel-4.19
export CLANG_PATH=/path/to/clang-r416183b/bin
./scripts/build/build_kernel.sh
```

`scripts/build/build_kernel.sh` (symlink di `tools/build_kernel.sh`) memverifikasi SHA-256 `scripts/build/boot-rmx3357-stock-500.img` dan `scripts/build/magiskboot`, menerapkan patch vendor, lalu menggabungkan `stock.config` dengan `custom_rmx3357.config`. Build `release` juga menerapkan dan memverifikasi `release_rmx3357.config`. Skrip mengompilasi `Image.gz` dan modul, memeriksa KABI serta simbol layar sentuh, mengemas arsip modul, dan menulis image boot beserta `SHA256SUMS.txt` ke `OUT_DIR`.

GitHub Actions (`.github/workflows/ci.yml`) menjalankan `detect-changes`, `python-tests` (gate, skrip pendamping, dan `diagnostics/test_collect.py`), `build-kernel` untuk profil `release` dan `development` beserta verifikasi ekspor dan paket lewat `scripts/ci/rmx3357_stock/gate.py` di setiap build, `build-companion` (`bash -n` dan `shellcheck -s sh` serta penyertaan `rmx3357-neocore-modules.tar.gz` ke `rmx3357-neocore-companion.zip`), dan `publish` pada tag `v*`.

### Sumber

Realme memberi label basis kernel publik sebagai OS 13.0.0. NeoCore mengadaptasi basis tersebut untuk `RMX3357_13.1.0.500(CN01)` (F.28). Tautan di bawah bukan rilis sumber yang cocok dengan kernel pabrik F.28 maupun `fpsgo.ko` bawaannya; biner F.28 menyatakan `license=Proprietary`.

- [Realme Open Source Kernel Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source)
- [Realme Open Source Vendor Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source)
- [KernelSU-Next](https://github.com/KernelSU-Next/KernelSU-Next)
- [BakaSU](https://github.com/Baka-SU/BakaSU)
- [SuSFS](https://gitlab.com/simonpunk/susfs4ksu)
- [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount)
- [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)

### Lisensi

Dilisensikan di bawah GNU General Public License v3.0 atau yang lebih baru. Ketentuan lisensi alternatif atau komersial tersedia atas permintaan untuk bagian milik penulis proyek. Silakan hubungi [gimgiwer](https://github.com/gimgiwer).

Kode orisinal mandiri NeoCore milik gimgiwer (apa pun bahasanya) serta kontribusi kernel orisinal yang dapat dipisahkan dengan seluruh hak milik gimgiwer tercakup oleh [LICENSE](LICENSE) (`GPL-3.0-or-later`). Kernel Linux secara keseluruhan, termasuk perubahan yang terintegrasi, tetap berada di bawah [GPL-2.0-only dengan pengecualian syscall Linux](COPYING). KernelSU-Next menggunakan [GPLv3](KernelSU-Next/LICENSE) pada tingkat proyek dan [GPLv2](KernelSU-Next/kernel/LICENSE) untuk kode kernelnya. Lisensi file tertentu dan pemberitahuan pihak ketiga tetap berlaku. Ketentuan kontribusi tercantum di [CONTRIBUTING.md](CONTRIBUTING.md).

Sesuai pasal 7(c) dan 7(e) GPL-3.0-or-later, nama `NeoCore` dan `NeoCore Companion`, nama berkas rilis resmi (`boot-rmx3357-neocore*.img`, `rmx3357-neocore-*.zip`, `rmx3357-neocore-*.tar.gz`), serta ID modul pendamping (`rmx3357_neocore_companion`) dicadangkan untuk build resmi dari repositori ini. Build modifikasi dan fork harus menggunakan nama proyek, nama berkas, `id` modul, dan URL `updateJson` yang berbeda; atribusi faktual seperti "based on NeoCore" diperbolehkan.
