# ColorOS 17 SchedAssist ABI

`libSchedAssistExtImpl.so` uses `/proc/oplus_binder/ux_flag` in two ways.

- Text writes from `libSchedAssistExtImpl.so` (`0x5ffc="p "`, `0x5ded=" "`) are `p <tid> <flag>` with no trailing newline (kernel bridge also tolerates `p <tid>, <flag>` and trailing spaces/tabs/newlines, rejecting other trailing data with `-EINVAL`). An overflowing TID returns `-ESRCH`. An overflowing flag or an embedded NUL returns `-EINVAL`.
- The accepted flag values are `0`, `1`, and `2`. The kernel bridge maps them to clear, light UX, and heavy UX respectively.
- The ioctl request is the literal `0x407a6900`. Its user buffer contains two little-endian signed 32-bit values in order, `tid` and `flag`. The request's encoded size is `0x7a`, although userspace initializes only eight bytes. The bridge validates the eight-byte payload and rejects unknown requests.
- The kernel bridge (`drivers/android/binder.c`) treats `tid == -1` and `tid == 0` as the calling thread (`current`), rejects `tid < -1` or `tid > PID_MAX_LIMIT` (or missing tasks via `find_task_by_vpid()`) with `-ESRCH`, rejects invalid flags with `-EINVAL`, requires `CAP_SYS_NICE`, `GLOBAL_ROOT_UID`, or `system` (uid `1000`) via `binder_ux_access_allowed()`, and exposes `/proc/oplus_binder/ux_flag` as `0660 root:system` (gid `1000`).

The `ddl_task`, `audio/status` and `im_flag` nodes have separate interfaces.

## `/proc/oplus_scheduler/sched_assist/ux_task` and `ux_task_app`

`libSchedAssistExtImpl.so` opens both nodes with `O_RDWR`. The local bridge uses mode `0666` and checks the caller on every text write and ioctl, including reads. The port uses the SELinux label `oplus_scheduler_sched_assist_proc`. SELinux can further restrict access.

| Node | Library entry points | Callers allowed by the bridge |
| --- | --- | --- |
| `ux_task` | `ctrlThreadUx`, `readThreadUx`, `setThreadAsUx` | Target's thread group, `CAP_SYS_NICE`, or effective UID 0 (root), 1000 (system), 1013 (media) or 1041 (audio) |
| `ux_task_app` | `ctrlAppThreadUx`, `readAppThreadUx`, `setThreadAsUx` | Target's thread group, `CAP_SYS_NICE`, or effective UID 0 or 1000 |

A shared app UID alone does not grant access to another process. The bridge returns `-EPERM` for an unauthorized target.

### Requests and results

Both ioctls take a pointer to consecutive signed 32-bit fields. Native and compat callers use the same layout. With `CONFIG_COMPAT`, each node converts the pointer with `compat_ptr(arg)` before calling its native handler.

| Operation | Command | Input in field order | Success |
| --- | --- | --- | --- |
| `OPLUS_UX_TASK_IOCTL_READ` | `0x80082700` | `pid, tid` (8 bytes) | Returns the raw `ux_state` snapshot as the ioctl result. The input buffer stays unchanged. |
| `OPLUS_UX_TASK_IOCTL_WRITE` | `0x400c2701` | `pid, tid, value` (12 bytes) | Returns 0. |
| Text write | `p <tid> <value>` | Decimal fields, e.g. `p 42 129` | Returns the byte count. |

Both IDs must be in `1..PID_MAX_LIMIT` in the caller's PID namespace. Both ioctls require `pid` to match the target thread's TGID, even for privileged callers. Missing tasks, mismatches and out-of-range IDs (including `pid = -1`) return `-ESRCH`. Only text writes omit the PID. Unknown commands return `-ENOTTY` and failed user copies return `-EFAULT`.

Text writes accept 1–47 bytes, require whitespace after `p` and also accept `p 42, 129`, trailing whitespace and a single final NUL. Malformed input, embedded NULs and values outside the signed 32-bit range return `-EINVAL`. An overflowing TID returns `-ESRCH`. The parser checks decimal conversion before using either number.

### UX flags on this kernel

- Literal `0` (`SA_OPT_CLEAR`) clears light, heavy and list-pick. Animator and other flags survive.
- Bit 7 (`SA_OPT_SET = 0x80`) sets the selected flags. Without it, a nonzero request clears the selected flags. The writable bits are light (0), heavy (1), animator (2), list-pick (3), turbo (4 with `CONFIG_UCLAMP_TASK`) and list-pick lock (5 with `CONFIG_KERNEL_LOCK_OPT`).
- ColorOS extra bits 8–9 overlap inheritance and one-shot flags here. Writes ignore them, the identity bits 10–11 and all other unsupported bits. Priority in bits 24–31 is not stored. A nonnegative priority-only write succeeds without clearing any state. Bit 31 makes the signed value negative, so both write paths return `-EINVAL`.
- Reads include local scheduler flags. Valid states are nonnegative, leaving negative returns for errors. No extra flags or priority are synthesized on read.

The legacy per-task `ux_state` writer accepts up to 12 bytes, including an optional final NUL. Oversized writes and embedded NULs return `-EINVAL` without applying a partial value.

The new nodes, the legacy `ux_state` writer and Binder’s one-way SurfaceFlinger boosts share a `task_rq_lock()` update. It retries with `cmpxchg()` if the word changes before publication. Queued fair tasks retain their UX list reference while any list-pick reason applies, including one-shot and optional lock boosts. Binder acquires the task and runqueue locks under the node and process inner locks, then releases both before wakeup. The separate `ux_flag` operation replaces the value under the same runqueue lock and drops the UX list reference when the last reason for membership disappears. Scheduler inheritance can still replace the value.

### Host check

Run `python3 tools/testing/neocore/test_sched_assist_abi.py` with matching Clang and LLVM `lli` versions. It exercises the patched C handlers, Binder flag updates and UX list references with simulated kernel services, with and without compat support. Real scheduler concurrency and device SELinux policy require a running kernel.
