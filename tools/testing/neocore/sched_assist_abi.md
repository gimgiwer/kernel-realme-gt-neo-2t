# ColorOS 17 SchedAssist ABI

`libSchedAssistExtImpl.so` uses `/proc/oplus_binder/ux_flag` in two ways.

- Text writes from `libSchedAssistExtImpl.so` (`0x5ffc="p "`, `0x5ded=" "`) are `p <tid> <flag>` with no trailing newline (kernel bridge also tolerates `p <tid>, <flag>`).
- The accepted flag values are `0`, `1`, and `2`. The kernel bridge maps them to clear, light UX, and heavy UX respectively.
- The ioctl request is the literal `0x407a6900`. Its user buffer contains two little-endian signed 32-bit values in order, `tid` and `flag`. The request's encoded size is `0x7a`, although userspace initializes only eight bytes. The bridge validates the eight-byte payload and rejects unknown requests.
- The kernel bridge validates TIDs against `PID_MAX_LIMIT` (`find_task_by_vpid` checks live existence), rejects invalid flags with `EINVAL`, and exposes `/proc/oplus_binder/ux_flag` as `0660 root:system` (gid `1000`).

The other SchedAssist proc nodes are outside this bridge. `ddl_task` and `audio/status`
are separate interfaces and are not fabricated here.
