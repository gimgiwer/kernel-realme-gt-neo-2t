# ColorOS 17 SchedAssist ABI

`libSchedAssistExtImpl.so` uses `/proc/oplus_binder/ux_flag` in two ways.

- Text writes are the exact bytes `p <tid>, <flag>` with no trailing newline.
- The accepted flag values are `0`, `1`, and `2`. The kernel bridge maps them to clear, light UX, and heavy UX respectively.
- The ioctl request is the literal `0x407a6900`. Its user buffer contains two little-endian signed 32-bit values in order, `tid` and `flag`. The request's encoded size is `0x7a`, although userspace initializes only eight bytes. The bridge validates the eight-byte payload and rejects unknown requests.
- Userspace validates TIDs against `MAX_TID = 32768` and rejects invalid flags with `EINVAL`.

The other SchedAssist proc nodes are outside this bridge. `ddl_task` and `audio/status`
are separate interfaces and are not fabricated here.
