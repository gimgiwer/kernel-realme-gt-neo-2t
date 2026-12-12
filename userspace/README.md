# Realme GT Neo 2T (RMX3357) companion module

Userspace companion module (`rmx3357-neocore-companion.zip`) for KernelSU-Next and Magisk on `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / Android 13). Version: **v2026.12.10**.

[English](#english) | [Русский](#русский)

---

<a name="english"></a>
## English

### Directory layout

```text
userspace/
├── README.md
└── module/
    ├── META-INF/com/google/android/
    │   ├── update-binary             # Staged installer and SELinux labeling
    │   └── updater-script
    ├── module.prop                   # Module metadata and updateJson URL
    ├── update.json                   # KernelSU-Next / Magisk update manifest
    ├── system.prop                   # Pre-Zygote ART Dalvik VM heap properties
    ├── service.sh                    # Post-boot one-shot system setup
    ├── power_sync.sh                 # inotifyd power profile and BT affinity daemon
    └── system/bin/neocore-modprobe   # modprobe wrapper for bundled .ko modules
```

Release zips produced by CI also bundle stripped kernel modules (`=m`) and `depmod` metadata under `modules/lib/modules/<krel>/`. Use the same version and an increasing Unix timestamp as `versionCode` in `module.prop` and `update.json`.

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

`service.sh` waits for `sys.boot_completed=1` plus 5 seconds, runs one-shot system configuration, invokes `power_sync.sh --sync-bt`, and starts `power_sync.sh` in the background if not already running:

- Stops MediaTek and ColorOS loggers (`emdlogger`, `connsyslogger`, `mobile_log_d`, `bt_dump`, `wifi_dump`, `lbs_dbg`, `netdiag`, `common_dcs`, `criticallog`, `phoenix_log_manager`, `aee_aed*`), disables `persist.sys.hans.enable`, `sys.hans.enable`, and `persist.vendor.aee.log.status`, and silences `/proc/net/wlan/dbgLevel` (`0xff:0x00`). Keeps `oiface` running for game frame pacing and GPU DVFS.
- Enables VFS link protections (`protected_symlinks=1`, `protected_hardlinks=1`, `protected_fifos=2`, `protected_regular=2`) and sets `/proc/config.gz` to `root:system` with mode `0440`.
- Sets `/dev/cpuset/restricted/cpus` (`0-3`), `/dev/cpuset/foreground/cpus` (`0-7`), `sched_boost=0`, `sched_migration_cost_ns=200000`, `timer_migration=1`, and GED GPU nodes (`gx_force_cpu_boost=0`, `boost_amp=1`). Before each fallback write (`dvfs_margin_value=15`, `gx_fb_dvfs_margin=150`), the service checks whether the profile reads as Balanced or GT, or the node is absent. A power-saving profile skips that write. Android init can still change the profile between a check and its write.
- Reapplies UFS `/sys/block/sd*/queue` settings (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`), VM sysctls (`swappiness=100`, `watermark_scale_factor=150`, `vfs_cache_pressure=100`), and TCP settings (`tcp_congestion_control=cubic`, `tcp_ecn=2`, `tcp_slow_start_after_idle=0`, `tcp_autocorking=0`, `tcp_fastopen=3`). The default `noop` I/O scheduler is built into the kernel (`CONFIG_DEFAULT_IOSCHED="noop"`).

### Power and Bluetooth affinity daemon (`power_sync.sh`)

`power_sync.sh` watches `/data/system/users/0` (`settings_system.xml`, `settings_global.xml`) and `/data/misc/bluetooth` (`cached_hci*`, `*bt*`, `*blue*`) through Toybox `inotifyd` with `:cy` (`close_write` / `moved_to`) masks. Using `:cy` stops read-loop re-triggers when querying Android `settings`. If `inotifyd` is unavailable, the script performs a one-shot sync and exits; if watched directories are missing or `inotifyd` exits faster than 10 seconds, it backs off from 2 to 32 seconds (64 s cap) and stops on the 6th consecutive fast failure.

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

---

<a name="русский"></a>
## Русский

Модуль-компаньон (`rmx3357-neocore-companion.zip`) для KernelSU-Next и Magisk на `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / Android 13). Версия: **v2026.12.10**.

### Состав каталога

```text
userspace/
├── README.md
└── module/
    ├── META-INF/com/google/android/
    │   ├── update-binary             # Установщик со стейджингом и SELinux-метками
    │   └── updater-script
    ├── module.prop                   # Метаданные модуля и ссылка updateJson
    ├── update.json                   # Манифест автообновления KernelSU-Next / Magisk
    ├── system.prop                   # Свойства кучи ART Dalvik VM до старта Zygote
    ├── service.sh                    # Однократная настройка после загрузки
    ├── power_sync.sh                 # Событийный демон профилей питания и BT IRQ
    └── system/bin/neocore-modprobe   # Обёртка modprobe для комплектных модулей .ko
```

Релизные архивы из CI дополнительно содержат очищенные модули ядра (`=m`) и индекс `depmod` в каталоге `modules/lib/modules/<krel>/`.

### Установщик (`update-binary`)

See [Installer](#installer-update-binary).

### Параметры ART до старта Zygote (`system.prop`)

`system.prop` задаёт размеры кучи Dalvik через `resetprop` до запуска `zygote64`:

```ini
dalvik.vm.heapstartsize=12m
dalvik.vm.heapgrowthlimit=512m
dalvik.vm.heapsize=768m
dalvik.vm.heaptargetutilization=0.70
dalvik.vm.heapminfree=12m
dalvik.vm.heapmaxfree=48m
dalvik.vm.dex2oat64.enabled=true
```

### Загрузочный сервис (`service.sh`)

`service.sh` ждёт `sys.boot_completed=1` и 5 секунд, выполняет однократную настройку системы, вызывает `power_sync.sh --sync-bt` и запускает фоновый процесс `power_sync.sh`:

- Останавливает логгеры MediaTek и ColorOS (`emdlogger`, `connsyslogger`, `mobile_log_d`, `bt_dump`, `wifi_dump`, `lbs_dbg`, `netdiag`, `common_dcs`, `criticallog`, `phoenix_log_manager`, `aee_aed*`), отключает `persist.sys.hans.enable`, `sys.hans.enable` и `persist.vendor.aee.log.status`, глушит `/proc/net/wlan/dbgLevel` (`0xff:0x00`). Служба `oiface` остаётся активной для игрового фреймпейсинга и GPU DVFS.
- Включает защиту ссылок и FIFO в VFS (`protected_symlinks=1`, `protected_hardlinks=1`, `protected_fifos=2`, `protected_regular=2`) и выставляет права `root:system` `0440` на `/proc/config.gz`.
- Настраивает `/dev/cpuset/restricted/cpus` (`0-3`), `/dev/cpuset/foreground/cpus` (`0-7`), `sched_boost=0`, `sched_migration_cost_ns=200000`, `timer_migration=1` и узлы GED GPU (`gx_force_cpu_boost=0`, `boost_amp=1`). Перед каждой резервной записью (`dvfs_margin_value=15`, `gx_fb_dvfs_margin=150`) служба проверяет, выбран ли режим «Баланс» или GT либо отсутствует ли узел профиля. Если служба видит режим энергосбережения, она пропускает запись. Между проверкой и записью Android init всё ещё может сменить профиль.
- Повторно выставляет параметры очередей `/sys/block/sd*/queue` (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`), виртуальной памяти (`swappiness=100`, `watermark_scale_factor=150`, `vfs_cache_pressure=100`) и стека TCP (`tcp_congestion_control=cubic`, `tcp_ecn=2`, `tcp_slow_start_after_idle=0`, `tcp_autocorking=0`, `tcp_fastopen=3`). Планировщик `noop` задан по умолчанию в ядре (`CONFIG_DEFAULT_IOSCHED="noop"`).

### Демон профилей питания и привязки Bluetooth (`power_sync.sh`)

`power_sync.sh` отслеживает изменения в `/data/system/users/0` (`settings_system.xml`, `settings_global.xml`) и `/data/misc/bluetooth` (`cached_hci*`, `*bt*`, `*blue*`) через Toybox `inotifyd` с маской `:cy` (`close_write` / `moved_to`), чтобы чтение настроек командой `settings get` не вызывало повторных срабатываний. При отсутствии `inotifyd` скрипт выполняет однократную синхронизацию и завершается; при раннем выходе `inotifyd` (< 10 секунд) применяется экспоненциальная пауза от 2 до 32 секунд с остановкой на 6-м быстром сбое подряд.

Файлы состояния и антидребезга хранятся в `/dev/.power_sync_last` и `/dev/.power_sync_deferred`, а не в cgroupfs `/dev/cpuset`, где нельзя создавать обычные файлы. Приоритет переключения `/proc/sys/kernel/sched_power_profile`:

| Настройка ColorOS | Профиль ядра | Лимит ядер PPM (`forcelimit_cpu_core`) | Запас GED GPU (`hal` / `gx_fb`) |
| :--- | :---: | :--- | :---: |
| `gt_mode_state_setting=1` | `3` (Режим GT) | `-1 -1 -1 -1 -1 -1` | `15` / `150` |
| `super_powersave_mode_state=1` | `0` (Суперэнергосбережение) | `-1 -1 0 0 -1 -1` (Mid отключены) | `10` / `100` |
| `low_power=1` | `1` (Энергосбережение) | `-1 -1 -1 -1 -1 -1` | `10` / `100` |
| По умолчанию | `2` (Баланс) | `-1 -1 -1 -1 -1 -1` | `15` / `150` |

В режиме `--sync-bt` и при изменении состояния Bluetooth скрипт переносит потоки `com.android.bluetooth` (`bt_a2dp_source_*`, `bt_stack_manage*`, `bta_media_*`, `BluetoothA2dp*`), службу `android.hardware.bluetooth@1.1-service-mediatek`, сервисы health/power/thermal HAL и `mtkfusionrild` в `/dev/cpuset/system-background`, фиксируя потоки на ядрах `0-3` (`taskset -p 0f`). Номера прерываний BT считываются динамически из `/proc/interrupts`:

- `mtk btif tx dma irq` -> `01` (ядро 0)
- `mtk btif rx dma irq` -> `02` (ядро 1)
- `BTIF_WAKEUP_IRQ` -> `04` (ядро 2)
- `mtk btif irq` и `BTCVSD_ISR_Handle` -> `08` (ядро 3)

### Загрузка модулей (`neocore-modprobe`)

`/system/bin/neocore-modprobe` ищет доступный для чтения непустой файл `modules.dep` только в `/data/adb/modules/rmx3357_neocore_companion/modules/lib/modules/$(uname -r)`. Имя каталога должно точно совпадать с версией ядра, включая `+` на конце, если он есть. Каталог версии и сам индекс не могут быть символьными ссылками. Обёртка передаёт Toybox каталог версии, а BusyBox — корень дерева модулей.

```bash
su -c neocore-modprobe ath9k_htc
su -c neocore-modprobe can_raw
su -c neocore-modprobe dvb_usb_rtl28xxu
su -c neocore-modprobe snd_aloop
su -c neocore-modprobe g_serial
su -c neocore-modprobe algif_aead
```

### Установка

Прошейте `rmx3357-neocore-companion.zip` через KernelSU-Next Manager или Magisk и перезагрузите смартфон.
