# 面向真我 GT Neo2T（RMX3357 / MT6893）的 NeoCore 内核

[🇺🇸 English](README.md) | [🇷🇺 Русский](README-ru.md) | [🇨🇳 中文](README-zh.md) | [🇮🇩 Bahasa Indonesia](README-id.md)

面向 **真我 GT Neo2T**（`RMX3357` / `RE5469`、**联发科天玑 1200 5G / MT6893**）的 Linux 4.19.191 自定义内核。`coloros-17` 分支是基于 `main` 的 **ColorOS 17 / Android 17** 实验性移植；正式发布 `releases/latest` 来自 `main`。内核集成 KernelSU-Next v3.5.0、BakaSU 与 SuSFS v1.5.5（保持 SELinux Enforcing），并原生支持 Droidspaces、LXC、Docker 与 Podman（`CONFIG_BLK_CGROUP=y`），无需额外的 VINTF 模块。

[反馈问题](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_en.yml) · [下载 collect.py](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/raw/refs/heads/main/diagnostics/collect.py)

### 目录

- [发布文件](#发布文件)
- [快速刷入与回滚](#快速刷入与回滚)
- [Root 与隐藏（KernelSU-Next、BakaSU、SuSFS 1.5.5）](#root-与隐藏kernelsu-nextbakasususfs-155)
- [电源配置、调度与温控](#电源配置调度与温控)
- [网络、存储、音频与外设](#网络存储音频与外设)
- [问题反馈与诊断](#问题反馈与诊断)
- [系统要求](#系统要求)
- [从源码构建](#从源码构建)
- [来源](#来源)
- [许可说明](#许可说明)

### 发布文件

| 文件 | 说明 |
| :--- | :--- |
| `boot-rmx3357-neocore-dev-permissive.img` | 开发配置内核（SELinux Permissive），仅限调试使用。 |
| `boot-rmx3357-neocore-dev.img` | 开发配置内核（SELinux Enforcing）。 |
| `boot-rmx3357-neocore.img` | 适用于原厂 ColorOS / realme UI 的 32 MiB fastboot boot 镜像，SELinux Enforcing（`phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`）。 |
| `boot-rmx3357-stock-500.img` | 原厂 `RMX3357_13.1.0.500(CN01)` 回滚 boot 镜像。 |
| `Image-dev.gz` | 压缩后的开发配置内核镜像。 |
| `Image.gz` | 独立压缩的 ARM64 内核镜像，供 AnyKernel3 或手动打包使用。 |
| `rmx3357-neocore-companion-dev.zip` | 适用于上述两份开发镜像的配套模块，请随对应内核手动更新。 |
| `rmx3357-neocore-companion.zip` | KernelSU-Next / Magisk 配套模块（含 `service.sh`、`power_sync.sh`、`system.prop`、`/system/bin/neocore-modprobe` 与去符号 `.ko` 模块）。 |
| `rmx3357-neocore-modules-dev.tar.gz` | 开发配置对应的可加载模块压缩包。 |
| `rmx3357-neocore-modules.tar.gz` | 去调试符号的 `=m` 内核模块及 `depmod` 索引（位于 `lib/modules/<krel>/`）。 |
| `update.json` | 随每次发布附带的配套模块更新清单。 |
| `SHA256SUMS.txt` | 全部发布文件的 SHA-256 校验和。 |

请确保内核与配套模块来自同一发布版本及同一配置（`release` 或 `development`）。本地构建默认使用 `development`；如需本地构建 `release`，请设置 `NEOCORE_BUILD_PROFILE=release` 并指定独立的 `OUT_DIR`。

### 快速刷入与回滚

刷入前请先解锁 Bootloader 并备份原厂 `boot.img`。

1. 重启至 Bootloader 并确认 fastboot 连接：
   ```bash
   adb reboot bootloader
   fastboot devices
   ```
2. 刷入匹配系统的 NeoCore boot 镜像：
   ```bash
   # 原厂 ColorOS / realme UI（SELinux Enforcing）
   fastboot flash boot boot-rmx3357-neocore.img

   # 第三方 ROM 适配或调试（SELinux Permissive）
   fastboot flash boot boot-rmx3357-neocore-dev-permissive.img
   ```
   `phx_rus_conf.main_on=0` 可直接禁用 Phoenix 启动看门狗，使原厂系统在 SELinux Enforcing 下正常开机。
3. 重启并安装 root 管理工具：
   ```bash
   fastboot reboot
   ```
   安装 [KernelSU-Next Manager APK (v3.5.0)](https://github.com/KernelSU-Next/KernelSU-Next/releases)，如需通过 `neocore-modprobe` 加载额外的 `=m` USB `.ko` 模块，可选刷 `rmx3357-neocore-companion.zip`（ColorOS 17 F20 上为何无需该模块见 [`userspace/README-zh.md`](userspace/README-zh.md)），然后再次重启。
4. 硬件安全模式——若某个模块导致无法开机，请在启动过程中连续按三次 **音量减**（`KEY_VOLUMEDOWN`）。输入驱动（`drivers/input/input.c` → `KernelSU-Next/kernel/runtime/ksud_integration.c` 中的 `ksu_handle_input_handle_event()`）会拦截该操作并在本次启动中禁用模块加载。
5. 回滚至原厂内核：
   ```bash
   adb reboot bootloader
   fastboot flash boot boot-rmx3357-stock-500.img
   fastboot reboot
   ```

### Root 与隐藏（KernelSU-Next、BakaSU、SuSFS 1.5.5）

KernelSU-Next v3.5.0（UAPI 7，备用构建号 `33808`）位于 `KernelSU-Next/kernel/`，采用手动 VFS 挂钩（`CONFIG_KSU_MANUAL_HOOK=y`），核心 root 逻辑不依赖运行时 kprobes。授权使用受限的 `[ksu_driver_su]` 描述符、`KSU_IOCTL_LOOKUP_SYMBOLS`、`EVENT_SERVICES` 及 `KSU_IOCTL_SET_INIT_PGRP`，将 `ksud` 与 root 会话迁入 `init` 进程组以避免被 Android `killProcessGroup` 误杀。管理器校验（`apk_sign.c`、`throne_tracker.c`）仅验证 APK v2 签名（`KSU_NEXT_MANAGER_HASH`）而不绑定包名，并同时扫描 `base.apk` 与 `KernelSU.apk`。`supercall.c` 中的 `CHANGE_SPOOF_UNAME` 在 `spoof_uname_lock` 与 `uts_sem` 保护下更新 `utsname()`。同时支持内核命令行锁定（`kernelsu.force_feature=kernel_umount:1`）、`kernelsu.block_modules`、仅限 ADB 的 `su` 以及 `adb_root`（限定于 `init_user_ns`、root/init 凭据及 `/apex/com.android.adbd/bin/adbd`）。

BakaSU（`selinux_hide.c`、`patch_memory.c`、`lsm_hooks.c`）在启动时解析未导出的 Linux 4.19 符号，直接在内核内存中修补 LSM 挂钩指针，无需导出 `security_hook_heads`。它通过 RCU 保护的 `fake_state.ss` 隐藏 SELinux 状态与自定义策略规则，同时对普通应用维持 Enforcing 校验。

SuSFS 1.5.5（`fs/susfs.c`）为标记了 `TASK_STRUCT_NON_ROOT_USER_APP_PROC` 的进程执行 VFS 隐藏，保留标准 Linux VFS 路径与 POSIX 文件锁语义，避免破坏 SQLite WAL 数据库。

目录项与目录隐藏通过 `fs/dcache.c` 的 `__d_lookup_rcu()`（在 RCU 临界区内跳过 `INODE_STATE_SUS_PATH` inode）和 `susfs_sus_ino_for_filldir64()` 完成。带有 `DEFAULT_SUS_MNT_ID`（`susfs_mnt_alloc_id`）的挂载会从 `/proc/mounts`、`/proc/mountinfo`、`/proc/mountstats` 和 `/proc/[pid]/fdinfo/` 中隐藏；`fs/statfs.c` 的 `vfs_statfs()` 则在 `rcu_read_lock()` 下通过 `legitimize_mnt()` 沿 `mnt_parent` 跳过隐藏挂载。

元数据、内存映射与 procfs 隐藏采用 RCU 保护的 `sus_path`、`sus_kstat` 和 `open_redirect` 哈希表；`/proc/[pid]/maps` 的 `dev`/`ino` 伪装由 `susfs_sus_ino_for_show_map_vma()` 实现；`kallsyms` 过滤（`CONFIG_KSU_SUSFS_HIDE_KSU_SUSFS_SYMBOLS=y`）会剔除 `ksu_`、`susfs_` 与 `ksud` 符号；此外还包含经 `susfs_uname_spoof_active` 静态分支快速路径保护的 `susfs_spoof_uname()`（`susfs_uname_spin_lock`）及 RCU 保护的 `cmdline`/`bootconfig` 伪装（`fs/proc/cmdline.c`）。

如需无系统修改的模块叠加与 Zygisk，推荐使用 [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount)（`disable_umount = true`，因为 `kernelsu.force_feature=kernel_umount:1` 与 NeoZygisk 已负责卸载）与 [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)。

### 电源配置、调度与温控

原厂 realme UI 下，联发科 `schedutil` 在轻负载界面操作时经常将 Cortex-A78 拉高至 2.6–3.0 GHz，增加功耗与发热。NeoCore 在 `kernel/sched/cpufreq_schedutil.c` 的 `get_next_freq()` 中加入无锁分簇上限（`smp_load_acquire(&sched_power_profile)`），并通过 `/proc/sys/kernel/sched_power_profile`（以及异步队列 `sched_profile_work` 处理的 sysfs `power_profile` 节点，避免 `attr_set->update_lock` 死锁）提供四档模式。

| 编号 | 模式 | 小核（CPU 0–3） | 中核（CPU 4–6） | 超大核（CPU 7） | 调频延迟（升 / 降 L-M-P） | 说明 |
| :---: | :--- | :---: | :---: | :---: | :---: | :--- |
| `0` | 超级省电 | 1.625 GHz @ 906.25 mV | 通过 PPM 离线（限频 1.855 GHz @ 893.75 mV） | 1.998 GHz @ 875 mV | 1000-2000-3000 µs / 15-10-10 ms | 中核由 `mt_ppm_forcelimit_cpu_core` 控制；GPU 余量 10%（`10`/`100`）；180 Hz 触控。 |
| `1` | 省电模式 | 1.625 GHz @ 906.25 mV | 1.985 GHz @ 918.75 mV | 2.141 GHz @ 900 mV | 1000-2000-2500 µs / 15-10-10 ms | 8 核全部在线；GPU 余量 10%（`10`/`100`）；360 Hz 触控。 |
| `2` | 均衡模式 *（默认）* | 1.800 GHz @ 950 mV | 2.354 GHz @ 1000 mV | 2.713 GHz @ 1000 mV | 500-1500-2000 µs / 15-12-12 ms | 日常默认；GPU 余量 15%（`15`/`150`）；360 Hz 触控。 |
| `3` | GT 模式 | 2.000 GHz（不限频） | 2.600 GHz（不限频） | 3.000 GHz（不限频） | 250-250-250 µs / 30-30-30 ms | 解除上限（表中为 `0`）；GPU 余量 15%（`15`/`150`）；360 Hz 触控。 |

在 root shell 中手动切换：
```bash
cat /proc/sys/kernel/sched_power_profile
su -c sysctl -w kernel.sched_power_profile=2
```

#### 触控加速、360 Hz 节拍与低压保护

`drivers/input/input.c` 在 `EV_ABS`（`BTN_TOUCH` 或 `INPUT_PROP_DIRECT`）事件上触发 35 ms EAS 加速，采用 60 ms `atomic_long_cmpxchg()` 防抖并在 `touch_boost_lock` 下记录归属，避免过早清除原厂 ORMS 加速。触控补丁 `0003-vendor-touchpanel-persist-360hz-on-resume.patch` 在 `ts->mutex` 下保存 `high_frame_value` 并在唤醒后恢复（模式 1–3 为 360 Hz，模式 0 为 180 Hz），`0009-vendor-touchpanel-preserve-high-frame-in-game-mode.patch` 在游戏模式写入后保持 `high_frame_value` 并转储 FT3518 寄存器 `0x88`/`0x8A`。

在 `CONFIG_HZ=360` 下，节拍周期为 $1000 / 360 \approx 2.777\text{ ms}$，可整除 120 Hz 帧周期（8.333 ms，3 个节拍）与 60 Hz 帧周期（16.666 ms，6 个节拍）。`kernel/sched/rt.c` 将 `sysctl_sched_rr_timeslice` 设为 `(MSEC_PER_SEC * RR_TIMESLICE) / HZ`（360 Hz 下为 100 ms）。

MT6359/MT6359P DLPT（`pmic_throttling_dlpt.c`）在 `bat_percent_limit=15` 时触发以防电压跌破 3.4 V，在电量 ≥ 18%、接入充电器或将 `bat_percent_limit` 设为 `0` 时退出（`bat_percent_notify_spinlock` 可防止遗漏 `LEVEL_0` 唤醒）。`mtk_ppm_policy_pwr_thro.c` 分别跟踪 `bat_per`、`bat_oc` 与 `low_bat` 预算，取最小非零值以避免直接卡死在 600 mW。充电补丁（`0001`、`0002`、`0005`）通过 `POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN` 上报双电芯 4500 mAh（`4500000` µAh，范围限制 100–20000 mAh，默认回退 4500 mAh），暴露真实 FCC（`charge_counter`）与 `cycle_count`，并启用 `smart_chg_soh_support`。

用户态脚本 `power_sync.sh` 通过 Toybox `inotifyd`（`:cy` 事件过滤）将 ColorOS 电源模式同步至 `sched_power_profile`，并将蓝牙音频线程、联发科 BT HAL 以及动态解析的 BTIF/BTCVSD 中断绑定到小核 0–3。`service.sh` 停止联发科/ColorOS 调试日志服务并保留 `oiface`。详见 [`userspace/README-zh.md`](userspace/README-zh.md)。

### 网络、存储、音频与外设

#### USB CDC NCM 与网络协议栈

已禁用 RNDIS（`CONFIG_USB_CONFIGFS_RNDIS=n`），改用 CDC NCM（`CONFIG_USB_CONFIGFS_NCM=y`、`CONFIG_USB_NET_CDC_NCM=y`），并在 `f_ncm.c` 中保留 `rndis` 别名以兼容原厂 `init.rc`。`u_ether.c` 在断开且 `dev->port_usb` 为 NULL 时释放 `req->context` 或 `req->buf`；`f_ncm.c` 使用 `WRITE_ONCE` 清空 `ncm->netdev` 并在 `ncm_disable()`、`ncm_set_alt()`、`ncm_unbind()` 中安全取消 `task_timer`。

默认 TCP 拥塞控制为 `cubic`（同时内置 `bbr` 与 `westwood`），默认队列规则为 `fq_codel`（可选 `fq` 与 `cake`）。内核内置 `CONFIG_WIREGUARD=y`、`CONFIG_NETFILTER_XT_TARGET_TPROXY=y`、`TTL`/`HL` 修改目标及支持流卸载与扩展表达式的 `nf_tables`（`CONFIG_NF_TABLES=y`、`CONFIG_NFT_NAT=y`、`CONFIG_NFT_MASQ=y`、`CONFIG_NFT_TPROXY=y`、`CONFIG_NFT_DUP_IPV4=y`、`CONFIG_NFT_DUP_IPV6=y`、`CONFIG_NFT_DUP_NETDEV=y`、`CONFIG_NFT_FWD_NETDEV=y`、`CONFIG_NFT_OSF=y`、`CONFIG_NFT_TUNNEL=y`、`CONFIG_NF_FLOW_TABLE=y`、`CONFIG_NFT_FLOW_OFFLOAD=y`）。已启用 SMB3/CIFS（`CONFIG_CIFS=y`）；为兼容 Android 13 VINTF，`CONFIG_NFS_FS` 保持关闭。

```bash
# 示例：固定出站 TTL/HL 为 64，或挂载 SMB3 共享
su -c iptables -t mangle -A POSTROUTING -j TTL --ttl-set 64
su -c ip6tables -t mangle -A POSTROUTING -j HL --hl-set 64
su -c mount -t cifs //192.168.1.100/Data /mnt/share -o username=user,password=pass,vers=3.0,iocharset=utf8
```

#### 容器、加固 UserNS 与存储

内核启用了 `PID_NS`、`NET_NS`、`IPC_NS`、`UTS_NS`、`CGROUP_DEVICE`、`CGROUP_FREEZER`、`CGROUP_PIDS`、`CFS_BANDWIDTH`、`CGROUP_NET_CLASSID`、`VETH`、`BRIDGE`、`BRIDGE_NETFILTER`、`MACVLAN`、`NETFILTER_XT_MATCH_ADDRTYPE`、`SYSVIPC`、`IP6_NF_NAT`、`IP6_NF_TARGET_MASQUERADE`、`NETFILTER_XT_SET`、`NETFILTER_XT_TARGET_LOG`、`NETFILTER_XT_TARGET_CHECKSUM`、`AUTOFS_FS`、`FANOTIFY` 与 `USER_NS`，并在 `kernel/cgroup/cgroup.c` 中为 `CGRP_ROOT_NOPREFIX` 创建带子系统前缀的软链接，原生支持 Droidspaces、LXC、Docker 与 Podman（systemd ≤ 257）。`CONFIG_SYSVIPC` 与 `CONFIG_IP6_NF_NAT` 实际已编译进内核并在运行时生效，仅在 `/proc/config.gz`（`kernel/Makefile`）中隐藏以满足 Android 13 VINTF（`target-level="5"`），无需额外安装 VINTF 修复模块。`kernel/user_namespace.c` 中的 `create_user_ns()` 和 `unshare_userns()` 要求当前用户命名空间具备 `CAP_SYS_ADMIN`，对非特权调用返回 `-EPERM`。`CONFIG_IPVLAN`、`CONFIG_NET_L3_MASTER_DEV` 与 `CONFIG_CGROUP_NET_PRIO` 保持关闭，以免移动 `net_device.dev_addr` 的联发科 KABI 偏移（752 字节）；`CONFIG_FHANDLE` 同样因 VINTF 要求保持关闭。

MT6893 上的 UFS 3.1 使用单队列模式（`drivers/scsi/ufs/ufshcd.c` 中 `use_blk_mq = false`）、`noop` 调度器（`CONFIG_DEFAULT_NOOP=y`、`CONFIG_DEFAULT_IOSCHED="noop"`）与回写限流（`CONFIG_BLK_WBT=y`、`CONFIG_BLK_WBT_SQ=y`、`CONFIG_BLK_WBT_MQ=y`），并由 `service.sh` 设置队列参数（`nr_requests=256`、`read_ahead_kb=256`、`rq_affinity=1`、`nomerges=0`、`add_random=0`）。默认 VM 参数为 `vm_swappiness=100`、`watermark_scale_factor=150`；`CONFIG_ZRAM_WRITEBACK` 已禁用。zram（`zcomp.c`）支持 `lzo`、`lzo-rle`（含 ARM64 64 位快速路径）、`lz4`（v1.10.0 回移）、`lz4hc`、`lz4kd`（清理后的非差分 4 KB 核心，`CONFIG_CRYPTO_LZ4KD=y`）与 `zstd`（修复空基址 UB），解压时校验整页输出，并在 `tools/testing/neocore/zram_algos_test.c` 提供独立的主机 ASan/UBSan 测试工具。

#### 音频、USB 外设与可加载 `.ko` 模块

已内置 UAC1/UAC2 USB 音频（`CONFIG_SND_USB_AUDIO=y`）、UAC2 gadget（`CONFIG_USB_CONFIGFS_F_UAC2=y`）、USB MIDI 及 USB-UART 串口驱动（CH341、CP210x、FTDI、PL2303）。外部 `=m` 模块经去符号与 `depmod` 索引后打包进 `rmx3357-neocore-modules.tar.gz` 并集成到 `rmx3357-neocore-companion.zip`，可通过 `su -c neocore-modprobe <模块名>` 加载：

- 外置 USB Wi-Fi 802.11a/b/g/n 网卡（`mac80211`、`ath9k_htc`、`carl9170`、`rt2800usb`、`rtl8187`、`rtl8xxxu`、`rndis_wlan`），在芯片支持时提供监听与注包功能（手机内置 Wi-Fi 6 使用原厂 `wlan_drv_gen4m`）。
- SocketCAN（`can`、`can_raw`、`can_bcm`、`vcan`、`slcan`），用于 OBD-II / CAN 接口。
- Realtek RTL2832U SDR（`dvb_usb_rtl28xxu`）。
- ALSA 环回（`snd_aloop`）、USB 串口 gadget（`g_serial`）、USB 蜂窝调制解调器（`option`）、蓝牙 HCI（`btusb`、`bt_6lowpan`、`hci_vhci`、`bnep`、`hidp`）、`AF_ALG` 加密（`algif_aead`、`algif_hash`）与 `null_blk`。

#### KABI 不变量、eBPF 与诊断

`build_kernel.sh` 通过 `pahole` 校验结构体布局（`net_device.dev_addr == 752`、`task_struct.thread == 3168`、`vfsmount == 64`、`sk_buff == 248`、`tcp_sock == 2248`、`inet_connection_sock == 1440`）以及强符号 `T oplus_touch_set_high_frame_rate`。`kernel/module.c` 启用严格的 `CONFIG_MODVERSIONS` CRC 校验（直接拒绝不匹配而非标记 `TAINT_FORCED_MODULE`），`wmt_build_in_adapter.c` 为 `wlan_drv_gen4m` 导出 `conn_dbg_add_log`，`security/selinux/include/objsec.h` 防止 `selinux_inode()`/`selinux_cred()` 空指针解引用。MT6893 连接性驱动已改为内置（`CONFIG_WLAN_DRV_BUILD_IN=y`、`CONFIG_MODULE_FORCE_LOAD=y`），不再加载原厂 Wi-Fi/BT/GPS/FM `.ko` 模块，并包含传感器通知原型补丁 `0004-vendor-sensor-notifier-prototype.patch`。ColorOS 17 兼容性涵盖 BPF（map/helper/ringbuf/batch-read 与 BTF）、受 `neocore.coloros17_bpf` 控制的 `5.10.246` `uname`、binder oneway spam ABI 以及 `/proc/oplus_binder/ux_flag`、`/proc/oplus_scheduler/sched_assist/ux_task` 与 `ux_task_app` 桥接（`tools/testing/neocore/sched_assist_abi.md`），并内置 `open_xgf` FPSGO v3 预测器。内核支持 AArch64 BPF JIT（`CONFIG_BPF_JIT_ALWAYS_ON=y`；`kernel.unprivileged_bpf_disabled` 保持内核默认值，以便 ColorOS 应用冻结从 `system_server` 打开固定 BPF map）、`kprobes`/`uprobes`、`CONFIG_PSTORE_RAM=y`（经联发科 `mboot_params` 的 Ramoops）和 `CONFIG_PRINTK_TIME=y`；`release_rmx3357.config` 设置 `# CONFIG_DYNAMIC_DEBUG is not set`，由 `kernel/printk/printk.c` 中的 MT6893 `__dynamic_pr_debug` 空桩（`0x44b1d426`）提供符号。串口与 USB 控制台（`CONFIG_USB_SERIAL_CONSOLE`、`CONFIG_U_SERIAL_CONSOLE`、`CONFIG_SERIAL_8250_CONSOLE`、`CONFIG_PRINTK_MTK_UART_CONSOLE`）仅在 `development` 中启用，在 `release`（`arch/arm64/configs/release_rmx3357.config`）中禁用。

### 问题反馈与诊断

在安装有 Python 3.11+ 和 ADB 的电脑上连接单台手机并授权 USB 调试。复现问题后，在下载目录运行 `python3 collect.py`（Windows 上运行 `py -3 collect.py`）；若涉及蓝牙音频问题，请保持播放状态。检查生成的 ZIP 内 `report.json` 后手动上传至[问题反馈表单](https://github.com/gimgiwer/kernel-realme-gt-neo-2t/issues/new?template=bug_en.yml)。该脚本无需 root，仅收集指定的系统字段与事件计数，不包含原始日志、设备名称或地址。部分字段可能因权限受限而缺失，请在表单中填写准确的固件、内核与配套模块版本。

### 系统要求

- 设备：真我 GT Neo2T（`RMX3357` / `RE5469`），联发科天玑 1200 5G（`MT6893`）
- 固件：`RMX3357_13.1.0.500(CN01)`（realme UI 4.0 / ColorOS 13.1，Android 13）
- Bootloader：已解锁

### 从源码构建

- 工具链：AOSP Clang 12（`clang-r416183b`）、`ld.lld`、LLVM binutils（`llvm-ar`、`llvm-nm`、`llvm-objcopy`、`llvm-objdump`、`llvm-strip`）、GNU binutils（`aarch64-linux-gnu-`、`arm-linux-gnueabi-`）
- 配置：通过 `scripts/kconfig/merge_config.sh -m` 合并 `arch/arm64/configs/stock.config` 与 `arch/arm64/configs/custom_rmx3357.config`
- 依赖：`bc`、`bison`、`flex`、`libssl-dev`、`pahole`、`zip`、`kmod`、`binutils-aarch64-linux-gnu`、`binutils-arm-linux-gnueabi`、`libelf-dev`、`ccache`（可选）

```bash
# 并列克隆内核与固定版本的 vendor 源码
git clone --recursive <本仓库地址> kernel-4.19
git clone https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source vendor_repo
git -C vendor_repo checkout d345e9bed403a56e954104f08407605e82b2181e
mv vendor_repo/vendor ./vendor && rm -rf vendor_repo
ln -sfn "$PWD/kernel-4.19/drivers" ./drivers

# 构建与打包
cd kernel-4.19
export CLANG_PATH=/path/to/clang-r416183b/bin
./scripts/build/build_kernel.sh
```

`scripts/build/build_kernel.sh`（软链接至 `tools/build_kernel.sh`）会校验 `scripts/build/boot-rmx3357-stock-500.img` 与 `scripts/build/magiskboot` 的 SHA-256，应用 vendor 补丁并合并 `stock.config` 与 `custom_rmx3357.config`。构建 `release` 配置时还会应用并校验 `release_rmx3357.config`。随后编译 `Image.gz` 与模块，运行 `check_coloros17_uapi.c`，检查 KABI、触控符号、`__dynamic_pr_debug` CRC 与 `board_gate.py`，打包模块压缩包，并将 boot 镜像与 `SHA256SUMS.txt` 输出到 `OUT_DIR`。离线校验脚本（`verify_cgroups419.py`、`verify_vendor419.py`）位于 `scripts/ci/rmx3357_stock/`；其中 `verify_vendor419.py` 面向旧版 9/10 模块布局，`lpdump` 需要 raw（非 sparse）格式的 `super.img`。

GitHub Actions（`.github/workflows/ci.yml`）包含 `detect-changes`、`python-tests`（门禁脚本、配套脚本与 `diagnostics/test_collect.py`）、同时构建 `release` 与 `development` 并在每次构建上运行 `scripts/ci/rmx3357_stock/gate.py` 导出与打包校验的 `build-kernel`、`build-companion`（执行 `bash -n` 和 `shellcheck -s sh` 并将 `rmx3357-neocore-modules.tar.gz` 打包进 `rmx3357-neocore-companion.zip`）以及在 `v*` 标签上触发的 `publish`。

### 来源

Realme 将公开内核基础标记为 OS 13.0.0。NeoCore 将其适配至 `RMX3357_13.1.0.500(CN01)`（F.28）。下列链接并非出厂 F.28 内核及其内置 `fpsgo.ko` 的对应源码发布；出厂 F.28 二进制声明为 `license=Proprietary`。

- [Realme Open Source Kernel Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-kernel-source)
- [Realme Open Source Vendor Base](https://github.com/realme-kernel-opensource/realme_X7max_GTneo_GTneo2T-AndroidT-vendor-source)
- [KernelSU-Next](https://github.com/KernelSU-Next/KernelSU-Next)
- [BakaSU](https://github.com/Baka-SU/BakaSU)
- [SuSFS](https://gitlab.com/simonpunk/susfs4ksu)
- [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount)
- [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)
- [xCaptaiN09 / android_kernel_oplus_mt6893](https://github.com/xCaptaiN09/android_kernel_oplus_mt6893/tree/KSUN-RUI-susfs-manual-hook-mglru) — ColorOS 17 / MT6893 参考实现（`uname` `5.10.246`、BPF 与 Binder 兼容）

### 许可说明

采用 GNU General Public License v3.0 或更高版本许可。如需针对项目作者拥有权利的部分获得替代或商业许可，请联系 [gimgiwer](https://github.com/gimgiwer)。

归 gimgiwer 所有的 NeoCore 独立原创代码（无论使用何种编程语言）以及 gimgiwer 拥有完整权利的可分离原创内核贡献均适用 [LICENSE](LICENSE)（`GPL-3.0-or-later`）。包含集成更改在内的 Linux 内核整体继续遵循 [GPL-2.0-only（含 Linux 系统调用例外）](COPYING)。KernelSU-Next 项目整体使用 [GPLv3](KernelSU-Next/LICENSE)，其内核代码使用 [GPLv2](KernelSU-Next/kernel/LICENSE)。各文件的具体许可及第三方声明依然有效。贡献条款见 [CONTRIBUTING.md](CONTRIBUTING.md)。

依据 GPL-3.0-or-later 第 7(c) 与 7(e) 条，`NeoCore`、`NeoCore Companion` 名称、官方发布文件名（`boot-rmx3357-neocore*.img`、`rmx3357-neocore-*.zip`、`rmx3357-neocore-*.tar.gz`）以及配套模块 ID（`rmx3357_neocore_companion`）仅限本仓库官方构建使用。修改版构建与分支（fork）必须使用独立名称、文件名、模块 `id` 及 `updateJson` 地址；允许如实注明“基于 NeoCore”（based on NeoCore）。
