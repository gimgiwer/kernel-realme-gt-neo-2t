# SPDX-License-Identifier: GPL-2.0-only
"""Check early cgroup prerequisites for the RMX3357 ColorOS 17 / NeoCore 4.19 pair.

Place beside scripts/ci/rmx3357_stock/gate.py. Requires Python 3.11+, lpdump
and dump.erofs. Run:
    python3 -IB verify_cgroups419.py --out KBUILD_OUT --super-raw super.img

This is a static screen of default system + vendor JSON on the two-slot raw
LP/EROFS layout, NOT a boot, AVB, cgroup runtime, scheduler or module ABI test.
Keep verify_vendor419.py and the real Android init control independent.
Exit 0 = selected prerequisites present, 1 = missing required kernel support,
2 = invalid inputs, unsupported layout/profile or tooling failure.
"""

import argparse
import importlib.util
import json
import re
import struct
import subprocess
import sys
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

# include/linux/cgroup_subsys.h; block/blk-cgroup.c calls the v1 controller "blkio".
V1 = {
    "blkio": ("BLK_CGROUP", "io"),
    "cpu": ("CGROUP_SCHED", "cpu"),
    "cpuset": ("CPUSETS", "cpuset"),
    "memory": ("MEMCG", "memory"),
    "schedtune": ("SCHED_TUNE", "schedtune"),
}
PATHS = {"system": "/system/etc/cgroups.json", "vendor": "/etc/cgroups.json"}


def ikconfig(image):
    require(
        image.count(b"IKCFG_ST") == image.count(b"IKCFG_ED") == 1,
        "IKCONFIG marker count",
    )
    start = image.index(b"IKCFG_ST") + 8
    stop = image.index(b"IKCFG_ED")
    require(start < stop, "IKCONFIG order")
    gz = zlib.decompressobj(31)
    raw = gz.decompress(image[start:stop], 2 << 20)
    require(gz.eof and not gz.unused_data and raw, "invalid embedded IKCONFIG")
    return raw


def unique(items):
    result = {}
    for key, value in items:
        require(key not in result, f"duplicate key: {key}")
        result[key] = value
    return result


def profile(docs):
    controllers = {}
    for part in PATHS:
        doc = json.loads(docs[part], object_pairs_hook=unique)
        require(
            isinstance(doc, dict) and isinstance(doc.get("Cgroups"), list),
            f"invalid {part} profile",
        )
        for rule in doc["Cgroups"]:
            require(isinstance(rule, dict), "invalid controller")
            name = rule.get("Controller")
            optional = rule.get("Optional", False)
            path = rule.get("Path")
            require(
                isinstance(name, str) and name in V1 and name not in controllers,
                f"unknown or overlapping controller: {name}",
            )
            require(
                isinstance(optional, bool)
                and isinstance(path, str)
                and path.startswith("/"),
                "invalid controller path/optional",
            )
            controllers[name] = {"required": not optional, "path": path}
        if part == "vendor":
            require("Cgroups2" not in doc, "unsupported vendor v2 override")
        else:
            v2 = doc.get("Cgroups2")
            require(
                isinstance(v2, dict)
                and v2.get("Path") == "/sys/fs/cgroup"
                and v2.get("Controllers") == [{"Controller": "freezer", "Path": "."}],
                "unexpected v2 profile",
            )
    require(
        controllers.get("blkio") == {"required": True, "path": "/dev/blkio"}
        and all(controllers.get(k, {}).get("required") for k in ("cpu", "cpuset")),
        "not the expected ColorOS 17 mandatory controller profile",
    )
    return controllers


def inspect(controllers, raw, names, exports):
    config = unique(
        re.findall(r"^CONFIG_([A-Z0-9_]+)=(.*)$", raw.decode("utf-8"), re.MULTILINE)
    )
    require(config.get("IKCONFIG") == "y", "IKCONFIG disabled")
    require(
        ("io_cgrp_subsys" in names) == ("io_cgrp_subsys" in exports),
        "io export disagrees with map",
    )
    missing = []
    for name, row in controllers.items():
        option, stem = V1[name]
        variable = f"{stem}_cgrp_subsys"
        enabled = config.get(option) == "y"
        require(
            enabled == (variable in names), f"IKCONFIG and System.map disagree: {name}"
        )
        row.update(option=f"CONFIG_{option}", symbol=variable, present=enabled)
        if row["required"] and not enabled:
            missing.append(name)
    if (
        config.get("CGROUPS") != "y"
        or not {"cgroup_freeze_show", "cgroup_freeze_write"} <= names
    ):
        missing.append("cgroup2.freeze")
    return {"v1": controllers, "missing": sorted(missing)}


def extents(text, capacity):
    result = {}
    for part in PATHS:
        rows = [
            row
            for row in text.splitlines()
            if row.startswith("super: ") and f": {part} " in row
        ]
        require(len(rows) == 1, f"expected single {part} extent")
        match = re.fullmatch(
            rf"super: (\d+) \.\. (\d+): {part} \((\d+) sectors\)", rows[0]
        )
        require(match, "unexpected lpdump output")
        start, end, count = map(int, match.groups())
        require(
            end - start == count > 0 and start > 0 and end * 512 <= capacity,
            "invalid extent bounds",
        )
        result[part] = (start * 512, end * 512)
    (_, end), (start, _) = sorted(result.values())
    require(end <= start, "overlapping system/vendor extents")
    return result


def probe(out, raw, boot):
    packed = gate.regular(out / "arch/arm64/boot/Image.gz").read_bytes()
    if boot:
        require(
            gate.boot_kernel(gate.regular(boot).read_bytes()) == packed,
            "boot kernel differs",
        )
    image = gate.image_bytes(packed)
    require(b"Linux version 4.19." in image, "not NeoCore 4.19")
    cfg = ikconfig(image)
    symbols = out / "System.map"
    exports = gate.exports(image, gate.offsets(symbols))
    names = {
        f[2] for line in symbols.read_text().splitlines() if len(f := line.split()) == 3
    }
    disk = gate.regular(raw).resolve()
    layouts = [
        extents(
            subprocess.check_output(["lpdump", f"--slot={i}", disk], text=True),
            disk.stat().st_size,
        )
        for i in (0, 1)
    ]
    require(layouts[0] == layouts[1], "system/vendor LP slots disagree")
    docs = {
        part: subprocess.check_output(
            [
                "dump.erofs",
                f"--offset={layouts[0][part][0]}",
                f"--path={path}",
                "--cat",
                disk,
            ]
        )
        for part, path in PATHS.items()
    }
    return {
        "scope": "Static NeoCore 4.19 and default ColorOS cgroups.json only. Not a boot, trust or module-ABI result.",
        "kernel_sha256": gate.sha(packed),
        "boot_kernel_matched": True if boot else None,
        "ikconfig_sha256": gate.sha(cfg),
        "profiles_sha256": {part: gate.sha(doc) for part, doc in docs.items()},
        **inspect(profile(docs), cfg, names, exports),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--super-raw", type=Path, required=True)
    parser.add_argument("--boot", type=Path)
    args = parser.parse_args()
    facts = probe(args.out, args.super_raw, args.boot)
    print(json.dumps(facts, indent=2))
    return int(bool(facts["missing"]))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (
        OSError,
        ValueError,
        zlib.error,
        struct.error,
        subprocess.SubprocessError,
    ) as e:
        print(f"Invalid input: {e}", file=sys.stderr)
        sys.exit(2)
