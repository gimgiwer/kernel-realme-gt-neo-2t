# 更新日志

[🇺🇸 English](CHANGELOG.md) | [🇷🇺 Русский](CHANGELOG-ru.md) | [🇨🇳 中文](CHANGELOG-zh.md) | [🇮🇩 Bahasa Indonesia](CHANGELOG-id.md)

## [Unreleased]

### 压缩（zram）与网络
- 回移 `lzo-rle` 与 ARM64 64 位 LZO 快速路径，强制执行 Crypto API `dst` 边界并在零扫描器中加入 `ir < limit` 保护。
- 新增清理后的非差分 `lz4kd` 4 KB 压缩器（`CONFIG_CRYPTO_LZ4KD=y`），修复重叠 `memcpy` UB，优化短偏移解码并校验 `dst`。
- 回移 LZ4 v1.10.0 压缩/解压器（`lib/lz4/lz4_v110.*`）。
- 修复 `zstd` 空基址 UB（`lib/zstd/compress.c`），在 `zcomp_decompress()` 中强制校验整页 `PAGE_SIZE` 输出。
- 新增独立主机 ASan/UBSan 测试工具（`tools/testing/neocore/zram_algos_test.c` 与 `zram_shim/`）。
- 在 `arch/arm64/configs/custom_rmx3357.config` 启用缺失的 `nf_tables` 表达式（`CONFIG_NFT_DUP_IPV4`、`CONFIG_NFT_DUP_IPV6`、`CONFIG_NFT_DUP_NETDEV`、`CONFIG_NFT_FWD_NETDEV`、`CONFIG_NFT_OSF`、`CONFIG_NFT_TUNNEL`）。

### KernelSU-Next、SuSFS、显示、触控与电源
- 将 KernelSU-Next 回退版本/标签更新至 `v3.5.0` / `33808`（标签 `v3.5.0` 处 `30000 + 3808` 提交），移植 UID policy snapshots（`policy/uid_policy.{c,h}`、`KSU_IOCTL_GET_UID_POLICY_SNAPSHOT`、`KSU_IOCTL_GET_UID_POLICY_EVENT_FD`），将 `KERNEL_SU_UAPI_VERSION` 升至 `7`，并回移 `legacy` 安全修复（`require_load_policy_perm()`、`pr_warn_ratelimited()`、精确 kallsyms 首次匹配停止、管理器替换重扫、`ksu_manager_appid` `READ_ONCE`/`WRITE_ONCE`、late-load 禁用 `ksu_execveat_hook` 与 `ksu_observer_exit()` 保护）。
- 在 `sys_newuname()` 中以 `susfs_uname_spoof_active` 静态分支保护 `susfs_spoof_uname()`；串行化 `selinux_hide_enabled` 并在首次替换前初始化 `fake_status`；在 `newfstat` 中返回 `init.rc` 后缀。
- 回移 ARM64/compat `close_range`；加固 MM 回收、命名空间辅助函数、MTK DRM GCE 客户端共享、nanohub、`mtk-vcodec`、`imgsensor` 稳压器、`imx355`、`infrared_power_work`/OC 处理及 `oplus_connectivity_sla` / `oplus_score` UID 锁校验。
- 调整分簇 `schedutil` 调频延迟（`1000-2000-3000`/`15-10-10`、`1000-2000-2500`/`15-10-10`、`500-1500-2000`/`15-12-12`、`250-250-250`/`30-30-30`），保护 PPM 核心停放，限制 boost floor 并补充 `set_ui_ctrl` 桩。
- 新增 MT6360 31 档 `FLASH_IOC_SET_TORCH_RAW`、双 ALS 环境光门控、暗光缓启、全路径 PT 低功耗上限及手电/闪光灯错误串行化。
- 为 `ams643ye01` 添加热切换 `ON->DOZE`、`DISPLAY_P3` `lcm_color_mode` 与 `seed_mode` 处理；为 AW8697 0832 支持柔和触控波形。
- 在 gadget 拆卸期间保持 Android configfs USB 设备存活；新增 `0005-vendor-charger-real-fcc-and-cycle-count.patch` 与 `0009-vendor-touchpanel-preserve-high-frame-in-game-mode.patch`。
- 当 `init.rmx3357_defaults.rc` 声明 `neocore_power_sync` 时将开机调优与模式同步移交 `/system_ext/bin/neocore-power-sync`；在 mksh `power_sync.sh` 中改用 `cat` 读取 `sched_power_profile`。

### ColorOS 17 分支说明（`coloros-17`）
- 与 `main` 不同，`arch/arm64/configs/release_rmx3357.config` 设置 `# CONFIG_DYNAMIC_DEBUG is not set`（使用 `kernel/printk/printk.c` 中的 `__dynamic_pr_debug` 空桩 `0x44b1d426`），且 `kernel/module.c` 启用严格的 `CONFIG_MODVERSIONS` CRC 校验。
- 内置 MT6893 连接性驱动并加固 BTIF（按序列号键控的 waitq 与有界 drain），集成内置 `open_xgf` 预测器、SchedAssist `/proc/oplus_binder/ux_flag` 桥接（`0660 root:system`）、`5.10.246` `uname` 兼容（`override_release()` 与受 `neocore.coloros17_bpf` 控制的 `coloros17_bpf_service()`）、`CONFIG_BLK_CGROUP=y` 以及原厂补丁 `0004`、`0006`、`0007`、`0008`。
- 从 `userspace/module/service.sh` 移除 `persist.sys.hans.enable` 与 `sys.hans.enable` 覆盖。

## [v2026.12.23] - 2026-12-23

### KernelSU-Next、BakaSU 与 SuSFS
- `KernelSU-Next/kernel/Kbuild`：将 `KSU_VERSION_FALLBACK`（`33355`）与 `KernelSU_Next_v3.4.2_33355-release.apk` 对齐，确保管理器与模块读取到一致的版本号。
- `KernelSU-Next/kernel/core/init.c`：移除已在 `hook_manager.c` 中调用的重复 `ksu_selinux_hide_init()` 和 `ksu_selinux_hide_exit()`。
- `KernelSU-Next/kernel/feature/adb_root.c`：将 `adb_root` 的 `execve` 拦截限定于 `init_user_ns`、root/init 凭据及精确路径 `/apex/com.android.adbd/bin/adbd`；限制 `envp` 读取上限为 `kMaxEnvCount`（`4096`）；改用带长度边界的 `strnstr()`。
- `KernelSU-Next/kernel/feature/selinux_hide.c`：使用 `rcu_assign_pointer()` 发布 `fake_state.ss`，初始化 `policy_rwlock`，在 `rcu_read_lock()` 下使用 `GFP_ATOMIC` 并校验 `SIMPLE_TRANSACTION_LIMIT`；将 `sel_handle_status_ops.open` 挂钩延后至内存分配完成并在卸载时恢复；保留备份 `policydb`/`sidtab`，卸载钩子并 `synchronize_rcu()` 后再释放 `old_ss`。
- `KernelSU-Next/kernel/hook/arm64/patch_memory.c`：在 `phys_from_virt()` 中于 `pud_bad()` 前检查 `pud_sect()`，移除冗长的 `pr_info`/`pr_err` 日志。
- `KernelSU-Next/kernel/hook/lsm_hooks.c`：在 `is_ksud_dentry()` 与 `ksu_key_permission()` 中使用 `take_dentry_name_snapshot()` 快照目录项名称；删除未使用的 `ksu_inode_permission()` 空桩。
- `KernelSU-Next/kernel/manager/apk_sign.c`：校验所有 `ksu_kernel_read_compat()` 返回字节数、无溢出的 `u64` 边界、EOCD / APK Sig Block 42 偏移以及完整签名块解析，防止额外条目隐藏 v3/v3.1 签名。
- `KernelSU-Next/kernel/manager/throne_tracker.c`：每个目录收集最多 2 个候选 APK（`base.apk`、`KernelSU.apk`，含 `DT_UNKNOWN`）并在 `iterate_dir()` 后验签；使用 `throne_data_lock` 保护 `throne_data`。
- `KernelSU-Next/kernel/policy/allowlist.c`、`app_profile.c`：通过 `allow_list_arr_lock`（`spin_lock_irqsave`）同步 `allow_list_arr`，在 `escape_with_root_profile()` 中设置 `BIT_ULL(CAP_DAC_READ_SEARCH)`。
- `KernelSU-Next/kernel/selinux/rules.c`：将提升 RT 优先级与 `set_cpus_allowed_ptr()` 的变通方案替换为无锁克隆修改（`ksu_policydb_mutex` + `ksu_dup_policydb()`）以及在 `write_lock_irq()` 下的纯 `memcpy` 交换。
- `KernelSU-Next/kernel/{runtime/ksud_integration.c,policy/app_profile.c,selinux/sepolicy.c}`：从上游 `legacy` 移植三项修复：`is_init_rc()` 移除 `short_name` 检查以支持按解析路径匹配 bind-mount 的 `init.rc`；`escape_with_root_profile()` 在 `set_cred_ucounts()` 失败时返回 `-ENOMEM`（5.14+）；`add_type()` 增加 `KSU_SEPOL_GFP` 并将 `symtab`/`nprim` 更新延后至数组分配完成后（出错时释放部分分配的缓冲）。
- `KernelSU-Next/kernel/supercall/dispatch.c`、`supercall.c`：allowlist 缓冲改用 `kvmalloc_array()` / `kvfree()`，在 `mount_list_lock` 外拷贝 `KSU_UMOUNT_GETLIST`，并在 `ksu_handle_sys_reboot()` 中加入 `spoof_uname_lock` + `uts_sem` 保护及 `-EFAULT` 返回。
- `fs/namei.c`、`fs/namespace.c`、`fs/proc/fd.c`、`fs/proc/task_mmu.c`、`fs/statfs.c`、`fs/susfs.c`：`lookup_open()` 跳过 `FMODE_OPENED` 文件；bind-mount 隐藏/卸载仅在 `!err` 时执行；`proc/fd.c` 在 `rcu_read_lock()` 下解析 `mnt_id`；`maps` 中 `INODE_STATE_SUS_KSTAT` 伪装仅作用于 `TASK_STRUCT_NON_ROOT_USER_APP_PROC`；`vfs_statfs()` 通过 `legitimize_mnt()` + `dget()` 固定父挂载；将 `SUS_PATH_HLIST` / `OPEN_REDIRECT_HLIST` 更新延后至 `GFP_KERNEL` 分配完成后；使用 RCU 替换 `fake_cmdline_or_bootconfig`；在 `susfs_handle_reboot()` 中校验 `copy_to_user`/`copy_from_user` 返回值与结构体偏移。

### 容器、KABI 与 VINTF 兼容性
- `arch/arm64/configs/custom_rmx3357.config`：启用 `CONFIG_SYSVIPC`、`CONFIG_IP6_NF_NAT`、`CONFIG_IP6_NF_TARGET_MASQUERADE`、`CONFIG_NETFILTER_XT_SET`、`CONFIG_NETFILTER_XT_TARGET_LOG=y`（由 `=m` 改为内置）、`CONFIG_NETFILTER_XT_TARGET_CHECKSUM`、`CONFIG_AUTOFS_FS`、`CONFIG_FANOTIFY` 与 `CONFIG_CGROUP_NET_CLASSID`，原生支持 Droidspaces、LXC、Docker 与 Podman（systemd ≤ 257）。保留 `# CONFIG_FHANDLE is not set`（VINTF 要求）和 `# CONFIG_CGROUP_NET_PRIO is not set`（`net_device` KABI）。
- `arch/arm64/configs/release_rmx3357.config`：保留 `CONFIG_DYNAMIC_DEBUG=y`，确保依赖 `__dynamic_pr_debug` 的预编译原厂模块可正常加载。
- `include/linux/sched.h`：在 `CONFIG_ARM64` 且 `!defined(__GENKSYMS__)` 下将 `sysvsem` 与 `sysvshm` 移至 `struct task_struct` 尾部，保持 `task_struct.thread == 3168` 与 genksyms CRC 不变。
- `kernel/cgroup/cgroup.c`：新增 `cgroup_noprefix_link_name()`，在 `CGRP_ROOT_NOPREFIX` 挂载上保留带子系统前缀的软链接，在 `cfile->kn` 前校验 `IS_ERR()` 并在 `cgroup_rm_file()` 中同步清理。
- `kernel/Makefile`：通过 `cmd_ikconfig_gzip` 在 `config_data.gz`（`/proc/config.gz`）中隐藏 `CONFIG_SYSVIPC` 与 `CONFIG_IP6_NF_NAT`，无需用户态 VINTF 模块即可通过 Android 13 VINTF（`target-level="5"`）。

### 调度、电源、触控与 USB
- `kernel/sched/cpufreq_schedutil.c`：将 `power_profile_store()` 延后到 `sched_profile_work` 执行以避免 `attr_set->update_lock` 死锁；在 `sugov_notify_eeff_cap_changed()` 中通过 `cpufreq_cpu_get()` 锁定 `policy->rwsem`；在 `sugov_apply_eeff_cap()` 中当 `freq <= cap` 时提前返回；通过 `sugov_profile_rate_limits()` 刷新离线簇唤醒速率；在 `sugov_stop()` 的 `synchronize_sched()` 前清除 `sg_cpu->sg_policy`。
- `kernel/sched/rt.c`：修复 `CONFIG_HZ=360` 下 `sysctl_sched_rr_timeslice` 的整数截断问题（`(MSEC_PER_SEC * RR_TIMESLICE) / HZ`）。
- `drivers/input/input.c`：在 `touch_boost_lock` 下记录加速归属（`touch_boost_own_input`、`touch_boost_own_scene`、`touch_boost_deadline_ms`），避免过早清除原厂 ORMS 加速。
- `scripts/build/patches/0003-vendor-touchpanel-persist-360hz-on-resume.patch`：使用 `READ_ONCE`/`WRITE_ONCE` 访问 `g_tp`，休眠或刷写固件期间跳过 `oplus_touch_set_high_frame_rate()` I2C 写入，在 probe 期间加锁 `ts->mutex`。
- `drivers/misc/mediatek/pmic/mt6359/v1/pmic_throttling_dlpt.c`、`mt6359p/v1/pmic_throttling_dlpt.c`：使用 `bat_percent_notify_spinlock` 同步状态切换，循环排空挂起回调，并在 `mtk_bat_percent_limit == 0` 时解除限频。
- `drivers/misc/mediatek/base/power/ppm_v3/src/mtk_ppm_policy_pwr_thro.c`：通过 `ppm_pwrthro_effective_budget()` 独立跟踪 `bat_per`、`bat_oc`、`low_bat` 预算（取最小非零值），并在注册策略前初始化簇限制。
- `drivers/power/supply/{mediatek/battery/mtk_battery.c,mediatek/battery_common.c,mtk_battery.c}`、`charger_type.h`：`batt_design_capacity_mah_set()` 改用 `WRITE_ONCE`，并前置声明 `struct device`。
- `drivers/usb/gadget/function/f_ncm.c`、`u_ether.c`、`drivers/usb/host/xhci-mtk.c`：使用 `WRITE_ONCE` 更新 `ncm->netdev`，在 `ncm_set_alt()`/`ncm_disable()` 中取消 `task_timer` 并释放挂起 TX skb，以 `#if !IS_ENABLED(CONFIG_USB_CONFIGFS_RNDIS)` 保护 `rndis` 别名，在 `tx_complete()` 断开时释放 `req->context`/`req->buf`，并在 `proc_remove()` 后清空 `proc_files[idx]`。
- `mm/damon/core.c`、`scripts/mkcompile_h`：补充 `<linux/sched/task.h>` 头文件，为 `' version '` grep 模式加引号。

### 配置加固、打包、配套模块、CI 与文档
- `arch/arm64/configs/custom_rmx3357.config`：启用 `CONFIG_NF_TABLES`、`CONFIG_NFT_*`、`CONFIG_NF_FLOW_TABLE`、`CONFIG_NFT_FLOW_OFFLOAD`、`CONFIG_BLK_WBT_SQ`、`CONFIG_CGROUP_PIDS`、`CONFIG_CFS_BANDWIDTH`、`CONFIG_NETFILTER_XT_MATCH_ADDRTYPE` 与 `CONFIG_TMPFS_POSIX_ACL`；明确禁用 `CONFIG_CGROUP_NET_PRIO`、`CONFIG_IPVLAN` 与 `CONFIG_NET_L3_MASTER_DEV` 以保持 `net_device.dev_addr` 偏移为 752 字节。
- `kernel/user_namespace.c`：在 `create_user_ns()` 与 `unshare_userns()` 中要求 `ns_capable(current_user_ns(), CAP_SYS_ADMIN)`，非特权调用返回 `-EPERM`。
- `scripts/build/build_kernel.sh`：校验 `boot-rmx3357-stock-500.img` 与 `magiskboot` 的 SHA-256，幂等应用 vendor 补丁，校验 KABI 布局与强符号 `T oplus_touch_set_high_frame_rate`，打包 `.ko` 模块与 `depmod` 索引，生成 `boot-rmx3357-neocore.img`（SELinux Enforcing）与开发版 `boot-rmx3357-neocore-permissive.img`（SELinux Permissive，含 `phx_rus_conf.main_on=0 kernelsu.force_feature=kernel_umount:1`）及 `SHA256SUMS.txt`。
- `userspace/module/`：新增 `/system/bin/neocore-modprobe`，`update-binary` 采用临时目录分阶段解压替换，`power_sync.sh` 状态文件移至 `/dev/.power_sync_*` 并支持动态解析 BT/BTIF 中断与指数退避；`kernel.unprivileged_bpf_disabled` 保持默认值以兼容 ColorOS 应用冻结；`module.prop` 更新至 `v2026.12.23`（`versionCode=1797979500`）并将 `updateJson` 指向 `releases/latest/download/update.json`。
- `.github/workflows/ci.yml`、`scripts/ci/rmx3357_stock/gate.py`、`.github/dependabot.yml`：每次构建同时编译 `release` 与 `development` 并运行 `gate.py`（515 个导出符号、非 GPL `P` 检查、`X` 冲突检查、`Image`/`Module.symvers` 一致性与模块包校验）；新增 `python-tests`（含 `diagnostics/test_collect.py`）；屏蔽 `/Documentation/sphinx` 的 Dependabot PR；随发布资产上传 `update.json`，同时暂时在仓库保留 `userspace/module/update.json` 供旧版 `v2026.11.04` 迁移；在 Release 正文添加四语更新日志链接。
- 文档：将 `README.md`、`userspace/README.md` 与 `CHANGELOG.md` 拆分为英、俄（`-ru`）、简中（`-zh`）、印尼（`-id`）四语；移除 README 顶栏徽章并将许可说明移至文末对齐 `CONTRIBUTING.md`。

## [v2026.11.04] - 2026-11-04

- 在 `Kbuild` 中恢复无默认包名的 `ifdef KSU_MANAGER_PACKAGE`，仅校验 APK v2 签名（`KSU_NEXT_MANAGER_HASH`）而不绑定 `com.rifsxd.ksunext`。
- 更新 `throne_tracker.c` 的 `my_actor` 同时匹配 `base.apk` 与 `KernelSU.apk`，改用 `strscpy()` 拷贝路径。

## [v2026.10.30] - 2026-10-30

### 内置 KernelSU-Next v3.4.2（dev `b427a3f9`，UAPI 5，构建号 `33605`）
- 同步上游 dev（`b427a3f9`）并声明 UAPI v5 以兼容 Manager v3.4.2。
- 取消构建脚本与追踪器中的 `KSU_MANAGER_PACKAGE` 硬编码。
- 新增 `KSU_IOCTL_LOOKUP_SYMBOLS`（`#22`）及内核批量二分查找 `ksu_lookup_kernel_symbols`。
- 为 UAPI ioctl 常量保留 `#define` 宏以兼容 C `switch`/`case`。
- 在 `is_init_rc()` 中于 `d_path()` 前过滤 `init.rc` 名称并校验 `dentry` 非空。
- 通过 `.free_mark = ksu_free_mark` 与 `fsnotify_wait_marks_destroyed()` 修复 `pkg_observer` 的 UAF。
- 将 `su_mount_ns` 的 `setns`/`unshare` 统一接入 `ksyscall` 封装。
- 引入带 `KSU_NO_PREINIT` 空桩的模块 `preinit` 运行器。
- `throne_tracker` 在 `kern_path()` 失败时返回 `false`，避免 `/data` 挂载前耗尽重试次数。
- 在 `userspace_stack_buffer()` 中保持 ARM64 16 字节栈对齐与 256 字节间隔。
- 重打包时曾临时注入 `androidboot.selinux=permissive enforcing=0` 以规避 Phoenix 看门狗。

## [v2026.10.13] - 2026-10-13

### KernelSU-Next v3.4.1+（dev `0a77550c`，UAPI 5，构建号 `33333`）
- 更新至 `0a77550c`（UAPI v5），支持带 `EVENT_SERVICES` 的受限描述符、`task_work` 延迟追踪、`kernelsu.block_modules`、仅限 ADB 的 `su` 与 `kernel_umount:1` 锁定。

### BakaSU SELinux 隐藏与动态 LSM 挂钩
- 移植 `selinux_hide` 隐藏 SELinux 状态及自定义规则。
- 新增动态符号解析（`symbol_resolver.c`）与 AArch64 内存修补（`patch_memory.c`、`lsm_hooks.c`）。
- 支持 `adb_root`、APK 验签（`apk_sign.c`）、包监控与 `KSU_IOCTL_SET_INIT_PGRP`。

### VM、ZRAM、UFS 3.1 与工具链修复
- 默认 `vm_swappiness = 100`、`watermark_scale_factor = 150`。
- 默认 I/O 调度器切换为 `noop`（`CONFIG_DEFAULT_NOOP=y`、`CONFIG_DEFAULT_IOSCHED="noop"`）。
- 在 `system.prop` 中启用 64 位 `dex2oat`（`dalvik.vm.dex2oat64.enabled=true`）。
- 修复 `eas_plus.c`、`hybridswap_stats.c` 与 `kernel/sysctl.c` 的 Clang 12 警告。

### 诊断、Ramoops、USB 串口与 `Image.gz`
- 启用 `CONFIG_SECURITY_SELINUX_BOOTPARAM=y` 与 `CONFIG_PSTORE_RAM=y`（通过联发科 `mboot_params` 支持 Ramoops）。
- 启用 `CONFIG_USB_SERIAL_CONSOLE=y`、ConfigFS 串口、`g_serial.ko`、`CONFIG_PRINTK_TIME=y` 与 `CONFIG_DYNAMIC_DEBUG=y`。
- 随 `boot.img` 一并输出 `Image.gz`。

## [v2026.10.04] - 2026-10-04

- 上报双电芯 4500 mAh 设计容量（`charge_full_design`）并启用 OPlus Smart Charge SOH（`smart_chg_soh_support`）。
- 启用 MT6359/MT6359P DLPT 低电限频（`bat_percent_limit=15`）以防止电压跌破 3.4 V；修复导致 CPU 预算卡在 600 mW 的 PPM v3 问题；将 `cpufreq_schedutil` 与 `ppm_low_bat_throttle_active` 联动。
- 在触控驱动中缓存并在唤醒时恢复 360 Hz 触控采样率。
- 将 `walt_suspend()` 切换为 `ktime_get_mono_fast_ns()` 以消除 `WARN_ON`。
- 在 `service.sh` 中关闭联发科 gen4m Wi-Fi 调试输出（`/proc/net/wlan/dbgLevel`）。

## [v2026.09.27] - 2026-09-27

- 修复深度休眠期间联发科 PPM 动态关闭中核触发的 `sugov_update_shared+0x160` 异常：将 `WRITE_ONCE(sg_cpu->sg_policy, NULL)` 移至 `synchronize_sched()` 之后，补充 NULL 检查并将 `sugov_notify_eeff_cap_changed()` 移出 `sched_profile_mutex`。

## [v2026.09.26] - 2026-09-26

- 移除破坏 POSIX 文件锁与 SQLite WAL 的 ZeroMount，恢复标准 Linux VFS（无系统修改挂载迁移至 [Hybrid Mount](https://github.com/Hybrid-Mount/meta-hybrid_mount) 与 [NeoZygisk](https://github.com/JingMatrix/NeoZygisk)）。
- 更新 `cpufreq_schedutil.c` / `cpufreq_schedutil_plus.c`，加入无锁分簇频率上限（`sched_power_profile` 0–3 档）与 `CPUFREQ_RELATION_H`。
- 系统节拍频率切换至 `CONFIG_HZ=360`（$1000 / 360 \approx 2.777\text{ ms}$）。
- `drivers/input/input.c` 触控加速限定于 `EV_ABS` 并增加 60 ms `atomic_long_cmpxchg()` 防抖与 35 ms EAS 加速。
- 使用 USB CDC NCM 替代 RNDIS，修复 `u_ether.c` Qdisc UAF 并在网卡卸载前取消 `hrtimer`。
- 稳定 SuSFS v1.5.5：补充 `drop_super(s)`、初始化 `generic_fillattr()` 字段、哈希表 RCU 化、将 `kern_path`/`GFP_KERNEL` 移出spinlock、将 `prctl`/`reboot` 超级调用限定为 `current_uid().val == 0`。
- 集成 KernelSU-Next v3.4.0-legacy（`CONFIG_KSU_MANUAL_HOOK=y`），修复 `ksu_try_umount()` 路径校验，将 `TASK_STRUCT_NON_ROOT_USER_APP_PROC` 限定于 UID `>= 10000`。
- 恢复 `cubic` + `fq_codel`，禁用 `CONFIG_NFS_FS`，启用 `CONFIG_CIFS=y`，将 UFS 3.1 队列深度调至 256。
- 更新 `rmx3357-neocore-companion`：`power_sync.sh` 增加 `:cy` 掩码，ART 参数移至 `system.prop`，蓝牙绑定循环改用 shell 内建命令。
