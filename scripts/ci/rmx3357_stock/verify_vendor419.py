"""Audit the modules packed in an RMX3357 ColorOS raw super against a 4.19 build.

Keep next to scripts/ci/rmx3357_stock/gate.py. Run with Python 3.11+, kmod,
binutils, lpdump and dump.erofs. No kernel module is inserted or rewritten.
Example: python3 -IB verify_vendor419.py --out OUT --super-raw super.raw
Use --vendor-image vendor.img instead for a single EROFS payload without LP checks.
Only two inventories are recognized: all ten modules or the same set minus fpsgo.

Status 0 requires the complete inventory, including files outside modules.load.
Status 1 indicates an ABI mismatch; status 2 indicates bad inputs or tooling.
A passing result does not prove a module is loaded, signed or functional.
"""

import argparse
import hashlib
import importlib.util
import json
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

spec = importlib.util.spec_from_file_location(
    "gate", Path(__file__).with_name("gate.py")
)
if spec is None or spec.loader is None:
    raise ImportError("missing adjacent gate.py")
gate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gate)
require = gate.require

EXPECTED = {
    "bt_drv_6893",
    "connfem",
    "conninfra",
    "fmradio_drv_connac2x",
    "fpsgo",
    "gps_drv",
    "met",
    "trace_mmstat",
    "wlan_drv_gen4m",
    "wmt_chrdev_wifi",
}
BASE = "/vendor/lib/modules/"


def run(*args):
    return subprocess.check_output(
        args, timeout=30, env={"LC_ALL": "C", "PATH": "/usr/sbin:/usr/bin:/sbin:/bin"}
    )


def text(*args):
    return run(*args).decode("ascii").strip()


def vendor_extent(layout):
    rows = [
        line
        for line in layout.splitlines()
        if line.startswith("super: ") and ": vendor " in line
    ]
    require(len(rows) == 1, "expected one linear vendor extent")
    match = re.fullmatch(r"super: (\d+) \.\. (\d+): vendor \((\d+) sectors\)", rows[0])
    if not match:
        raise ValueError("unrecognized lpdump extent")
    start, stop, count = map(int, match.groups())
    require(stop - start == count > 0 and start > 0, "bad vendor extent size")
    return start * 512, count * 512


def load_order(graph, roots):
    done, visiting = [], set()

    def visit(name):
        require(name in graph and name not in visiting, f"invalid dependency: {name}")
        if name not in done:
            visiting.add(name)
            for dep in graph[name]:
                visit(dep)
            visiting.remove(name)
            done.append(name)

    for name in roots:
        visit(name)
    return done


INDEXES = {"modules.load", "modules.dep", "modules.alias", "modules.softdep"}


def inventory(files, requested):
    full = {name + ".ko" for name in EXPECTED}
    modules = files - INDEXES
    active = full - {"fpsgo.ko"}
    require(
        INDEXES <= files and modules in (full, active), "unexpected vendor inventory"
    )
    require(
        len(set(requested)) == len(requested) and set(requested) == active,
        "bad modules.load",
    )
    return modules


def extent(raw, standalone):
    if standalone:
        return 0, raw.stat().st_size
    slots = [vendor_extent(text("lpdump", "-s", str(slot), raw)) for slot in (0, 1)]
    offset, size = slots[0]
    require(
        slots[0] == slots[1] and offset + size <= raw.stat().st_size,
        "vendor extent outside raw super or inconsistent slots",
    )

    return offset, size


def extract(raw, folder, standalone):
    offset, size = extent(raw, standalone)
    digest = hashlib.sha256()
    with raw.open("rb") as stream:
        stream.seek(offset)
        left = size
        while left:
            buf = stream.read(min(left, 1 << 20))
            require(buf, "truncated vendor extent")
            digest.update(buf)
            left -= len(buf)

    def get(path, option="--cat"):
        return run("dump.erofs", f"--offset={offset}", f"--path={path}", option, raw)

    listing = get("/lib/modules", "--ls").decode("ascii")
    files = set()
    for line in listing.splitlines():
        cols = line.split()
        if not cols or not cols[0].isdigit() or cols[-1] in (".", ".."):
            continue
        require(
            len(cols) == 3 and cols[1] == "1" and cols[2] not in files,
            "vendor entry is not a unique regular file",
        )
        files.add(cols[2])
    requested = get("/lib/modules/modules.load").decode("ascii").split()
    modules = inventory(files, requested)
    if "fpsgo.ko" not in modules:
        for index in ("modules.alias", "modules.softdep"):
            require(
                b"fpsgo" not in get("/lib/modules/" + index), "stale fpsgo reference"
            )
    for name in modules:
        (folder / name).write_bytes(get("/lib/modules/" + name))
    graph = {}
    for line in get("/lib/modules/modules.dep").decode("ascii").splitlines():
        name, deps = line.split(":")
        require(name.startswith(BASE) and name not in graph, "bad modules.dep path")
        require(all(p.startswith(BASE) for p in deps.split()), "non-vendor dependency")
        require(
            len(set(deps.split())) == len(deps.split()), "duplicate modules.dep entry"
        )
        graph[name] = deps.split()
    require(set(graph) == {BASE + n for n in modules}, "incomplete modules.dep")
    load_order(graph, graph)
    order = load_order(graph, [BASE + n for n in requested])
    return {
        "vendor_offset": offset,
        "lp_slots_checked": 0 if standalone else 2,
        "vendor_bytes": size,
        "vendor_sha256": digest.hexdigest(),
        "modules_load": [Path(n).stem for n in requested],
        "dependency_closure": [Path(n).stem for n in order],
    }, {Path(n).stem: {Path(p).stem for p in paths} for n, paths in graph.items()}


def kernel(out, boot):
    packed = gate.regular(out / "arch/arm64/boot/Image.gz").read_bytes()
    boot_bytes = gate.regular(boot).read_bytes() if boot else None
    if boot_bytes:
        require(
            gate.boot_kernel(boot_bytes) == packed,
            "boot kernel differs from Image.gz",
        )
    image = gate.image_bytes(packed)
    off = gate.offsets(out / "System.map")
    core = gate.exports(image, off)
    gate.crosscheck(core, out / "Module.symvers")
    pos = off["vermagic"]
    require(0 < pos < len(image), "bad vermagic offset")
    magic = image[pos : image.index(b"\0", pos, pos + 128)].decode("ascii").strip()
    require(
        re.fullmatch(
            r"4\.19\.191\+? SMP preempt mod_unload modversions aarch64", magic
        ),
        "unexpected kernel ABI",
    )
    return {
        "image_gz_sha256": gate.sha(packed),
        "core_exports": len(core),
        "vermagic": magic,
        "boot_sha256": gate.sha(boot_bytes) if boot_bytes else None,
    }, core


def symbols(path, flag):
    pairs = {}
    for line in text("modprobe", flag, path).splitlines():
        value, name = line.split()
        require(
            name not in pairs and re.fullmatch(r"0x[0-9a-f]{8}", value),
            "bad module symbol table",
        )
        pairs[name] = int(value, 16)
    return pairs


def inspect(path, magic):
    def info(key):
        return text("modinfo", "-F", key, path)

    header = text("readelf", "-h", path)
    require(
        all(
            word in header
            for word in ("ELF64", "little endian", "AArch64", "REL (Relocatable")
        ),
        f"not an ARM64 module: {path.name}",
    )
    require(
        info("name") == path.stem and info("vermagic") == magic,
        f"identity: {path.name}",
    )
    imports = {
        f[7]
        for f in map(str.split, text("readelf", "-Ws", path).splitlines())
        if len(f) >= 8 and f[4] == "GLOBAL" and f[6] == "UND"
    }
    crc = symbols(path, "--show-modversions")
    require(
        imports and imports <= crc.keys() and "module_layout" in crc,
        f"missing version for a global import: {path.name}",
    )
    sections = text("readelf", "-SW", path)
    exports = symbols(path, "--show-exports") if "__ksymtab" in sections else {}
    return {
        "sha256": gate.stream_hash(path.open("rb")),
        "imports": crc,
        "exports": exports,
        "dependencies": set(filter(None, info("depends").split(","))),
        "proprietary": "Proprietary" in info("license"),
    }


def audit(core, rows, graph, closure):
    providers = {s: (crc, "vmlinux", kind) for s, (crc, kind) in core.items()}
    for name, row in rows.items():
        for symbol, crc in row["exports"].items():
            require(symbol not in providers, f"duplicate provider: {symbol}")
            providers[symbol] = (crc, name, "peer")
    report = {}
    for name, row in sorted(rows.items()):
        errors, peers = {}, set()
        count = 0
        for symbol, want in row["imports"].items():
            if symbol not in providers:
                errors[symbol] = "missing"
                continue
            got, owner, kind = providers[symbol]
            if owner != "vmlinux":
                peers.add(owner)
                count += 1
            if row["proprietary"] and kind != "EXPORT_SYMBOL":
                errors[symbol] = "not verified as public"
            elif got != want:
                errors[symbol] = f"wanted {want:08x}, {owner} offers {got:08x}"
        require(
            peers == row["dependencies"] == graph[name], f"dependency mismatch: {name}"
        )
        report[name] = {
            "sha256": row["sha256"],
            "version_records": len(row["imports"]),
            "peer_records": count,
            "dependencies": sorted(peers),
            "errors": errors,
            "imports_dynamic_pr_debug": "__dynamic_pr_debug" in row["imports"],
        }
    failed = [name for name, r in report.items() if r["errors"]]
    return {
        "modules": report,
        "failed": failed,
        "failed_in_closure": sorted(set(closure) & set(failed)),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--super-raw", type=Path)
    source.add_argument(
        "--vendor-image", type=Path, help="Standalone EROFS, no LP checks"
    )
    parser.add_argument(
        "--boot", type=Path, help="Also require exact boot-v2 kernel bytes"
    )
    args = parser.parse_args()
    facts, core = kernel(args.out, args.boot)
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        raw = gate.regular(args.super_raw or args.vendor_image).resolve()
        packed, graph = extract(raw, folder, bool(args.vendor_image))
        rows = {p.stem: inspect(p, facts["vermagic"]) for p in folder.glob("*.ko")}
        result = audit(core, rows, graph, packed["dependency_closure"])
    print(json.dumps({**facts, **packed, **result}, indent=2))
    return int(bool(result["failed"]))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (
        OSError,
        ValueError,
        subprocess.SubprocessError,
        struct.error,
        zlib.error,
    ) as error:
        print(f"Invalid input: {error}", file=sys.stderr)
        sys.exit(2)
