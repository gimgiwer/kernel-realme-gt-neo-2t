# ColorOS 17 FrameBoost and async-binder ABI assessment

> **Status update:** This assessment reflects commit `c5889da9c` (before SchedAssist integration). Later `coloros-17` commits added a bounded `/proc/oplus_binder/ux_flag` bridge in `drivers/android/binder.c` (see [`sched_assist_abi.md`](sched_assist_abi.md)). The FrameBoost procfs/async ioctl endpoints and `vendor.oplus.hardware.urcc.IUrcc/default` remain unimplemented.

This report assesses the ColorOS 17.0.1.200 EEA F.20 userspace ABIs against the NeoCore `4.19.191+` MT6893 kernel at `c5889da9c`. The observed failures are real missing OEM interfaces. No fake procfs node, no no-op ioctl handler, and no Urcc replacement were added.

## Contents

- [Evidence and method](#evidence-and-method)
- [Async-binder boost](#async-binder-boost)
- [FrameBoost procfs and ioctl ABI](#frameboost-procfs-and-ioctl-abi)
- [UAH and Urcc](#uah-and-urcc)
- [Verdict](#verdict)
- [Verification](#verification)

## Evidence and method

The reference artifacts were read from the supplied EROFS images with `dump.erofs --cat --path`.

| Artifact | SHA-256 |
| --- | --- |
| `/lib64/libSchedAssistExtImpl.so` | `9767e6b6efe048a85bb0e6664c8ccf104ca5277323a264adf517ef768ea57de1` |
| `/system/framework/oplus-services.jar` | `5ff05cee7db03c434ca4648c527fd912cb018a551f89d801d45ed8c5889bf53f` |

`libSchedAssistExtImpl.so` is an AArch64 Android 37 shared library. Its exported `SchedAssistExtImpl` methods, relocations, strings, and AArch64 control flow were inspected. The runtime evidence is `/mnt/data/rmx3357-workspace/logcat-full-20261226.txt`.

The F.20 log contains 35 `OplusVideoBoostUtils` failures. Each is paired with `SchedAssist: Failed to open /proc/oplus_binder/ux_flag (2): No such file or directory`. It also contains two `Urcc HAL Service not found` failures followed by `uah_get_urcc_hal_and_link_to_death error:-1`.

## Async-binder boost

### Recovered ABI

`OplusVideoBoostUtils` is using the OEM binder UX flag endpoint. The userspace library has two paths.

| Path | Location | Recovered operation |
| --- | --- | --- |
| Text procfs path | `/proc/oplus_binder/ux_flag` | Open `O_WRONLY`, format `p <tid> <flag>`, write the complete command, close the file, return zero or the negative write/open error. `setBinderThreadUxFlag(int tid, int flag)` implements this path at ELF address `0x11060`. |
| Ioctl path | Same procfs file | `binderSetThreadUxFlagByIoctl(int tid, int flag)` at `0x10c40` validates the flag range, builds `{ int tid; int flag; }`, and issues request `0x407a6900` on the stored fd. Invalid flags return `-EINVAL`. An invalid/missing fd returns `-1`. |

The validation in the ioctl helper accepts the three OEM UX flag values represented by the library and rejects values outside that range. The observed video failures happen before any successful request because opening the procfs endpoint returns `ENOENT`.

### Kernel comparison

The target kernel contains ordinary Binder priority inheritance and the existing NeoCore power/FPSGO/XGF paths. It does not contain the Oplus binder UX hook, the `/proc/oplus_binder/ux_flag` registration, or a matching `0x407a6900` ioctl ABI. `uclamp`, FPSGO, and CPU-frequency boosting change scheduler or frequency policy, while this ABI marks Binder worker threads and relies on an OEM Binder-side consumer of that flag.

**Verdict — reject a kernel bridge.** Adding a procfs file that accepts the text but does not implement Binder-side propagation would report success without changing the transaction scheduler. Translating the request to `uclamp` or FPSGO would change the contract and cannot be called an ABI-compatible fix. The correct fix would require the matching Oplus Binder UX implementation and its task-state propagation rules, which are absent from this source tree.

## FrameBoost procfs and ioctl ABI

### Opened endpoints

The `SchedAssistExtImpl` constructor opens these OEM endpoints and stores their file descriptors.

| Endpoint | Mode | Purpose inferred from callers |
| --- | --- | --- |
| `/proc/oplus_frame_boost/ctrl` | writable | FrameBoost enable state and frame-control commands |
| `/proc/oplus_frame_boost/sys_ctrl` | writable | System-level FrameBoost control |
| `/proc/oplus_frame_boost_async/async_perf_ctrl` | read/write | Asynchronous frame and launch notifications |
| `/proc/oplus_scheduler/sched_assist/im_flag` | writable | Scheduler assist task flag |
| `/proc/oplus_scheduler/sched_assist/ux_task` | writable | UX task control |
| `/proc/oplus_scheduler/sched_assist/im_flag_app` | writable | Per-application scheduler flag |
| `/proc/oplus_scheduler/sched_assist/ux_task_app` | writable | Per-application UX task control |
| `/proc/oplus_scheduler/sched_assist/ddl_task` | writable | Deadline-task control |

`ofbAsyncOpen(char *path)` at `0xcbb0` is a direct `open(path, O_RDWR)` helper. It does not create or emulate the endpoint.

### Recovered request codes

The async endpoint uses ioctl requests with `_IOC_WRITE` and a 48-byte payload. The request family recovered from the disassembly is:

| Operation | Request |
| --- | ---: |
| enqueue | `0xc030fb01` |
| dequeue | `0xc030fb02` |
| focus change | `0xc030fb03` |
| activity change | `0xc030fb04` |
| cold launch | `0xc030fb05` |
| launch | `0xc030fb06` |
| fling | `0xc030fb07` |
| applet | `0xc030fb08` |

The payloads contain the event-specific pid/tid, state, and timestamp or frame identifiers passed by the corresponding `ofbNotify*` method. The library zero-initializes the complete 48-byte request buffer before filling fields, so a compatible implementation must preserve the fixed request size and field layout rather than parse an arbitrary text command.

Other recovered FrameBoost requests are:

| Method | Endpoint | Request |
| --- | --- | ---: |
| `ofbCfgFrameTask` | `async_perf_ctrl` | `0xc030de02` |
| `ofbCfgAppFrameParam` | `async_perf_ctrl` | `0xc044de0a` |
| `ofbSetFps` | `async_perf_ctrl` | `0xc030c030` |

`ofbCfgEnabled(bool)` writes the one-byte ASCII value `1` or `0` to the FrameBoost control path and also uses the system-control path. This is an enable switch for the OEM driver, not a generic scheduler switch.

### Kernel comparison

The target tree already contains MediaTek FPSGO v3, GED, EAS/uclamp, and the built-in open XGF implementation. It has no matching `oplus_frame_boost` or `oplus_frame_boost_async` procfs registration and no handlers for the recovered request family. The existing FPSGO/XGF stack owns frame prediction, queue correlation, and target-FPS behavior. It cannot consume the OEM FrameBoost request structures without an independently recovered implementation of the OEM driver state machine.

**Verdict — reject a FrameBoost stub or translation layer.** A no-op procfs implementation would remove the log errors while leaving every boost request ineffective. A translation into FPSGO/XGF would silently discard event semantics and lifetime/state handling. Leave these interfaces absent and keep the existing real FPSGO/XGF path as the supported frame-performance mechanism.

## UAH and Urcc

The `oplus-services.jar` sources show UAH framework clients such as `UAHResClient`, `UAHPerfManager`, `UAHEventRequest`, `UAHResRequest`, and `UAHRuleCtrlRequest`. The jar does not contain `OplusVideoBoostUtils`, which is supplied by another system component.

The UAH native client resolves the NDK AIDL service:

```text
vendor.oplus.hardware.urcc.IUrcc/default
```

Static inspection of `liboplus-uah-client.so` shows `AServiceManager_isDeclared`, `waitForService`, `checkService`, `IUrcc::fromBinder`, and a Binder death recipient. Runtime therefore fails at service discovery and linking. This is a missing userspace service registration or vendor HAL component, not a kernel scheduling interface.

**Verdict — reject a kernel change and reject a fake Urcc service.** Registering an unrelated Binder service or returning successful handles would make UAH callers believe resources were acquired without applying the vendor policy. Restoring Urcc requires the matching `vendor.oplus.hardware.urcc` AIDL implementation, its service manifest entry, and its vendor-side resource controller.

## Verdict

| Interface | ABI recovered | Implemented here |
| --- | --- | --- |
| Async Binder UX | `/proc/oplus_binder/ux_flag`, text `p tid flag`, ioctl `0x407a6900`, `{tid, flag}` | **Superseded:** implemented later in `drivers/android/binder.c` (`0660 root:system`, `sched_assist_set_binder_ux()`); see [`sched_assist_abi.md`](sched_assist_abi.md). |
| FrameBoost | Three procfs endpoints plus async ioctl family `0xc030fb01..08`, `0xc030de02`, `0xc044de0a`, `0xc030c030` | No. OEM driver state machine is absent and existing FPSGO/XGF already owns the real frame path. |
| UAH/Urcc | `vendor.oplus.hardware.urcc.IUrcc/default` NDK AIDL service | No. This is a userspace HAL dependency, not a kernel lever. |

No fake-success interface was added. No files outside the isolated worktree were changed, and no device, firmware, protected source tree, or remote repository was touched.

## Verification

The assessment was produced on branch `codex/frameboost-bridge` from commit `c5889da9c43614d6690a8eb5fcd2cdb9bf10fdde`.

Checks run for this documentation-only change:

```text
git diff --check                         PASS
libSchedAssistExtImpl.so extraction     PASS via dump.erofs
oplus-services.jar extraction            PASS via dump.erofs
static ELF/JAR/logcat inspection         PASS
fpsgo_open_math_test                     PASS (`fpsgo open math tests: ok`)
fstb_xgf_queue_test                      PASS (`fstb xgf queue tests: ok`)
open_xgf_reference cargo test            PASS (5 passed, 0 failed)
kernel build                             NOT RUN (no kernel code added)
boot-rmx3357-neocore-permissive.img     NOT BUILT (no kernel code added)
```

No boot image SHA-256 is reported because no boot image was built for this assessment. The report commit is created locally after the final diff check and is intentionally not pushed.
