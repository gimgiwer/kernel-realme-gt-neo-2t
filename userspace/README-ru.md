# Модуль-компаньон для Realme GT Neo 2T (RMX3357)

[🇺🇸 English](README.md) | [🇷🇺 Русский](README-ru.md) | [🇨🇳 中文](README-zh.md) | [🇮🇩 Bahasa Indonesia](README-id.md)

Модуль-компаньон (`rmx3357-neocore-companion.zip`) для KernelSU-Next и Magisk на `RMX3357_13.1.0.500(CN01)` (realme UI 4.0 / Android 13). Версия: `v2026.12.23`.

### Состав каталога

```text
userspace/
├── README.md
└── module/
    ├── META-INF/com/google/android/
    │   ├── update-binary             # Установщик со стейджингом и SELinux-метками
    │   └── updater-script
    ├── module.prop                   # Метаданные модуля и ссылка updateJson
    ├── update.json                   # Временный легаси-манифест для миграции с v2026.11.04
    ├── system.prop                   # Свойства кучи ART Dalvik VM до старта Zygote
    ├── service.sh                    # Однократная настройка после загрузки
    ├── power_sync.sh                 # Событийный демон профилей питания и BT IRQ
    └── system/bin/neocore-modprobe   # Обёртка modprobe для комплектных модулей .ko
```

Релизные архивы из CI дополнительно содержат очищенные модули ядра (`=m`) и индекс `depmod` в каталоге `modules/lib/modules/<krel>/`. CI генерирует `update.json` и публикует его в файлах релиза GitHub (`releases/latest/download/update.json`). В `module.prop` указывайте ту же версию и возрастающий Unix timestamp в `versionCode`.

### Установщик (`update-binary`)

`update-binary` проверяет нужные файлы и выставляет права во временном каталоге на той же файловой системе, что и установленный модуль. Старая версия сохраняется как резервная копия до подмены, после чего обновляются SELinux-метки и удаляются старые скрипты.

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

Если встроенный демон `/system_ext/bin/neocore-power-sync` исполняем и в `/system_ext/etc/init/init.rmx3357_defaults.rc` объявлен `service neocore_power_sync `, `service.sh` сразу завершается и передаёт настройку и синхронизацию профилей этому демону. Иначе `service.sh` ждёт `sys.boot_completed=1` и 5 секунд, задаёт резервные значения GED в профилях «Баланс»/GT, запускает `power_sync.sh --boot-ready` в фоне, выполняет однократную настройку системы и вызывает `power_sync.sh --sync-bt`:

- Останавливает логгеры MediaTek и ColorOS (`emdlogger`, `connsyslogger`, `mobile_log_d`, `bt_dump`, `wifi_dump`, `lbs_dbg`, `netdiag`, `common_dcs`, `criticallog`, `phoenix_log_manager`, `aee_aed*`), отключает `persist.vendor.aee.log.status`, глушит `/proc/net/wlan/dbgLevel` (`0xff:0x00`). Служба `oiface` остаётся активной для игрового фреймпейсинга и GPU DVFS.
- Включает защиту ссылок и FIFO в VFS (`protected_symlinks=1`, `protected_hardlinks=1`, `protected_fifos=2`, `protected_regular=2`) и выставляет права `root:system` `0440` на `/proc/config.gz`.
- Настраивает `/dev/cpuset/restricted/cpus` (`0-3`), `/dev/cpuset/foreground/cpus` (`0-7`), `sched_boost=0`, `sched_migration_cost_ns=200000`, `timer_migration=1` и узлы GED GPU (`gx_force_cpu_boost=0`, `boost_amp=1`). Перед каждой резервной записью (`dvfs_margin_value=15`, `gx_fb_dvfs_margin=150`) служба проверяет, выбран ли режим «Баланс» или GT либо отсутствует ли узел профиля. Если активен режим энергосбережения, запись пропускается. Между проверкой и записью Android init всё ещё может сменить профиль.
- Повторно выставляет параметры очередей `/sys/block/sd*/queue` (`nr_requests=256`, `read_ahead_kb=256`, `rq_affinity=1`, `nomerges=0`, `add_random=0`), виртуальной памяти (`swappiness=100`, `watermark_scale_factor=150`, `vfs_cache_pressure=100`) и стека TCP (`tcp_congestion_control=cubic`, `tcp_ecn=2`, `tcp_slow_start_after_idle=0`, `tcp_autocorking=0`, `tcp_fastopen=3`). Планировщик `noop` задан по умолчанию в ядре (`CONFIG_DEFAULT_IOSCHED="noop"`).

### Демон профилей питания и привязки Bluetooth (`power_sync.sh`)

Если `/system_ext/bin/neocore-power-sync` исполняем, `power_sync.sh` завершается при наличии `service neocore_power_sync ` в `/system_ext/etc/init/init.rmx3357_defaults.rc` (кроме вызова `--sync-bt`) либо передаёт управление через `exec /system_ext/bin/neocore-power-sync "$@"`. В резервном shell-режиме `power_sync.sh` отслеживает изменения в `/data/system/users/0` (`settings_system.xml`, `settings_global.xml`) и `/data/misc/bluetooth` (`cached_hci*`, `*bt*`, `*blue*`) через Toybox `inotifyd` с маской `:cy` (`close_write` / `moved_to`), чтобы чтение настроек командой `settings get` не вызывало повторных срабатываний. При отсутствии `inotifyd` скрипт выполняет однократную синхронизацию и завершается; при раннем выходе `inotifyd` (< 10 секунд) применяется экспоненциальная пауза от 2 до 32 секунд с остановкой на 6-м быстром сбое подряд.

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

> **ColorOS 17 F20:** На F20 этот модуль **опционален** и нужен только тем, кто загружает дополнительные `=m` USB-модули `.ko` (`ath9k_htc`, `can_raw`, `dvb_usb_rtl28xxu`, `snd_aloop`, `g_serial`, `algif_aead` и др.) через `neocore-modprobe`:
> - `service.sh` и `power_sync.sh` сразу завершаются и отдают стартовый тюн, остановку логгеров, параметры UFS/TCP/VM, привязку Bluetooth и синхронизацию профилей встроенному в прошивку демону `/system_ext/bin/neocore-power-sync` (`init.rmx3357_defaults.rc`).
> - `system.prop` на F20 тоже не требуется: `dalvik.vm.dex2oat64.enabled=true`, `dalvik.vm.dex2oat-Xms=64m`, `dalvik.vm.dex2oat-Xmx=512m` (устраняют OOM 32-битного `dex2oat` с соблюдением инварианта `low_4gb` для RegionSpace), `heapstartsize=12m`, `heapminfree=12m`, `heapmaxfree=48m` и `heaptargetutilization=0.70` уже активны нативно.
> - В F20 намеренно заданы `dalvik.vm.heapgrowthlimit=384m` и `dalvik.vm.heapsize=512m` (совпадают с `vendor.oplus.dalvik.vm.*`) ради баланса RAM/LMK на версиях 8 и 12 ГБ и более коротких GC-пауз; значения `512m`/`768m` из компаньона рассчитаны на стоковую 12 ГБ realme UI 4.0 и на F20 не нужны.
