# Ядро NeoCore для Realme GT Neo 2T (RMX3357 / MT6893)

[🇺🇸 English](README.md) | [🇷🇺 Русский](README-ru.md) | [🇨🇳 中文](README-zh.md) | [🇮🇩 Bahasa Indonesia](README-id.md)

Ядро Linux 4.19.191 для **Realme GT Neo 2T** (`RMX3357` / `RE5469`) на платформе **MediaTek Dimensity 1200 5G** (`MT6893`). Собрано под стоковую прошивку `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / Android 13). Версия: `v2026.12.23`. Включает KernelSU-Next v3.5.0, BakaSU и SuSFS v1.5.5 в режиме SELinux Enforcing, а также поддержку Droidspaces, LXC, Docker и Podman без отдельных VINTF-модулей.

> **Ветка: `coloros-17` (экспериментальный порт)**
> Эта ветка ведёт порт **ColorOS 17 / Android 17** поверх `main` (`v2026.12.23`). Публичные релизы `releases/latest` собираются из `main`, а не из этой ветки.
>
> Основные отличия от `main`:
> - Бэкпорты для ColorOS 17: BPF (map/helper/ringbuf/batch-read, BTF), совместимость `uname` (`5.10.246`), `close_range`, binder oneway spam ABI, `CONFIG_BLK_CGROUP=y`, исправления DAMON и асинхронного slab reclaim.
> - Встроенные драйверы связи MT6893 (`CONFIG_WLAN_DRV_BUILD_IN=y`, `CONFIG_MODULE_FORCE_LOAD=y`) вместо стоковых модулей Wi-Fi/BT/GPS/FM (97 коллизий `X` в стоковом `gate.py` — ровно эти встроенные символы; все 515/515 обязательных экспортов на месте).
> - Быстрый переход `ON->DOZE` для панели `ams643ye01` и патч прототипа sensor notifier (`0004-vendor-sensor-notifier-prototype.patch`).
> - В релизном профиле `CONFIG_DYNAMIC_DEBUG` выключен: для `conninfra`/`fpsgo` работает заглушка `__dynamic_pr_debug` (`0x44b1d426`) в `kernel/printk/printk.c`; в `kernel/module.c` включена строгая проверка CRC (`CONFIG_MODVERSIONS`).
> - Сборка проверяет `check_coloros17_uapi.c`, CRC `__dynamic_pr_debug` и `board_gate.py`. В `scripts/ci/rmx3357_stock/` лежат `verify_cgroups419.py` и `verify_vendor419.py` (`verify_vendor419.py` рассчитан на старую раскладку с 9/10 внешними модулями, а для `lpdump` нужен raw-, не sparse-образ `super.img`).

[Сообщить об ошибке](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_ru.yml) · [Скачать collect.py](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/raw/refs/heads/main/diagnostics/collect.py)

### Содержание

- [Файлы релиза](#файлы-релиза)
- [Быстрая установка и возврат на сток](#быстрая-установка-и-возврат-на-сток)
- [Root и сокрытие (KernelSU-Next, BakaSU, SuSFS 1.5.5)](#root-и-сокрытие-kernelsu-next-bakasu-susfs-155)
- [Профили питания, планировщик и термоконтроль](#профили-питания-планировщик-и-термоконтроль)
- [Сеть, накопитель, звук и периферия](#сеть-накопитель-звук-и-периферия)
- [Отчёты об ошибках и диагностика](#отчёты-об-ошибках-и-диагностика)
- [Системные требования](#системные-требования)
- [Сборка из исходников](#сборка-из-исходников)
- [Источники](#источники)
- [Лицензии](#лицензии)

### Файлы релиза

| Файл | Назначение |
| :--- | :--- |
| `boot-rmx3357-neocore-dev-permissive.img` | Отладочное ядро с SELinux Permissive. Используйте только для диагностики. |
| `boot-rmx3357-neocore-dev.img` | Отладочное ядро с SELinux Enforcing. |
| `boot-rmx3357-neocore.img` | Образ `boot` (32 МБ) для стоковой ColorOS / realme UI в режиме SELinux Enforcing (`phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`). |
| `boot-rmx3357-stock-500.img` | Стоковый образ `RMX3357_13.1.0.500(CN01)` для отката. |
| `Image-dev.gz` | Сжатое отладочное ядро. |
| `Image.gz` | Сжатый образ ядра ARM64 для установщиков AnyKernel3 или ручной перепаковки. |
| `rmx3357-neocore-companion-dev.zip` | Компаньон для обоих отладочных образов. Обновляйте вручную вместе с ядром. |
| `rmx3357-neocore-companion.zip` | Модуль-компаньон для KernelSU-Next / Magisk (`service.sh`, `power_sync.sh`, `system.prop`, `/system/bin/neocore-modprobe` и дерево модулей `.ko`). |
| `rmx3357-neocore-modules-dev.tar.gz` | Загружаемые модули отладочного ядра. |
| `rmx3357-neocore-modules.tar.gz` | Очищенные от отладочных символов модули ядра (`=m`) с индексом `depmod` в каталоге `lib/modules/<krel>/`. |
| `update.json` | Манифест автообновления компаньона, публикуемый с каждым релизом. |
| `SHA256SUMS.txt` | Контрольные суммы SHA-256 всех файлов релиза. |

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
   Установите [KernelSU-Next Manager APK (v3.5.0)](https://github.com/KernelSU-Next/KernelSU-Next/releases), прошейте `rmx3357-neocore-companion.zip` в менеджере (описание модуля в [`userspace/README-ru.md`](userspace/README-ru.md)) и ещё раз перезагрузите смартфон.
4. Аппаратный безопасный режим — если установленный модуль мешает загрузке, нажмите **кнопку уменьшения громкости** (`KEY_VOLUMEDOWN`) три раза подряд во время старта. Драйвер ввода (`drivers/input/input.c` → `ksu_handle_input_handle_event()` в `KernelSU-Next/kernel/runtime/ksud_integration.c`) перехватит нажатия и отключит загрузку модулей на этот запуск.
5. Откат на стоковое ядро:
   ```bash
   adb reboot bootloader
   fastboot flash boot boot-rmx3357-stock-500.img
   fastboot reboot
   ```

### Root и сокрытие (KernelSU-Next, BakaSU, SuSFS 1.5.5)

KernelSU-Next v3.5.0 (UAPI 7, резервная сборка `33808`) встроен в `KernelSU-Next/kernel/` с ручными хуками VFS (`CONFIG_KSU_MANUAL_HOOK=y`) без зависимости от `kprobes` для основных перехватов. Права выдаются через изолированные дескрипторы `[ksu_driver_su]`; добавлены `KSU_IOCTL_LOOKUP_SYMBOLS`, `EVENT_SERVICES` и `KSU_IOCTL_SET_INIT_PGRP` для переноса `ksud` и root-сессий в группу процессов `init` (защита от `killProcessGroup`). Проверка менеджера (`apk_sign.c`, `throne_tracker.c`) сверяет подпись APK v2 (`KSU_NEXT_MANAGER_HASH`) без жёсткой привязки к имени пакета и ищет как `base.apk`, так и `KernelSU.apk`. Вызов `CHANGE_SPOOF_UNAME` в `supercall.c` обновляет `utsname()` под защитой `spoof_uname_lock` и `uts_sem`. Поддерживаются блокировки из cmdline (`kernelsu.force_feature=kernel_umount:1`), `kernelsu.block_modules`, ограничение `su` сессиями ADB и `adb_root` (с проверкой `init_user_ns`, root/init-прав и точного пути `/apex/com.android.adbd/bin/adbd`).

Подсистема BakaSU (`selinux_hide.c`, `patch_memory.c`, `lsm_hooks.c`) при старте находит неэкспортированные символы Linux 4.19 и патчит указатели LSM-хуков прямо в памяти ядра, обходя отсутствие экспорта `security_hook_heads`. Статус SELinux и пользовательские правила скрываются через защищённый RCU указатель `fake_state.ss`, а реальные проверки Enforcing для обычных приложений сохраняются.

SuSFS 1.5.5 (`fs/susfs.c`) отвечает за сокрытие в VFS для процессов с флагом `TASK_STRUCT_NON_ROOT_USER_APP_PROC`. Подсистема оставляет стандартные пути VFS и блокировки POSIX без перенаправления путей на лету, что предотвращает поломку баз SQLite WAL.

За скрытие дентри и каталогов отвечают `__d_lookup_rcu()` в `fs/dcache.c` (пропускает индексные дескрипторы с флагом `INODE_STATE_SUS_PATH` внутри RCU-секции) и `susfs_sus_ino_for_filldir64()` при чтении каталогов. Монтирования с `DEFAULT_SUS_MNT_ID` (`susfs_mnt_alloc_id`) вырезаются из `/proc/mounts`, `/proc/mountinfo`, `/proc/mountstats` и `/proc/[pid]/fdinfo/`. Вызов `vfs_statfs()` в `fs/statfs.c` поднимается по `mnt_parent` выше скрытых монтирований через `legitimize_mnt()` под `rcu_read_lock()`.

Для подмены метаданных, карт памяти и procfs используются RCU-таблицы `sus_path`, `sus_kstat` и `open_redirect`; подмена `dev`/`ino` в `/proc/[pid]/maps` через `susfs_sus_ino_for_show_map_vma()`; фильтр `kallsyms` (`CONFIG_KSU_SUSFS_HIDE_KSU_SUSFS_SYMBOLS=y`, убирает символы `ksu_`, `susfs_`, `ksud`); подмена `sys_newuname` через `susfs_spoof_uname()` (через static branch `susfs_uname_spoof_active` под `susfs_uname_spin_lock`); RCU-защищённая подмена `cmdline`/`bootconfig` (`fs/proc/cmdline.c`).

Для оверлеев модулей и Zygisk подходят [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) (`disable_umount = true`, так как `kernelsu.force_feature=kernel_umount:1` и NeoZygisk уже сами делают unmount) и [NeoZygisk](https://github.com/JingMatrix/NeoZygisk).

### Профили питания, планировщик и термоконтроль

На стоковой прошивке MediaTek `schedutil` часто задирает кластеры Cortex-A78 до 2.6–3.0 ГГц при обычной работе в интерфейсе, что повышает нагрев и расход заряда. В NeoCore частотные потолки задаются без блокировок в `get_next_freq()` (`kernel/sched/cpufreq_schedutil.c`) через `smp_load_acquire(&sched_power_profile)` и переключаются через `/proc/sys/kernel/sched_power_profile` (или sysfs-узел `power_profile`, обрабатываемый асинхронно через `sched_profile_work` во избежание дедлока на `attr_set->update_lock`).

| ID | Профиль | Little (ядра 0–3) | Mid (ядра 4–6) | Prime (ядро 7) | Задержки (up / down L-M-P) | Примечания |
| :---: | :--- | :---: | :---: | :---: | :---: | :--- |
| `0` | Суперэнергосбережение | 1.625 ГГц @ 906.25 мВ | Отключены через PPM (лимит 1.855 ГГц @ 893.75 мВ) | 1.998 ГГц @ 875 мВ | 1000-2000-3000 мкс / 15-10-10 мс | Средний кластер отключён через `mt_ppm_forcelimit_cpu_core`; запас GPU 10% (`10`/`100`); тач 180 Гц. |
| `1` | Энергосбережение | 1.625 ГГц @ 906.25 мВ | 1.985 ГГц @ 918.75 мВ | 2.141 ГГц @ 900 мВ | 1000-2000-2500 мкс / 15-10-10 мс | Активны все 8 ядер; запас GPU 10% (`10`/`100`); тач 360 Гц. |
| `2` | Баланс *(по умолчанию)* | 1.800 ГГц @ 950 мВ | 2.354 ГГц @ 1000 мВ | 2.713 ГГц @ 1000 мВ | 500-1500-2000 мкс / 15-12-12 мс | Основной режим; запас GPU 15% (`15`/`150`); тач 360 Гц. |
| `3` | Режим GT | 2.000 ГГц (без лимита) | 2.600 ГГц (без лимита) | 3.000 ГГц (без лимита) | 250-250-250 мкс / 30-30-30 мс | Лимиты сняты (`0` в таблице); запас GPU 15% (`15`/`150`); тач 360 Гц. |

Переключение профиля вручную из root-оболочки:
```bash
cat /proc/sys/kernel/sched_power_profile
su -c sysctl -w kernel.sched_power_profile=2
```

#### Тач-буст, таймер 360 Гц и защита от просадок

`drivers/input/input.c` запускает 35-мс EAS-буст на событиях `EV_ABS` (`BTN_TOUCH` или `INPUT_PROP_DIRECT`) с атомарным дебаунсом 60 мс (`atomic_long_cmpxchg()`) и учётом владения под `touch_boost_lock`, чтобы не сбрасывать активный буст от вендорного ORMS. Патч тачскрина `0003-vendor-touchpanel-persist-360hz-on-resume.patch` хранит `high_frame_value` под `ts->mutex` и восстанавливает его после сна (360 Гц в профилях 1–3, 180 Гц в профиле 0), а `0009-vendor-touchpanel-preserve-high-frame-in-game-mode.patch` повторно применяет `high_frame_value` при записи игрового режима и выводит регистры FT3518 `0x88`/`0x8A`.

При `CONFIG_HZ=360` период тика составляет $1000 / 360 \approx 2.777\text{ мс}$, что даёт ровно 3 тика на кадр 120 Гц (8.333 мс) и 6 тиков на кадр 60 Гц (16.666 мс). В `kernel/sched/rt.c` параметр `sysctl_sched_rr_timeslice` пересчитан через `(MSEC_PER_SEC * RR_TIMESLICE) / HZ` (100 мс при 360 Гц).

Контроллер MT6359/MT6359P DLPT (`pmic_throttling_dlpt.c`) срабатывает при `bat_percent_limit=15` для защиты от просадки ниже 3.4 В и отключается при ≥ 18%, при подключении зарядки или записи `0` в `bat_percent_limit` (`bat_percent_notify_spinlock` предотвращает пропуск перехода `LEVEL_1 -> LEVEL_0`). В `mtk_ppm_policy_pwr_thro.c` бюджеты `bat_per`, `bat_oc` и `low_bat` ведутся раздельно и выбирается минимальный ненулевой активный лимит вместо жёсткого сброса к 600 мВт. Патчи зарядки (`0001`, `0002`, `0005`) отдают паспортную ёмкость 4500 мА·ч (`4500000` мкА·ч) через `POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN` (проверка диапазона 100–20000 мА·ч с откатом на 4500 мА·ч), отдают реальную FCC (`charge_counter`) и `cycle_count`, а также включают `smart_chg_soh_support`.

В пространстве пользователя `power_sync.sh` связывает режимы питания ColorOS с `sched_power_profile` через Toybox `inotifyd` (фильтр `:cy`) и переносит потоки Bluetooth-аудио, MediaTek BT HAL и динамически найденные IRQ BTIF/BTCVSD на малые ядра 0–3. Скрипт `service.sh` останавливает отладочные службы MediaTek/ColorOS, оставляя `oiface` активным. Подробности в [`userspace/README-ru.md`](userspace/README-ru.md).

### Сеть, накопитель, звук и периферия

#### USB CDC NCM и сетевой стек

Протокол RNDIS отключён (`CONFIG_USB_CONFIGFS_RNDIS=n`) и заменён на CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`) с псевдонимом `rndis` в `f_ncm.c` для совместимости со штатным `init.rc`. В `u_ether.c` освобождаются `req->context` и `req->buf` при отключении, если `dev->port_usb` равен NULL; в `f_ncm.c` безопасно очищается `ncm->netdev` через `WRITE_ONCE` и отменяется `task_timer` в `ncm_disable()`, `ncm_set_alt()` и `ncm_unbind()`.

По умолчанию выбран алгоритм перегрузки `cubic` (также вкомпилированы `bbr` и `westwood`) и дисциплина очередей `fq_codel` (доступны `fq` и `cake`). Включены встроенный `CONFIG_WIREGUARD=y`, `CONFIG_NETFILTER_XT_TARGET_TPROXY=y`, таргеты `TTL`/`HL` и стек `nf_tables` с flow offload и расширенными выражениями (`CONFIG_NF_TABLES=y`, `CONFIG_NFT_NAT=y`, `CONFIG_NFT_MASQ=y`, `CONFIG_NFT_TPROXY=y`, `CONFIG_NFT_DUP_IPV4=y`, `CONFIG_NFT_DUP_IPV6=y`, `CONFIG_NFT_DUP_NETDEV=y`, `CONFIG_NFT_FWD_NETDEV=y`, `CONFIG_NFT_OSF=y`, `CONFIG_NFT_TUNNEL=y`, `CONFIG_NF_FLOW_TABLE=y`, `CONFIG_NFT_FLOW_OFFLOAD=y`). Включён `CONFIG_CIFS=y` для SMB3; `CONFIG_NFS_FS` отключён для совместимости с Android 13 VINTF.

```bash
# Пример: фиксация исходящего TTL/HL на 64 или монтирование SMB3
su -c iptables -t mangle -A POSTROUTING -j TTL --ttl-set 64
su -c ip6tables -t mangle -A POSTROUTING -j HL --hl-set 64
su -c mount -t cifs //192.168.1.100/Data /mnt/share -o username=user,password=pass,vers=3.0,iocharset=utf8
```

#### Контейнеры, усиленный UserNS и накопитель

Включены `PID_NS`, `NET_NS`, `IPC_NS`, `UTS_NS`, `CGROUP_DEVICE`, `CGROUP_FREEZER`, `CGROUP_PIDS`, `CFS_BANDWIDTH`, `CGROUP_NET_CLASSID`, `VETH`, `BRIDGE`, `BRIDGE_NETFILTER`, `MACVLAN`, `NETFILTER_XT_MATCH_ADDRTYPE`, `SYSVIPC`, `IP6_NF_NAT`, `IP6_NF_TARGET_MASQUERADE`, `NETFILTER_XT_SET`, `NETFILTER_XT_TARGET_LOG`, `NETFILTER_XT_TARGET_CHECKSUM`, `AUTOFS_FS`, `FANOTIFY` и `USER_NS`, и симлинки с префиксом для `CGRP_ROOT_NOPREFIX` в `kernel/cgroup/cgroup.c` для работы Droidspaces, LXC, Docker и Podman (systemd ≤ 257). `CONFIG_SYSVIPC` и `CONFIG_IP6_NF_NAT` вшиты и работают в рантайме, но скрыты в `/proc/config.gz` (`kernel/Makefile`), чтобы пройти Android 13 VINTF (`target-level="5"`) без отдельного юзерспейс-модуля. В `kernel/user_namespace.c` функции `create_user_ns()` и `unshare_userns()` требуют `CAP_SYS_ADMIN` в текущем пространстве имён и возвращают `-EPERM` непривилегированным процессам. Опции `CONFIG_IPVLAN`, `CONFIG_NET_L3_MASTER_DEV` и `CONFIG_CGROUP_NET_PRIO` отключены, так как они сдвигают смещение `net_device.dev_addr` (752 байта) в KABI MediaTek, а `CONFIG_FHANDLE` отключён ради VINTF.

Контроллер UFS 3.1 на MT6893 работает в одноочередном режиме (`use_blk_mq = false` в `drivers/scsi/ufs/ufshcd.c`) с планировщиком `noop` (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`) и троттлингом обратной записи (`CONFIG_BLK_WBT=y`, `CONFIG_BLK_WBT_SQ=y`, `CONFIG_BLK_WBT_MQ=y`), а `service.sh` выставляет параметры очереди (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`). В ядре по умолчанию заданы `vm_swappiness=100` и `watermark_scale_factor=150`; `CONFIG_ZRAM_WRITEBACK` отключён. В zram (`zcomp.c`) доступны `lzo`, `lzo-rle` (с 64-битными быстрыми путями ARM64), `lz4` (бэкпорт v1.10.0), `lz4hc`, `lz4kd` (очищенное 4 КБ ядро без дельты, `CONFIG_CRYPTO_LZ4KD=y`) и `zstd` (с исправлениями UB при нулевой базе); при распаковке проверяется полный размер страницы, а в `tools/testing/neocore/zram_algos_test.c` добавлен автономный ASan/UBSan-стенд для хоста.

#### Звук, USB-периферия и загружаемые модули `.ko`

В ядро вшиты UAC1/UAC2 (`CONFIG_SND_USB_AUDIO=y`), USB-ЦАП гаджет (`CONFIG_USB_CONFIGFS_F_UAC2=y`), USB MIDI и драйверы USB-UART (CH341, CP210x, FTDI, PL2303). Модули `=m` очищаются от отладочных символов, индексируются `depmod`, упаковываются в `rmx3357-neocore-modules.tar.gz` и включаются в `rmx3357-neocore-companion.zip`. Загрузка выполняется командой `su -c neocore-modprobe <модуль>`:

- Внешние USB Wi-Fi адаптеры 802.11a/b/g/n (`mac80211`, `ath9k_htc`, `carl9170`, `rt2800usb`, `rtl8187`, `rtl8xxxu`, `rndis_wlan`) с режимом монитора и инъекцией пакетов там, где это поддерживает чип (Atheros AR9271, Ralink RT3070, Realtek RTL8187 и т.д.; встроенный Wi-Fi 6 обслуживается вендорным `wlan_drv_gen4m`).
- SocketCAN (`can`, `can_raw`, `can_bcm`, `vcan`, `slcan`) для работы с CAN/OBD-II.
- SDR-приёмник Realtek RTL2832U (`dvb_usb_rtl28xxu`).
- Звуковая петля ALSA (`snd_aloop`), последовательный USB-гаджет (`g_serial`), USB-модемы (`option`), стек Bluetooth HCI (`btusb`, `bt_6lowpan`, `hci_vhci`, `bnep`, `hidp`), криптоинтерфейс `AF_ALG` (`algif_aead`, `algif_hash`) и `null_blk`.

#### Инварианты KABI, eBPF и диагностика

При сборке `build_kernel.sh` через `pahole` проверяет смещения и размеры структур (`net_device.dev_addr == 752`, `task_struct.thread == 3168`, `vfsmount == 64`, `sk_buff == 248`, `tcp_sock == 2248`, `inet_connection_sock == 1440`) и сильный символ `T oplus_touch_set_high_frame_rate`. `kernel/module.c` разрешает загрузку вендорных модулей при расхождении CRC (`TAINT_FORCED_MODULE`), `wmt_build_in_adapter.c` экспортирует `conn_dbg_add_log` для `wlan_drv_gen4m`, а `security/selinux/include/objsec.h` защищает `selinux_inode()` и `selinux_cred()` от разыменования NULL. Доступны AArch64 BPF JIT (`CONFIG_BPF_JIT_ALWAYS_ON=y`; `kernel.unprivileged_bpf_disabled` оставлен по умолчанию, чтобы ColorOS App Freeze мог открывать закреплённые BPF-карты из `system_server`), `kprobes`/`uprobes`, `CONFIG_PSTORE_RAM=y` (Ramoops через MediaTek `mboot_params`), `CONFIG_PRINTK_TIME=y` и `CONFIG_DYNAMIC_DEBUG=y` (оставлен в обоих профилях — `release` и `development`, так как вендорные `.ko` импортируют `__dynamic_pr_debug`). Последовательные и USB-консоли (`CONFIG_USB_SERIAL_CONSOLE`, `CONFIG_U_SERIAL_CONSOLE`, `CONFIG_SERIAL_8250_CONSOLE`, `CONFIG_PRINTK_MTK_UART_CONSOLE`) включены только в `development` и отключены в `release` (`arch/arm64/configs/release_rmx3357.config`).

### Отчёты об ошибках и диагностика

Подключите один телефон к компьютеру с Python 3.11+ и ADB и разрешите отладку по USB. Воспроизведите проблему и в каталоге загрузки выполните `python3 collect.py` (в Windows — `py -3 collect.py`). При проблемах со звуком Bluetooth оставьте воспроизведение включённым. Проверьте `report.json` внутри ZIP и прикрепите архив вручную в [форме сообщения об ошибке](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_ru.yml). Скрипт работает без root и сохраняет выбранные параметры системы и счётчики событий; полные журналы, имена устройств и адреса в ZIP не попадают. Часть значений может быть недоступна. Точные версии прошивки, ядра и компаньона укажите в форме.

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

Пайплайн GitHub Actions (`.github/workflows/ci.yml`) включает задания `detect-changes`, `python-tests` (проверки шлюза модулей, скриптов компаньона и `diagnostics/test_collect.py`), `build-kernel` для обоих профилей (`release` и `development`) с проверкой экспортов и упаковки через `scripts/ci/rmx3357_stock/gate.py` на каждой сборке, `build-companion` (`bash -n` и `shellcheck -s sh`, добавление `rmx3357-neocore-modules.tar.gz` в `rmx3357-neocore-companion.zip`) и `publish` при пуше тегов `v*`.

### Источники

Realme пометила открытую базу ядра как OS 13.0.0. NeoCore адаптирует её для `RMX3357_13.1.0.500(CN01)` (F.28). По ссылке ниже нет подтверждённых исходников, соответствующих заводскому ядру F.28 и его модулю `fpsgo.ko`. У заводского модуля указано `license=Proprietary`.

- [Realme Open Source Kernel Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source)
- [Realme Open Source Vendor Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source)
- [KernelSU-Next](https://github.com/KernelSU-Next/KernelSU-Next)
- [BakaSU](https://github.com/Baka-SU/BakaSU)
- [SuSFS](https://gitlab.com/simonpunk/susfs4ksu)
- [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount)
- [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)

### Лицензии

Распространяется под лицензией GNU General Public License v3.0 или более поздней версии. Для частей, принадлежащих автору проекта, по запросу доступны альтернативные или коммерческие условия лицензирования — свяжитесь с [gimgiwer](https://github.com/gimgiwer).

Самостоятельный оригинальный код NeoCore, права на который принадлежат gimgiwer (независимо от языка программирования), и отделимые оригинальные части изменений ядра, все права на которые принадлежат gimgiwer, покрываются [LICENSE](LICENSE) (`GPL-3.0-or-later`). Ядро Linux целиком, включая встроенные изменения, остаётся под [GPL-2.0-only с исключением для системных вызовов](COPYING). Для проекта KernelSU Next указана [GPLv3](KernelSU-Next/LICENSE), для его кода в ядре — [GPLv2](KernelSU-Next/kernel/LICENSE). Лицензии отдельных файлов и условия сторонних правообладателей сохраняют силу. Условия приёма вкладов описаны в [CONTRIBUTING.md](CONTRIBUTING.md).

В соответствии с пунктами 7(c) и 7(e) GPL-3.0-or-later названия `NeoCore` и `NeoCore Companion`, имена официальных файлов релиза (`boot-rmx3357-neocore*.img`, `rmx3357-neocore-*.zip`, `rmx3357-neocore-*.tar.gz`) и идентификатор модуля (`rmx3357_neocore_companion`) зарезервированы за официальными сборками из этого репозитория. Изменённые сборки и форки должны использовать собственное название, имена файлов, `id` модуля и URL `updateJson`; фактическое указание происхождения («на базе NeoCore» / «based on NeoCore») допускается.
