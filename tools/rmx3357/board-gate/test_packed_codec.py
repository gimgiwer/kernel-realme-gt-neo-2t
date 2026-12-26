"""Linux-only synthetic codec check. No real boot, signing or Android inputs."""

import gzip
import hashlib
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

PIN = "1ef29846a363db25d3f277de5619e01878241ff3d9bf760bddda994419198dcc"
PAGE = 2048


def need(ok, what):
    if not ok:
        raise SystemExit("FAIL: " + what)


def data(tag):
    return b"".join(hashlib.sha256(bytes([tag, n])).digest() for n in range(24)) * 2


def fixture(kernel, rd):
    # Minimal Android boot-v2 layout, with test bytes instead of executable code.
    header = bytearray(PAGE)
    header[:8] = b"ANDROID!"
    struct.pack_into(
        "<9I",
        header,
        8,
        len(kernel),
        0x40080000,
        len(rd),
        0x51100000,
        0,
        0,
        0x47C80000,
        PAGE,
        2,
    )
    table = bytearray(158)
    struct.pack_into(">8I", table, 0, 0xD7B7AB1E, 158, 32, 32, 1, 32, PAGE, 0)
    struct.pack_into(">8I", table, 32, 94, 64, 0, 0, 0, 0, 0, 0)
    struct.pack_into(">10I", table, 64, 0xD00DFEED, 94, 56, 88, 40, 17, 16, 0, 6, 32)
    struct.pack_into(">8I", table, 120, 1, 0, 3, 4, 0, 42, 2, 9)
    table[152:] = b"value\0"
    struct.pack_into("<IQIIQ", header, 1632, 0, 0, 1660, len(table), 0x47C80000)
    need(max(len(kernel), len(rd)) < PAGE, "fixture size")
    return bytes(header) + b"".join(v.ljust(PAGE, b"\0") for v in (kernel, rd, table))


def fields(b):
    need(b[:8] == b"ANDROID!" and len(b) == 4 * PAGE, "container")
    k, _, r, _, sec, _, _, page, version = struct.unpack_from("<9I", b, 8)
    recover, off, hlen, size, _ = struct.unpack_from("<IQIIQ", b, 1632)
    need((page, version, hlen, sec, recover, off) == (PAGE, 2, 1660, 0, 0, 0), "layout")
    need(0 < k <= PAGE and 0 < r <= PAGE and 0 < size <= PAGE, "section size")
    return tuple(b[i * PAGE : i * PAGE + n] for i, n in enumerate((k, r, size), 1))


def run(binary, preserve):
    old = gzip.compress(data(1), compresslevel=6, mtime=0)
    new = gzip.compress(data(2), compresslevel=6, mtime=0)
    # Different compression parameters make silent recompression observable.
    raw = data(3)
    packed = gzip.compress(raw, compresslevel=1, mtime=0)
    base = fixture(old, packed)
    dt = fields(base)[2]
    with tempfile.TemporaryDirectory() as d:
        path = Path(d)

        def tool(*args):
            cmd = [
                "bwrap",
                "--unshare-all",
                "--new-session",
                "--die-with-parent",
                "--clearenv",
                "--ro-bind",
                str(binary),
                "/magiskboot",
                "--dev",
                "/dev",
                "--bind",
                d,
                "/work",
                "--chdir",
                "/work",
                "/magiskboot",
                *args,
            ]
            need(
                hashlib.sha256(binary.read_bytes()).hexdigest() == PIN,
                "wrong tool SHA-256",
            )
            result = subprocess.run(cmd, check=False, capture_output=True, timeout=10)
            need(result.returncode == 0, "isolated " + args[0])

        (path / "base.img").write_bytes(base)
        tool("unpack", *(["-n"] if preserve else []), "-h", "base.img")
        need((path / "header").is_file(), "missing header")
        need(
            (path / "kernel").read_bytes() == (old if preserve else data(1)),
            "input kernel",
        )
        need(
            (path / "ramdisk.cpio").read_bytes() == (packed if preserve else raw),
            "input ramdisk",
        )
        need((path / "dtb").read_bytes() == dt, "input DT table")
        (path / "kernel").write_bytes(new)
        tool("repack", "base.img", "output.img")
        kernel, rd, table = fields((path / "output.img").read_bytes())
        need((path / "base.img").read_bytes() == base, "input modified")
        need(kernel == new, "new compressed kernel")
        need(table == dt, "DT table")
        need(gzip.decompress(rd) == raw, "decoded bytes")
        need((rd == packed) == preserve, "packed comparison")
        print(
            "preserve",
            preserve,
            "raw_equal",
            True,
            "packed_equal",
            rd == packed,
            "kernel_equal",
            kernel == new,
            "dt_equal",
            table == dt,
            "before",
            len(packed),
            "after",
            len(rd),
        )


def run_checks():
    need(len(sys.argv) == 2, "supply only pinned magiskboot path")
    binary = Path(sys.argv[1]).resolve(strict=True)
    need(hashlib.sha256(binary.read_bytes()).hexdigest() == PIN, "wrong tool SHA-256")
    for mode in (False, True):
        run(binary, mode)


def main():
    try:
        run_checks()
    except subprocess.TimeoutExpired:
        raise SystemExit("FAIL: isolated tool timed out") from None
    except (OSError, RuntimeError, ValueError, EOFError, struct.error, zlib.error):
        raise SystemExit("FAIL: synthetic input, sandbox or tool unavailable") from None


if __name__ == "__main__":
    main()
