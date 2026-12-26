#!/usr/bin/env python3
"""Strict static RMX3357 vendor-module import and CRC audit. No module loading.
Exit 0 means all ten pass; 1 means a strict gate failed; 2 means a bad input.
Use --replace PATH.ko repeatedly to test staged modules, keeping vendor untouched.
A passing import audit does not validate runtime ABI, module signatures or hardware.
"""

import argparse
import hashlib
import re
import subprocess
import sys
import zlib
from pathlib import Path

from abi import (
    command,
    digest,
    mod_info,
    require,
    symvers,
    verify_boot,
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native-set-sha256", required=True)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--vendor", required=True, type=Path)
    parser.add_argument("--replace", action="append", default=[], type=Path)
    parser.add_argument(
        "--prior-log", type=Path, help="Compare mismatch names with previous real boot"
    )
    parser.add_argument(
        "--details",
        action="store_true",
        help="Print per-module per-symbol mismatch CRCs",
    )
    args = parser.parse_args()
    out = args.out.resolve()
    modules = sorted(args.vendor.resolve().glob("*.ko"))
    listing = "".join(f"{digest(p)}  {p.name}\n" for p in modules)
    require(
        len(modules) == 10
        and hashlib.sha256(listing.encode()).hexdigest() == args.native_set_sha256,
        "wrong native module set",
    )
    candidates = {p.name: p for p in modules}
    replacements = set()
    for p in args.replace:
        require(
            p.name in candidates and p.name not in replacements,
            f"unexpected or duplicate replacement {p.name}",
        )
        candidates[p.name] = p.resolve(strict=True)
        replacements.add(p.name)
    core = symvers(out / "Module.symvers")
    failures = []
    verify_boot(out, core, failures)
    prior = set()
    if args.prior_log:
        prior = set(
            re.findall(
                r"(\w+): disagrees about version of symbol (\w+) \(tolerated\)",
                args.prior_log.read_text(errors="replace"),
            )
        )
        require(prior, "no prior version records in supplied log")
    providers = {name: (entry[0], "vmlinux") for name, entry in core.items()}
    for name, p in candidates.items():
        require(
            command("modinfo", "-F", "name", str(p)).strip()
            == name.removesuffix(".ko"),
            f"module identity mismatch: {name}",
        )
        if "__ksymtab" not in command("readelf", "-SW", str(p)):
            continue
        for row in command("modprobe", "--show-exports", str(p)).splitlines():
            value, sym = row.split()
            require(sym not in providers, f"multiple providers: {sym}")
            providers[sym] = (int(value, 16), name)
    mismatches = set()
    good = 0
    print("module\torigin\timports\tcrc_records\tmissing\tno_crc\tbad_crc\tstatus")
    for name, p in candidates.items():
        imports, crc = mod_info(p)
        missing = (imports | crc.keys()) - providers.keys()
        unversioned = imports - crc.keys()
        wrong = {s for s, v in crc.items() if s in providers and providers[s][0] != v}
        mismatches.update((p.stem, s) for s in wrong)
        for s in sorted(missing | unversioned):
            failures.append(f"{name}: {s} missing provider or CRC")
        if args.details:
            for s in sorted(wrong):
                print(
                    f"CRC\t{name}\t{s}\t{crc[s]:#010x}\t{providers[s][0]:#010x}\t{providers[s][1]}"
                )
        status = "FAIL" if missing or unversioned or wrong else "PASS"
        if status == "PASS":
            good += 1
        origin = "staged" if name in replacements else "native"
        print(
            f"{name}\t{origin}\t{len(imports)}\t{len(crc)}\t{len(missing)}\t{len(unversioned)}\t{len(wrong)}\t{status}"
        )
    print(
        f"strict CRC: {good}/10 modules pass; {len(mismatches)} bad module-symbol pairs, {len({s for _, s in mismatches})} unique symbols"
    )
    if args.prior_log:
        print(
            f"{len(mismatches & prior)} mismatch names also in prior log (name match only, not CRC equivalence)"
        )
        for mod, s in sorted(mismatches - prior):
            print(f"Not in prior log: {mod}:{s}")
    for failure in failures:
        print("FAIL:", failure)
    return 0 if not failures and good == len(modules) else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (
        KeyError,
        OSError,
        ValueError,
        subprocess.SubprocessError,
        zlib.error,
    ) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(2)
