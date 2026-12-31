# История изменений

[🇺🇸 English](CHANGELOG.md) | [🇷🇺 Русский](CHANGELOG-ru.md) | [🇨🇳 中文](CHANGELOG-zh.md) | [🇮🇩 Bahasa Indonesia](CHANGELOG-id.md)

## [Unreleased]

### Сжатие (zram) и сеть
- Бэкпортированы `lzo-rle` и 64-битные быстрые пути ARM64 LZO с проверкой границ `dst` в Crypto API и защитой `ir < limit` в сканере нулей.
- Добавлен очищенный 4 КБ компрессор `lz4kd` без дельты (`CONFIG_CRYPTO_LZ4KD=y`) с исправлением UB при перекрытии `memcpy`, быстрым путём декодирования коротких смещений и проверками `dst`.
- Бэкпортированы компрессор и декомпрессор LZ4 v1.10.0 (`lib/lz4/lz4_v110.*`).
- Исправлен UB при нулевой базе в `zstd` (`lib/zstd/compress.c`), в `zcomp_decompress()` добавлена проверка полного размера `PAGE_SIZE`.
- Добавлен автономный хост-стенд ASan/UBSan (`tools/testing/neocore/zram_algos_test.c` и `zram_shim/`).
- В `arch/arm64/configs/custom_rmx3357.config` включены выражения `nf_tables` (`CONFIG_NFT_DUP_IPV4`, `CONFIG_NFT_DUP_IPV6`, `CONFIG_NFT_DUP_NETDEV`, `CONFIG_NFT_FWD_NETDEV`, `CONFIG_NFT_OSF`, `CONFIG_NFT_TUNNEL`).

### KernelSU-Next, SuSFS, экран, тачскрин и питание
- Версия KernelSU-Next обновлена до `v3.5.0` / `33808` (`30000 + 3808` коммитов на теге `v3.5.0`), портированы UID policy snapshots (`policy/uid_policy.{c,h}`, `KSU_IOCTL_GET_UID_POLICY_SNAPSHOT`, `KSU_IOCTL_GET_UID_POLICY_EVENT_FD`), `KERNEL_SU_UAPI_VERSION` поднят до `7`, а также перенесены безопасные фиксы из `legacy` (`require_load_policy_perm()`, `pr_warn_ratelimited()`, остановка точного поиска kallsyms, пересканирование при замене менеджера, `READ_ONCE`/`WRITE_ONCE` для `ksu_manager_appid`, `ksu_execveat_hook = false` при late-load и защита `ksu_observer_exit()`).
- Вызов `susfs_spoof_uname()` в `sys_newuname()` переведён на static branch `susfs_uname_spoof_active`; сериализован `selinux_hide_enabled` и инициализирован `fake_status` до первой подстановки; в `newfstat` возвращается суффикс `init.rc`.
- Бэкпортирован `close_range` для ARM64/compat; усилены reclaim/namespace helpers, общий GCE-клиент MTK DRM, nanohub, `mtk-vcodec`, регуляторы `imgsensor`, `imx355`, отмена `infrared_power_work`/обработчик OC и блокировки проверок UID в `oplus_connectivity_sla` / `oplus_score`.
- Настроены покластерные задержки `schedutil` (`1000-2000-3000`/`15-10-10`, `1000-2000-2500`/`15-10-10`, `500-1500-2000`/`15-12-12`, `250-250-250`/`30-30-30`), усилена защита парковки ядер PPM, ограничен минимум boost floor и добавлена заглушка `set_ui_ctrl`.
- Добавлены `FLASH_IOC_SET_TORCH_RAW` (31 шаг фонарика MT6360), двойной ALS-фильтр Smart Torch, мягкий старт в темноте, единый PT-лимит мощности и сериализация ошибок torch/strobe.
- Добавлены быстрый переход `ON->DOZE`, `DISPLAY_P3` `lcm_color_mode` и обработка `seed_mode` для `ams643ye01`; добавлена форма сигнала мягкого отклика для AW8697 0832.
- Сохранена живучесть Android configfs USB-устройств при отключении gadget; добавлены патчи `0005-vendor-charger-real-fcc-and-cycle-count.patch` и `0009-vendor-touchpanel-preserve-high-frame-in-game-mode.patch`.
- Передана синхронизация профилей встроенному демону `/system_ext/bin/neocore-power-sync` при его объявлении в `init.rmx3357_defaults.rc`; чтение `sched_power_profile` в `power_sync.sh` переведено на `cat` для mksh.

### Отличия ветки ColorOS 17 (`coloros-17`)
- В отличие от `main`, в `arch/arm64/configs/release_rmx3357.config` задано `# CONFIG_DYNAMIC_DEBUG is not set` (используется заглушка `__dynamic_pr_debug` `0x44b1d426` в `kernel/printk/printk.c`), а `kernel/module.c` выполняет строгую проверку CRC (`CONFIG_MODVERSIONS`).
- Встроены драйверы связи MT6893 с усилением BTIF (очередь ожидания по `seq` и ограниченный drain), встроенный предиктор `open_xgf` для FPSGO, мост SchedAssist `/proc/oplus_binder/ux_flag` (`0660 root:system`), совместимость `uname` `5.10.246` (`override_release()` и `coloros17_bpf_service()` под флагом `neocore.coloros17_bpf`), `CONFIG_BLK_CGROUP=y` и вендорные патчи `0004`, `0006`, `0007`, `0008`.
- Из `userspace/module/service.sh` убраны записи `persist.sys.hans.enable` и `sys.hans.enable`.

## [v2026.12.23] - 23.12.2026

### KernelSU-Next, BakaSU и SuSFS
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

### Контейнеры, KABI и совместимость с VINTF
- `arch/arm64/configs/custom_rmx3357.config`: включены `CONFIG_SYSVIPC`, `CONFIG_IP6_NF_NAT`, `CONFIG_IP6_NF_TARGET_MASQUERADE`, `CONFIG_NETFILTER_XT_SET`, `CONFIG_NETFILTER_XT_TARGET_LOG=y` (вместо `=m`), `CONFIG_NETFILTER_XT_TARGET_CHECKSUM`, `CONFIG_AUTOFS_FS`, `CONFIG_FANOTIFY` и `CONFIG_CGROUP_NET_CLASSID` для Droidspaces, LXC, Docker и Podman (systemd ≤ 257). `CONFIG_FHANDLE` оставлен выключенным для Android 13 VINTF, `CONFIG_CGROUP_NET_PRIO` — для KABI `net_device`.
- `arch/arm64/configs/release_rmx3357.config`: сохранён `CONFIG_DYNAMIC_DEBUG=y`, так как предсобранные вендорные модули Realme/MediaTek импортируют `__dynamic_pr_debug`.
- `include/linux/sched.h`: поля `sysvsem` и `sysvshm` вынесены в хвост `struct task_struct` на `CONFIG_ARM64` под `!defined(__GENKSYMS__)`, чтобы сохранить `task_struct.thread == 3168` и CRC `genksyms`.
- `kernel/cgroup/cgroup.c`: добавлен хелпер `cgroup_noprefix_link_name()` для симлинков с префиксом на `CGRP_ROOT_NOPREFIX`, проверка `IS_ERR()` до `cfile->kn` и удаление симлинка в `cgroup_rm_file()`.
- `kernel/Makefile`: маскировка `CONFIG_SYSVIPC` и `CONFIG_IP6_NF_NAT` в `config_data.gz` (`/proc/config.gz`) через `cmd_ikconfig_gzip`, чтобы Android 13 VINTF (`target-level="5"`) проходил без юзерспейс-модуля.

### Планировщик, питание, тачскрин и USB
- `kernel/sched/cpufreq_schedutil.c`: отложенное выполнение `power_profile_store()` через `sched_profile_work` во избежание дедлока на `attr_set->update_lock`; блокировка `policy->rwsem` через `cpufreq_cpu_get()` в `sugov_notify_eeff_cap_changed()`; быстрый выход из `sugov_apply_eeff_cap()` при `freq <= cap`; обновление задержек при включении оффлайн-кластера в `sugov_start()` через `sugov_profile_rate_limits()`; очистка `sg_cpu->sg_policy` перед `synchronize_sched()` в `sugov_stop()`.
- `kernel/sched/rt.c`: исправление целочисленного округления `sysctl_sched_rr_timeslice` при `CONFIG_HZ=360` (`(MSEC_PER_SEC * RR_TIMESLICE) / HZ`).
- `drivers/input/input.c`: учёт владения бустом (`touch_boost_own_input`, `touch_boost_own_scene`, `touch_boost_deadline_ms`) под `touch_boost_lock` для сохранения активного вендорного буста ORMS.
- `scripts/build/patches/0003-vendor-touchpanel-persist-360hz-on-resume.patch`: чтение/запись `g_tp` через `READ_ONCE`/`WRITE_ONCE`, пропуск записи по I2C в `oplus_touch_set_high_frame_rate()` во сне и при прошивке контроллера, блокировка `ts->mutex` при инициализации.
- `drivers/misc/mediatek/pmic/mt6359/v1/pmic_throttling_dlpt.c`, `mt6359p/v1/pmic_throttling_dlpt.c`: защита переходов `bat_percent_notify` спинлоком `bat_percent_notify_spinlock`, дренирование отложенных уведомлений в цикле и выход из троттлинга при `mtk_bat_percent_limit == 0`.
- `drivers/misc/mediatek/base/power/ppm_v3/src/mtk_ppm_policy_pwr_thro.c`: раздельный учёт бюджетов `bat_per`, `bat_oc` и `low_bat` через `ppm_pwrthro_effective_budget()` (минимальный ненулевой лимит) и инициализация лимитов кластеров до регистрации политики.
- `drivers/power/supply/{mediatek/battery/mtk_battery.c,mediatek/battery_common.c,mtk_battery.c}`, `charger_type.h`: запись через `WRITE_ONCE` в `batt_design_capacity_mah_set()` и предварительное объявление `struct device`.
- `drivers/usb/gadget/function/f_ncm.c`, `u_ether.c`, `drivers/usb/host/xhci-mtk.c`: обновление `ncm->netdev` через `WRITE_ONCE`, отмена `task_timer` и очистка отложенных TX skb в `ncm_set_alt()` / `ncm_disable()`, защита псевдонима `rndis` условием `#if !IS_ENABLED(CONFIG_USB_CONFIGFS_RNDIS)`, освобождение `req->context`/`req->buf` при отключении в `tx_complete()`, зануление `proc_files[idx]` после `proc_remove()`.
- `mm/damon/core.c`, `scripts/mkcompile_h`: добавлен `<linux/sched/task.h>` и кавычки для шаблона grep `' version '`.

### Конфигурация, сборка, модуль-компаньон, CI и документация
- `arch/arm64/configs/custom_rmx3357.config`: включены `CONFIG_NF_TABLES`, `CONFIG_NFT_*`, `CONFIG_NF_FLOW_TABLE`, `CONFIG_NFT_FLOW_OFFLOAD`, `CONFIG_BLK_WBT_SQ`, `CONFIG_CGROUP_PIDS`, `CONFIG_CFS_BANDWIDTH`, `CONFIG_NETFILTER_XT_MATCH_ADDRTYPE` и `CONFIG_TMPFS_POSIX_ACL`; явно отключены `CONFIG_CGROUP_NET_PRIO`, `CONFIG_IPVLAN` и `CONFIG_NET_L3_MASTER_DEV` для сохранения смещения `net_device.dev_addr` (752 байта).
- `kernel/user_namespace.c`: требование `ns_capable(current_user_ns(), CAP_SYS_ADMIN)` в `create_user_ns()` и `unshare_userns()` с возвратом `-EPERM` непривилегированным процессам.
- `scripts/build/build_kernel.sh`: сверка SHA-256 образов `boot-rmx3357-stock-500.img` и `magiskboot`, идемпотентное наложение вендорных патчей, проверка KABI-структур и сильного символа `T oplus_touch_set_high_frame_rate`, упаковка очищенных модулей `.ko` и индекса `depmod` в `rmx3357-neocore-modules.tar.gz`, сборка `boot-rmx3357-neocore.img` (SELinux Enforcing) и отладочного `boot-rmx3357-neocore-permissive.img` (SELinux Permissive) с параметрами `phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1` и генерация `SHA256SUMS.txt`.
- `userspace/module/`: добавлена утилита `/system/bin/neocore-modprobe`, стейджинг распаковки в `update-binary` до очистки `$MODPATH`, перенос файлов состояния `power_sync.sh` в `/dev/.power_sync_*` с динамическим поиском IRQ BT/BTIF и экспоненциальным отступом при сбоях; `kernel.unprivileged_bpf_disabled` оставлен по умолчанию для ColorOS App Freeze; `module.prop` обновлён до `v2026.12.23` (`versionCode=1797979500`) со ссылкой `updateJson` на `releases/latest/download/update.json`.
- `.github/workflows/ci.yml`, `scripts/ci/rmx3357_stock/gate.py`, `.github/dependabot.yml`: сборка обоих профилей (`release` и `development`) и проверка `gate.py` (515 требуемых экспортов, не-GPL проверки `P`, отсутствие коллизий `X`, сверка `Image`/`Module.symvers`, целостность архива модулей) на каждой сборке; добавлен job `python-tests` (включая `diagnostics/test_collect.py`); отключены PR Dependabot для `/Documentation/sphinx`; `update.json` публикуется в релизе, при этом `userspace/module/update.json` временно оставлен в git для миграции со старых установок `v2026.11.04`; в описание релиза добавлены ссылки на все 4 файла истории изменений.
- Документация: `README.md`, `userspace/README.md` и `CHANGELOG.md` разделены на английский, русский (`-ru`), китайский (`-zh`) и индонезийский (`-id`); из README убраны плашки, раздел лицензий перенесён вниз и связан с `CONTRIBUTING.md`.

## [v2026.11.04] - 04.11.2026

- В `Kbuild` возвращён `ifdef KSU_MANAGER_PACKAGE` без значения по умолчанию: ядро проверяет только подпись APK v2 (`KSU_NEXT_MANAGER_HASH`) без привязки к `com.rifsxd.ksunext`.
- В `throne_tracker.c` функция `my_actor` проверяет `KernelSU.apk` наряду с `base.apk`, копирование пути переведено на `strscpy()`.

## [v2026.10.30] - 30.10.2026

### Обновление KernelSU-Next до v3.4.2 (dev `b427a3f9`, UAPI 5, сборка `33605`)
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

## [v2026.10.13] - 13.10.2026

### Обновление KernelSU-Next до v3.4.1+ (dev `0a77550c`, UAPI 5, сборка `33333`)
- Обновление KernelSU-Next до `0a77550c` (UAPI v5), поддержка изолированных дескрипторов с `EVENT_SERVICES`, отложенный поиск менеджера через `task_work`, `kernelsu.block_modules`, ограничение `su` сессиями ADB и фиксация `kernel_umount:1` через cmdline.

### Скрытие SELinux и динамические LSM-хуки (BakaSU)
- Бэкпортирован `selinux_hide` для сокрытия статуса SELinux и добавленных правил политики.
- Добавлены динамический резолвер символов (`symbol_resolver.c`) и патчер памяти AArch64 (`patch_memory.c`, `lsm_hooks.c`) для перехвата таблиц LSM без экспорта `security_hook_heads`.
- Поддержка `adb_root`, проверка сертификата менеджера (`apk_sign.c`), отслеживание пакетов (throne tracker) и перенос сессий в группу процессов init (`KSU_IOCTL_SET_INIT_PGRP`).

### Виртуальная память, ZRAM, UFS 3.1 и Clang 12
- Установлены значения по умолчанию `vm_swappiness = 100` и `watermark_scale_factor = 150`.
- Выбран планировщик ввода-вывода `noop` (`CONFIG_DEFAULT_NOOP=y`, `CONFIG_DEFAULT_IOSCHED="noop"`), из `service.sh` убраны дублирующие вызовы sysctl.
- Включена 64-битная компиляция `dex2oat` (`dalvik.vm.dex2oat64.enabled=true`) в `system.prop`.
- Исправлены предупреждения Clang 12 о типах и знаковости в `eas_plus.c`, `hybridswap_stats.c` и `kernel/sysctl.c`.

### Диагностика, Ramoops, USB-консоль и `Image.gz`
- Включены `CONFIG_SECURITY_SELINUX_BOOTPARAM=y` и `CONFIG_PSTORE_RAM=y` для сохранения дампов паник и `dmesg` в Ramoops при тёплой перезагрузке через MediaTek `mboot_params`.
- Включены `CONFIG_USB_SERIAL_CONSOLE=y`, виртуальный COM-порт Android ConfigFS (`CONFIG_USB_CONFIGFS_SERIAL=y`, `CONFIG_U_SERIAL_CONSOLE=y`), модуль `g_serial.ko` (`CONFIG_USB_G_SERIAL=m`), `CONFIG_PRINTK_TIME=y` и `CONFIG_DYNAMIC_DEBUG=y`.
- В сборочный скрипт и CI добавлена выгрузка чистого `Image.gz` для установщиков AnyKernel3 и ручной перепаковки.

## [v2026.10.04] - 04.10.2026

- Включена передача паспортной ёмкости 4500 мА·ч (`charge_full_design`) и узлов OPlus Smart Charge SOH (`smart_chg_soh_support`).
- Настроено ограничение частот через DLPT на PMIC MT6359/MT6359P (порог `bat_percent_limit=15`) для защиты от просадки ниже 3.4 В; исправлена ошибка MediaTek PPM v3, снижавшая бюджет CPU до 600 мВт (ограничение Little 1.625 ГГц, Mid 1.985 ГГц, Prime 2.141 ГГц при 8 активных ядрах); `cpufreq_schedutil` связан с `ppm_low_bat_throttle_active`.
- Реализовано кэширование и восстановление частоты опроса тачскрина 360 Гц при выходе из сна в драйвере ядра.
- Перевод замера времени в `walt_suspend()` на `ktime_get_mono_fast_ns()` для устранения предупреждений `WARN_ON`.
- Глушение отладочных масок MediaTek gen4m Wi-Fi через `/proc/net/wlan/dbgLevel` в `service.sh`.

## [v2026.09.27] - 27.09.2026

- Устранена паника ядра (`sugov_update_shared+0x160` data abort) при отключении средних ядер подсистемой MediaTek PPM в глубоком сне: в `sugov_stop()` обнуление `WRITE_ONCE(sg_cpu->sg_policy, NULL)` перенесено за `synchronize_sched()`, добавлены ранние проверки на NULL в `sugov_update_shared()` и `sugov_update_single()`, в `sugov_next_freq_shared()` передаётся проверенный указатель `sg_policy`, а вызов `sugov_notify_eeff_cap_changed()` в `apply_sched_power_profile()` вынесен за `mutex_unlock(&sched_profile_mutex)`.

## [v2026.09.26] - 26.09.2026

- Удалён драйвер ZeroMount и связанные хуки VFS (`fs/zeromount.c`, `fs/namei.c`, `fs/open.c`), нарушавшие блокировки POSIX и журналы SQLite WAL (`-wal` / `-shm`). Системлесс-монтирование перенесено в пространство пользователя ([Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) и [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)).
- Обновлены `kernel/sched/cpufreq_schedutil.c` и `kernel/sched/cpufreq_schedutil_plus.c` с lockless-потолками кластеров (`sched_power_profile`) и `CPUFREQ_RELATION_H` при `CONFIG_NONLINEAR_FREQ_CTL=y`: `0` Суперэнергосбережение (Little 1.625 ГГц @ 906 мВ, Mid 1.855 ГГц @ 900 мВ, отключаются через PPM, Prime 1.998 ГГц @ 875 мВ); `1` Энергосбережение (Little 1.625 ГГц @ 906 мВ, Mid 1.985 ГГц @ 950 мВ, Prime 2.141 ГГц @ 900 мВ); `2` Баланс (Little 1.800 ГГц @ 950 мВ, Mid 2.354 ГГц @ 1000 мВ, Prime 2.463 ГГц @ 956 мВ); `3` Режим GT (сняты ограничения `2000 / 2600 / 3000 МГц`). Задержка роста частоты выставлена в `1000 / 1000 / 500 / 250 мкс` для профилей 0–3, задержка сброса — `20–30 мс`.
- Частота системного таймера переведена на `CONFIG_HZ=360` (период $1000 / 360 \approx 2.777\text{ мс}$: 3 тика на кадр 120 Гц и 6 тиков на кадр 60 Гц).
- Тач-буст в `drivers/input/input.c` ограничен событиями `EV_ABS` (`BTN_TOUCH` или `INPUT_PROP_DIRECT`) с атомарным дебаунсом 60 мс (`atomic_long_cmpxchg()`) и 35-мс бустом Oplus EAS.
- Протокол RNDIS заменён на USB CDC NCM (`CONFIG_USB_CONFIGFS_NCM=y`, `CONFIG_USB_NET_CDC_NCM=y`), исправлен UAF в `u_ether.c` при переполнении очереди (освобождение skb и возврат `NETDEV_TX_OK`), добавлена отмена `hrtimer` до удаления сетевого интерфейса.
- Стабилизирована подсистема SuSFS v1.5.5: добавлен `drop_super(s)` в `fs/statfs.c:vfs_ustat()`, заполнены все поля `generic_fillattr()` до подмены, хэш-таблицы переведены на RCU, вызовы `kern_path` и `GFP_KERNEL` вынесены из спинлоков, суперколлы `prctl`/`reboot` ограничены `current_uid().val == 0`.
- Интегрирован KernelSU-Next v3.4.0-legacy (`CONFIG_KSU_MANUAL_HOOK=y`), исправлена валидация путей в `ksu_try_umount()`, флаг `TASK_STRUCT_NON_ROOT_USER_APP_PROC` ограничен UID `>= 10000`, `ksu_handle_slow_avc_audit()` подключён к AVC SELinux.
- Восстановлены `cubic` + `fq_codel`, отключён `CONFIG_NFS_FS`, включён `CONFIG_CIFS=y`, глубина очереди UFS 3.1 увеличена до 256.
- В модуле `rmx3357-neocore-companion` добавлена маска `:cy` для `inotifyd` в `power_sync.sh`, настройки кучи ART вынесены в `system.prop`, а привязка потоков Bluetooth переведена на встроенные конструкции оболочки без форков.
