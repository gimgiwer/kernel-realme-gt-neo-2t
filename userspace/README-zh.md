# 真我 GT Neo2T（RMX3357）配套模块

[🇺🇸 English](README.md) | [🇷🇺 Русский](README-ru.md) | [🇨🇳 中文](README-zh.md) | [🇮🇩 Bahasa Indonesia](README-id.md)

适用于 `RMX3357_13.1.0.500(CN01)`（realme UI 4.0 / Android 13）上 KernelSU-Next 与 Magisk 的用户态配套模块（`rmx3357-neocore-companion.zip`）。版本：`v2026.12.23`。

### 目录结构

```text
userspace/
├── README.md
└── module/
    ├── META-INF/com/google/android/
    │   ├── update-binary             # 分阶段安装与 SELinux 标签恢复
    │   └── updater-script
    ├── module.prop                   # 模块元数据与 updateJson 地址
    ├── update.json                   # 供 v2026.11.04 迁移使用的临时旧版清单
    ├── system.prop                   # Zygote 启动前的 ART Dalvik VM 堆参数
    ├── service.sh                    # 开机后一次性系统调优脚本
    ├── power_sync.sh                 # 基于 inotifyd 的电源模式与蓝牙绑定守护进程
    └── system/bin/neocore-modprobe   # 随包 .ko 模块的 modprobe 封装
```

CI 生成的发布压缩包还会在 `modules/lib/modules/<krel>/` 下包含去调试符号的 `=m` 内核模块与 `depmod` 索引。CI 会自动生成 `update.json` 并作为 GitHub Release 文件发布（`releases/latest/download/update.json`）。`module.prop` 中请保持版本号一致，并使用递增的 Unix 时间戳作为 `versionCode`。

### 安装脚本（`update-binary`）

`update-binary` 会在与目标模块相同的文件系统上创建临时目录，校验必需文件并设置权限。替换前保留旧版备份，完成后恢复 SELinux 标签并清理旧版启动脚本。

### Zygote 启动前的 ART 参数（`system.prop`）

`system.prop` 在 `zygote64` 启动前通过 `resetprop` 设置 Dalvik VM 堆范围：

```ini
dalvik.vm.heapstartsize=12m
dalvik.vm.heapgrowthlimit=512m
dalvik.vm.heapsize=768m
dalvik.vm.heaptargetutilization=0.70
dalvik.vm.heapminfree=12m
dalvik.vm.heapmaxfree=48m
dalvik.vm.dex2oat64.enabled=true
```

### 开机服务（`service.sh`）

如果内置守护进程 `/system_ext/bin/neocore-power-sync` 可执行且 `/system_ext/etc/init/init.rmx3357_defaults.rc` 中声明了 `service neocore_power_sync `，`service.sh` 会直接退出并交由该守护进程接管开机调优与模式同步。否则，`service.sh` 等待 `sys.boot_completed=1` 后再延迟 5 秒，在均衡/GT 模式下预设 GED 余量，后台启动 `power_sync.sh --boot-ready`，执行一次性系统配置并调用 `power_sync.sh --sync-bt`：

- 停止联发科与 ColorOS 日志服务（`emdlogger`、`connsyslogger`、`mobile_log_d`、`bt_dump`、`wifi_dump`、`lbs_dbg`、`netdiag`、`common_dcs`、`criticallog`、`phoenix_log_manager`、`aee_aed*`），禁用 `persist.vendor.aee.log.status`，关闭 `/proc/net/wlan/dbgLevel`（`0xff:0x00`），保留 `oiface` 以维持帧率调度与 GPU DVFS。
- 开启 VFS 链接与 FIFO 保护（`protected_symlinks=1`、`protected_hardlinks=1`、`protected_fifos=2`、`protected_regular=2`），将 `/proc/config.gz` 权限设为 `root:system` `0440`。
- 设置 `/dev/cpuset/restricted/cpus`（`0-3`）、`/dev/cpuset/foreground/cpus`（`0-7`）、`sched_boost=0`、`sched_migration_cost_ns=200000`、`timer_migration=1` 及 GED GPU 参数（`gx_force_cpu_boost=0`、`boost_amp=1`）。每次回退写入（`dvfs_margin_value=15`、`gx_fb_dvfs_margin=150`）前会检查当前是否处于均衡/GT 模式或节点不存在，省电模式下跳过写入。
- 重新应用 UFS `/sys/block/sd*/queue` 参数（`nr_requests=256`、`read_ahead_kb=256`、`rq_affinity=1`、`nomerges=0`、`add_random=0`）、VM 参数（`swappiness=100`、`watermark_scale_factor=150`、`vfs_cache_pressure=100`）与 TCP 参数（`tcp_congestion_control=cubic`、`tcp_ecn=2`、`tcp_slow_start_after_idle=0`、`tcp_autocorking=0`、`tcp_fastopen=3`）。默认 I/O 调度器 `noop` 已在内核中启用（`CONFIG_DEFAULT_IOSCHED="noop"`）。

### 电源与蓝牙绑定守护进程（`power_sync.sh`）

如果 `/system_ext/bin/neocore-power-sync` 可执行，当 `/system_ext/etc/init/init.rmx3357_defaults.rc` 中存在 `service neocore_power_sync ` 时 `power_sync.sh` 会直接退出（`--sync-bt` 除外），否则执行 `exec /system_ext/bin/neocore-power-sync "$@"`。在 shell 回退模式下，`power_sync.sh` 使用 Toybox `inotifyd` 的 `:cy`（`close_write` / `moved_to`）掩码监听 `/data/system/users/0`（`settings_system.xml`、`settings_global.xml`）与 `/data/misc/bluetooth`（`cached_hci*`、`*bt*`、`*blue*`），避免调用 `settings get` 触发死循环。若无 `inotifyd`，仅执行一次同步后退出；若 `inotifyd` 在 10 秒内退出，则按 2–32 秒指数退避并在连续 6 次失败后停止。

防抖时间戳与缓存状态存放在 `/dev/.power_sync_last` 与 `/dev/.power_sync_deferred`，避免写入不支持普通文件的 cgroupfs `/dev/cpuset`。模式切换对应关系如下：

| ColorOS 设置 | 内核模式 | PPM 核心限制（`forcelimit_cpu_core`） | GED GPU 余量（`hal` / `gx_fb`） |
| :--- | :---: | :--- | :---: |
| `gt_mode_state_setting=1` | `3`（GT 模式） | `-1 -1 -1 -1 -1 -1` | `15` / `150` |
| `super_powersave_mode_state=1` | `0`（超级省电） | `-1 -1 0 0 -1 -1`（中核离线） | `10` / `100` |
| `low_power=1` | `1`（省电模式） | `-1 -1 -1 -1 -1 -1` | `10` / `100` |
| 默认 | `2`（均衡模式） | `-1 -1 -1 -1 -1 -1` | `15` / `150` |

在 `--sync-bt` 或蓝牙状态更新时，脚本会将 `com.android.bluetooth` 音频线程（`bt_a2dp_source_*`、`bt_stack_manage*`、`bta_media_*`、`BluetoothA2dp*`）、`android.hardware.bluetooth@1.1-service-mediatek`、health/power/thermal HAL 与 `mtkfusionrild` 移至 `/dev/cpuset/system-background` 并绑定到小核 `0-3`（`taskset -p 0f`），同时从 `/proc/interrupts` 动态解析蓝牙中断并分配至单个小核：

- `mtk btif tx dma irq` -> `01`（CPU 0）
- `mtk btif rx dma irq` -> `02`（CPU 1）
- `BTIF_WAKEUP_IRQ` -> `04`（CPU 2）
- `mtk btif irq` 与 `BTCVSD_ISR_Handle` -> `08`（CPU 3）

### 模块加载封装（`neocore-modprobe`）

`/system/bin/neocore-modprobe` 仅在 `/data/adb/modules/rmx3357_neocore_companion/modules/lib/modules/$(uname -r)` 中查找可读且非空的 `modules.dep`。版本号必须完全一致（含末尾 `+`），并拒绝软链接目录或索引。调用 Toybox 时传递版本目录，调用 BusyBox 时传递模块树根目录。

```bash
su -c neocore-modprobe ath9k_htc
su -c neocore-modprobe can_raw
su -c neocore-modprobe dvb_usb_rtl28xxu
su -c neocore-modprobe snd_aloop
su -c neocore-modprobe g_serial
su -c neocore-modprobe algif_aead
```

### 安装

在 KernelSU-Next Manager 或 Magisk 中刷入 `rmx3357-neocore-companion.zip` 并重启手机。

> **ColorOS 17 F20：** 该模块在 F20 上为**可选**，仅在需要通过 `neocore-modprobe` 加载额外 `=m` USB `.ko` 驱动（如 `ath9k_htc`、`can_raw`、`dvb_usb_rtl28xxu`、`snd_aloop`、`g_serial`、`algif_aead` 等）时使用：
> - `service.sh` 与 `power_sync.sh` 启动后会直接退出，将开机调优、日志清理、UFS/TCP/VM 参数、蓝牙绑核与电源模式同步移交 ROM 内置的 `/system_ext/bin/neocore-power-sync` 守护进程（`init.rmx3357_defaults.rc`）。
> - `system.prop` 在 F20 上同样已被覆盖：`dalvik.vm.dex2oat64.enabled=true`、`dalvik.vm.dex2oat-Xms=64m`、`dalvik.vm.dex2oat-Xmx=512m`（避免 32 位 `dex2oat` OOM 并满足 RegionSpace 的 `low_4gb` 约束）、`heapstartsize=12m`、`heapminfree=12m`、`heapmaxfree=48m` 以及 `heaptargetutilization=0.70` 均已原生生效。
> - F20 有意采用 `dalvik.vm.heapgrowthlimit=384m` 与 `dalvik.vm.heapsize=512m`（与 `vendor.oplus.dalvik.vm.*` 一致），以兼顾 8 GB 与 12 GB 机型的 RAM/LMK 平衡并缩短 GC 停顿；配套模块中的 `512m`/`768m` 面向原厂 12 GB realme UI 4.0，F20 无需使用。
