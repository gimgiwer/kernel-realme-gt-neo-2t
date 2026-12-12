"""Local-only reconstruction of ids.txt. Never upload vendor modules.

Source: ten original RMX3357 /vendor/lib/modules files (vendor partition
SHA-256 bc49efa45d76e0ef59ab828c38846a8302df13460006a1af4caa64b6ef9b96d2).
Use a trusted private directory, Linux kmod and GNU readelf. From repo root:

    q=scripts/ci/rmx3357_stock
    python3 -IB "$q/freeze.py" "$STOCK_DIRECTORY" | cmp - "$q/ids.txt"

The displayed CRC and IDs hashes must also match gate.py. 579 distinct
imports include 64 resolved by 97 peer exports; the remaining 515 require
kernel providers. No module is loaded. Changes to reference inputs, counts,
boot profiles or hashes require a fresh reviewed stock baseline, never a
snapshot of a failed candidate. CI does not regenerate the reference.
"""

import hashlib
import subprocess
import sys
from pathlib import Path

STOCK = "acdad03fefa7e260c80e9333dbf75d92a35b6e13db7a0a6ec3b1e195b977497d"
MAGIC = "4.19.191+ SMP preempt mod_unload modversions aarch64"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def table(text):
    rows = {}
    for line in text.splitlines():
        value, name = line.split()
        require(name not in rows, "duplicate symbol")
        rows[name] = int(value, 16)
    return rows


def freeze(folder):
    files = sorted(folder.resolve(strict=True).glob("*.ko"))
    require(
        len(files) == 10 and all(f.is_file() and not f.is_symlink() for f in files),
        "expected ten original modules",
    )
    listing = "".join(
        f"{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.name}\n" for f in files
    )
    require(hashlib.sha256(listing.encode()).hexdigest() == STOCK, "wrong stock set")
    imports, peers, public = {}, {}, set()
    for path in files:

        def show(*args, path=path):
            return subprocess.check_output(
                [*args, path],
                env={"LC_ALL": "C", "PATH": "/usr/sbin:/usr/bin:/sbin:/bin"},
                stderr=subprocess.PIPE,
                text=True,
                timeout=15,
            ).strip()

        require(
            "AArch64" in show("readelf", "-h") and "ELF64" in show("readelf", "-h"),
            "not ARM64",
        )
        require(
            show("modinfo", "-F", "name") == path.stem
            and show("modinfo", "-F", "vermagic") == MAGIC,
            "metadata mismatch",
        )
        needed = {
            t[7]
            for t in map(str.split, show("readelf", "-Ws").splitlines())
            if len(t) >= 8 and t[4] == "GLOBAL" and t[6] == "UND"
        }
        versions = table(show("modprobe", "--show-modversions"))
        require(
            needed and needed <= versions.keys() and "module_layout" in versions,
            "missing CRC",
        )
        for name, crc in versions.items():
            require(imports.setdefault(name, crc) == crc, "inconsistent import CRC")
        if "Proprietary" in show("modinfo", "-F", "license"):
            public.update(versions)
        if "__ksymtab" in show("readelf", "-SW"):
            exports = table(show("modprobe", "--show-exports"))
            require(not (exports.keys() & peers.keys()), "multiple providers")
            peers.update(exports)
    shared = imports.keys() & peers.keys()
    require(
        all(imports[n] == peers[n] for n in shared) and not public & shared,
        "peer mismatch",
    )
    core = sorted(imports.keys() - peers.keys())
    require(
        (len(core), len(public), len(peers), len(shared)) == (515, 58, 97, 64),
        "unexpected set dimensions",
    )
    canonical = "".join(f"{n} {imports[n]:08x}\n" for n in core).encode()
    selectors = []
    for group, names in (("K", set(core) - public), ("P", public), ("X", peers)):
        for name in names:
            selectors.append(
                group + " " + hashlib.sha256(name.encode()).hexdigest()[:16] + "\n"
            )
    result = "".join(sorted(selectors)).encode()
    print("CRC:", hashlib.sha256(canonical).hexdigest(), file=sys.stderr)
    print("IDs:", hashlib.sha256(result).hexdigest(), file=sys.stderr)
    return result


if __name__ == "__main__":
    try:
        sys.stdout.buffer.write(freeze(Path(sys.argv[1])))
    except (OSError, ValueError, IndexError, subprocess.SubprocessError):
        sys.exit("Cannot reproduce the pinned stock profile.")
