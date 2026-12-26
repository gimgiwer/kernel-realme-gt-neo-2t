"""Compare two local RMX3357 boot-v2 board subsets, not bootability or AVB."""

import argparse
import json
import os
import stat
import sys
from hashlib import sha256
from pathlib import Path
from string import hexdigits
from struct import unpack_from

BOOT_BYTES = 32 * 1024 * 1024


class Invalid(ValueError):
    """Only fixed reason codes, never paths or arbitrary exception messages."""


def need(condition, reason):
    if not condition:
        raise Invalid(reason)


def check_fdt(dt):
    """Check v17 block geometry and framing only. Do not interpret properties."""
    magic, total, tree, strings, reserve, ver, compat, _, names, nodes = unpack_from(
        ">10I", dt
    )
    need((magic, total, ver, compat) == (0xD00DFEED, len(dt), 17, 16), "fdt_header")
    need(
        40 <= reserve
        and reserve % 8 == 0
        and reserve + 16 <= tree
        and tree % 4 == 0
        and nodes >= 16
        and nodes % 4 == 0
        and tree + nodes <= strings
        and names > 0
        and strings + names <= total,
        "fdt_bounds",
    )
    need(
        any(unpack_from(">QQ", dt, i) == (0, 0) for i in range(reserve, tree - 15, 16)),
        "fdt_reserve",
    )
    need(
        unpack_from(">II", dt, tree) == (1, 0)
        and unpack_from(">II", dt, tree + nodes - 8) == (2, 9)
        and dt[strings + names - 1] == 0,
        "fdt_framing",
    )


def parts(blob):
    """Accept only the project's legacy layout with one Android DT table v0 entry."""
    need(len(blob) == BOOT_BYTES and blob[:8] == b"ANDROID!", "boot_container")
    k, ka, r, ra, sec, sa, ta, page, version = unpack_from("<9I", blob, 8)
    recover, off, hlen, size, da = unpack_from("<IQIIQ", blob, 1632)
    need((page, version, hlen) == (2048, 2, 1660), "boot_profile")
    need((ka, ra, ta, da) == (0x40080000, 0x51100000, 0x47C80000, 0x47C80000), "layout")
    need(not (sec or sa or recover or off) and k > 0 and r > 0, "boot_sections")

    def padded(n):
        return ((n + page - 1) // page) * page

    rb = page + padded(k)
    tb = rb + padded(r)
    need(104 <= size <= BOOT_BYTES - tb, "dt_bounds")
    image = memoryview(blob)
    table = image[tb : tb + size]
    need(
        unpack_from(">8I", table) == (0xD7B7AB1E, size, 32, 32, 1, 32, page, 0),
        "dt_table",
    )
    need(unpack_from(">8I", table, 32) == (size - 64, 64, 0, 0, 0, 0, 0, 0), "dt_entry")
    check_fdt(table[64:])
    return image[rb : rb + r], table


def read_image(path):
    before = path.lstat()
    need(stat.S_ISREG(before.st_mode) and before.st_size == BOOT_BYTES, "input_profile")

    def opener(name, flags):
        return os.open(
            name, flags | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_NONBLOCK", 0)
        )

    with open(path, "rb", opener=opener) as stream:
        current = os.fstat(stream.fileno())
        need(os.path.samestat(before, current), "input_changed")
        blob = stream.read(BOOT_BYTES + 1)
    ramdisk, table = parts(blob)
    return current, {
        "boot_sha256": sha256(blob).hexdigest(),
        "dt_table_sha256": sha256(table).hexdigest(),
        "packed_ramdisk_sha256": sha256(ramdisk).hexdigest(),
    }


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise Invalid("usage")


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    cli = Parser(
        prog="board_gate.py", description=__doc__, allow_abbrev=False, add_help=False
    )
    cli.add_argument("--baseline", type=Path, required=True, action="append")
    cli.add_argument(
        "--baseline-sha256",
        required=True,
        action="append",
        help="independently trusted digest",
    )
    cli.add_argument("candidate", type=Path)
    if argv in (["-h"], ["--help"]):
        cli.print_help()
        return 0
    source = "arguments"
    try:
        args = cli.parse_args(argv)
        need(len(args.baseline) == len(args.baseline_sha256) == 1, "usage")
        pin = args.baseline_sha256[0]
        need(len(pin) == 64 and all(c in hexdigits for c in pin), "digest_format")
        source = "baseline"
        ref_stat, ref = read_image(args.baseline[0])
        need(ref["boot_sha256"] == pin.lower(), "digest_mismatch")
        source = "candidate"
        st, report = read_image(args.candidate)
        need(not os.path.samestat(ref_stat, st), "same_file")
    except (OSError, ValueError) as err:
        reason = str(err) if isinstance(err, Invalid) else "unreadable"
        print(
            json.dumps({"board_subset": "INVALID", "source": source, "reason": reason})
        )
        return 2

    keys = ("dt_table_sha256", "packed_ramdisk_sha256")
    changed = [key for key in keys if report[key] != ref[key]]
    report.update(
        board_subset="MISMATCH" if changed else "MATCH",
        differences=changed,
        baseline_sha256=ref["boot_sha256"],
        runtime="NOT_TESTED",
        avb="NOT_TESTED",
    )
    print(json.dumps(report, sort_keys=True))
    return 1 if changed else 0


if __name__ == "__main__":
    raise SystemExit(main())
