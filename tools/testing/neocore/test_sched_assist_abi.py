#!/usr/bin/env python3
"""Host checks for the ColorOS 17 /proc/oplus_binder/ux_flag ABI."""

import errno
import struct

IOCTL = 0x407A6900
MAX_TID = 4194304  # PID_MAX_LIMIT on 64-bit Linux


def encode_write(tid: int, flag: int) -> bytes:
    if not -1 <= tid <= MAX_TID:
        raise OSError(errno.ESRCH, "invalid tid")
    if not 0 <= flag < 3:
        raise OSError(errno.EINVAL, "invalid flag")
    return f"p {tid} {flag}".encode("ascii")


def encode_ioctl(tid: int, flag: int) -> bytes:
    if not -1 <= tid <= MAX_TID:
        raise OSError(errno.ESRCH, "invalid tid")
    if not 0 <= flag < 3:
        raise OSError(errno.EINVAL, "invalid flag")
    return struct.pack("<ii", tid, flag)


def test_write_format() -> None:
    assert encode_write(42, 2) == b"p 42 2"
    assert encode_write(-1, 2) == b"p -1 2"
    assert encode_write(0, 1) == b"p 0 1"


def test_ioctl_layout() -> None:
    assert IOCTL == 0x407A6900
    assert encode_ioctl(42, 1) == b"*\x00\x00\x00\x01\x00\x00\x00"
    assert encode_ioctl(-1, 1) == struct.pack("<ii", -1, 1)


def test_accepts_tids_above_legacy_limit() -> None:
    for tid in (32769, MAX_TID):
        assert encode_write(tid, 2) == f"p {tid} 2".encode("ascii")
        assert encode_ioctl(tid, 1) == struct.pack("<ii", tid, 1)


def test_rejects_invalid_values() -> None:
    for tid in (-2, MAX_TID + 1):
        try:
            encode_write(tid, 0)
        except OSError as exc:
            assert exc.errno == errno.ESRCH
        else:
            raise AssertionError("invalid tid accepted")
    try:
        encode_ioctl(42, 3)
    except OSError as exc:
        assert exc.errno == errno.EINVAL
    else:
        raise AssertionError("invalid flag accepted")


if __name__ == "__main__":
    test_write_format()
    test_ioctl_layout()
    test_accepts_tids_above_legacy_limit()
    test_rejects_invalid_values()
    print("OK")
