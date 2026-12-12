#!/usr/bin/env python3
"""Offline RMX3357 build-04 reproducibility and strict ABI gate. No installation."""

import argparse
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess as sp
import sys
import tempfile
from pathlib import Path

from abi import command, digest, require

HERE = Path(__file__).resolve().parent
TRACE = "modules_stage/lib/modules/4.19.191+/kernel/kernel/trace/trace_mmstat.ko"
VENDOR = Path("vendor/mediatek/kernel_modules")
ROOTS = ("met_drv_v2",) + tuple(
    "connectivity/" + part
    for part in (
        "connfem",
        "conninfra",
        "common",
        "bt/mt66xx",
        "fmradio",
        "gps",
        "wlan/adaptor",
        "wlan/core/gen4m",
    )
)
OUT_FILES = (
    ".config",
    "Module.symvers",
    "System.map",
    "SHA256SUMS.txt",
    "include/config/auto.conf",
    "include/config/kernel.release",
    "scripts/genksyms/genksyms",
    "scripts/mod/modpost",
    "scripts/basic/fixdep",
    "boot-rmx3357-neocore.img",
    "boot-rmx3357-stock-500.img",
    "Image.gz",
    "rmx3357-neocore-modules.tar.gz",
    TRACE,
)
LLVM = (
    "clang",
    "clang.real",
    "ld.lld",
    "llvm-ar",
    "llvm-nm",
    "llvm-objcopy",
    "llvm-objdump",
    "llvm-strip",
)
TOOLS = (
    "aarch64-linux-gnu-as",
    "aarch64-linux-gnu-elfedit",
    "make",
    "readelf",
    "modprobe",
    "modinfo",
)
SUPPORT = ("targets.json", "strict.py", "abi.py", "lane.py")


def inventory(root, sources=False, copy_to=None):
    """Fingerprint/copy selected input files, not object files or firmware examples."""
    require(root.is_dir() and not root.is_symlink(), f"bad source root {root}")
    rows = []
    for path in sorted(root.rglob("*")):
        name = path.relative_to(root).as_posix()
        dst = copy_to / name if copy_to else None
        if path.is_symlink():
            link = path.readlink()
            require(
                not link.is_absolute()
                and path.resolve(strict=True).is_relative_to(root.resolve()),
                f"link outside source tree: {name}",
            )
            row = ["L", name, str(link)]
            if dst:
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.symlink_to(link)
        elif path.is_dir():
            continue
        else:
            require(path.is_file(), f"not a regular input: {name}")
            if (
                sources
                and path.name not in {"Kbuild", "Makefile"}
                and path.suffix not in {".h", ".c", ".inc", ".mk"}
            ):
                continue
            row = ["F", name, digest(path)]
            if dst:
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, dst)
        rows.append(row)
    require(rows, f"empty input tree: {root}")
    return {
        "files": len(rows),
        "sha256": hashlib.sha256(
            json.dumps(rows, separators=(",", ":")).encode()
        ).hexdigest(),
    }


def checked_files(root, files):
    return {name: digest(root / name) for name in files}


def module_hashes(folder):
    require(folder.is_dir() and not folder.is_symlink(), "invalid module directory")
    found = {}
    for p in sorted(folder.glob("*.ko")):
        require(p.is_file() and not p.is_symlink(), f"bad module: {p.name}")
        found[p.name] = digest(p)
    return found


def inputs(a):
    kernel = (a.out / "source").resolve(strict=True)
    require(
        not command("git", "-C", kernel, "status", "--porcelain").strip(),
        "kernel tree not clean",
    )
    return {
        "commit": command("git", "-C", kernel, "rev-parse", "HEAD").strip(),
        "vendor_trees": {p: inventory(kernel.parent / VENDOR / p, True) for p in ROOTS},
        "generated": {
            p: inventory(a.out / p)
            for p in ("include/generated", "arch/arm64/include/generated")
        },
        "kernel": checked_files(a.out, OUT_FILES),
        "clang": checked_files(a.clang, LLVM),
        "builtin_headers": inventory(a.clang.parent / "lib64/clang/12.0.5/include"),
        "tools": checked_files(Path("/usr/bin"), TOOLS),
        "native": module_hashes(a.native),
        "support": checked_files(HERE, SUPPORT),
    }


def match(got, expected, label):
    if got == expected:
        return
    if isinstance(got, dict) and isinstance(expected, dict):
        require(
            got.keys() == expected.keys(),
            f"{label} inventory differs: {sorted(got.keys() ^ expected.keys())}",
        )
        for key in expected:
            match(got[key], expected[key], label + "/" + key)
    raise ValueError(f"{label} differs from the locked reference")


def budget(work, data, log=False):
    avail = [
        shutil.disk_usage(p).free / (1 << 30)
        for p in (work, data, tempfile.gettempdir())
    ]
    mem = int(
        re.search(r"MemAvailable:\s+(\d+)", Path("/proc/meminfo").read_text())[1]
    ) / (1 << 20)
    load = os.getloadavg()[0]
    if log:
        print(
            "GiB: work {:.2f} data {:.2f} tmp {:.2f} memory {:.2f}; load {:.2f}".format(
                *avail, mem, load
            ),
            flush=True,
        )
    require(all(x > y for x, y in zip(avail, (22, 23, 3))), "disk reserve reached")
    require(mem > 4 and load < 12, "memory/load limit reached")


def bounded(cmd, work, data, logfile, env):
    budget(work, data, True)
    with logfile.open("x") as f:
        proc = sp.Popen(
            cmd,
            stdin=sp.DEVNULL,
            stdout=f,
            stderr=sp.STDOUT,
            env=env,
            start_new_session=True,
        )
        try:
            while True:
                try:
                    code = proc.wait(timeout=2)
                    break
                except sp.TimeoutExpired:
                    budget(work, data)
        finally:
            if proc.poll() is None:
                os.killpg(proc.pid, signal.SIGTERM)
                try:
                    proc.wait(timeout=4)
                except sp.TimeoutExpired:
                    os.killpg(proc.pid, signal.SIGKILL)
                    proc.wait()
    require(code == 0, f"Kbuild failed ({code}): {logfile.name}")
    require(
        not re.search(
            r"undefined!|ERROR:|^WARNING: .*undefined|has no CRC",
            logfile.read_text(),
            re.MULTILINE,
        ),
        f"modpost error: {logfile.name}",
    )


def checked_workspace(a):
    """Only build in a caller-supplied parent outside the reviewed inputs."""
    require(a.work is not None, "rebuild requires --work")
    root = a.work.resolve(strict=True)
    require(root.is_dir(), "expected existing --work directory")
    kernel = (a.out / "source").resolve(strict=True)
    for path in (
        kernel,
        kernel.parent / VENDOR,
        a.out,
        a.clang.parent,
        a.reference,
        a.native,
        HERE,
        a.lock.resolve(strict=True).parent,
    ):
        require(not root.is_relative_to(path.resolve()), "--work overlaps inputs")
    return root


def build(a, lock):
    kernel = (a.out / "source").resolve(strict=True)
    for path in (kernel, a.out, a.clang, a.reference, a.work):
        require(
            re.fullmatch(r"[/A-Za-z0-9._+-]+", str(path)),
            "Kbuild requires simple paths",
        )
    available = sorted(os.sched_getaffinity(0))
    n = min(a.jobs, len(available) - 4)
    require(n >= 1, "insufficient CPU reserve")
    cpu = available[::2][:n]
    os.sched_setaffinity(0, cpu)
    budget(a.work, a.native, True)
    work = Path(tempfile.mkdtemp(prefix="ko-replay-", dir=a.work))
    print(
        "New staging directory:",
        work,
        "cpus",
        cpu,
        "nice",
        os.getpriority(os.PRIO_PROCESS, 0),
        flush=True,
    )
    for folder in ("modules", "log", "tmp"):
        (work / folder).mkdir()
    src = work / VENDOR
    for part in ROOTS:
        expected = lock["inputs"]["vendor_trees"][part]
        match(
            inventory(kernel.parent / VENDOR / part, True, src / part), expected, part
        )
        match(inventory(src / part), expected, part + " copy")
    targets = json.loads((HERE / "targets.json").read_text())
    env = {
        "PATH": f"{a.clang}:/usr/bin",
        "LC_ALL": "C",
        "TMPDIR": str(work / "tmp"),
        "HOME": str(work),
    }
    opts = [
        f"O={a.out}",
        "ARCH=arm64",
        f"CC={a.clang}/clang",
        "CLANG_TRIPLE=aarch64-linux-gnu-",
        "CROSS_COMPILE=aarch64-linux-gnu-",
        "CROSS_COMPILE_ARM32=arm-linux-gnueabi-",
        f"LD={a.clang}/ld.lld",
        "HOSTCFLAGS=-DOPENSSL_ENGINE_STUBS",
        f"TOP={work}",
        f"KERNEL_OUT={a.out}",
        "TARGET_BUILD_VARIANT=user",
        "KBUILD_MODPOST_FAIL_ON_WARNINGS=y",
        # Anchor debug paths and __FILE__ to the existing reference checkout.
        # Never rewrite the ELF, MAC, CRC, version tables or build identifiers.
        f"KCFLAGS=-ffile-prefix-map={work}={a.reference}",
    ]
    for tool in ("ar", "nm", "objcopy", "objdump", "strip"):
        opts.append(f"{tool.upper()}={a.clang}/llvm-{tool}")
    symbols = {}
    for name, part, deps, flags in targets:
        folder = src / part
        require(
            folder.resolve(strict=True).is_relative_to(src), f"bad Kbuild dir: {part}"
        )
        extra = " ".join(str(symbols[d]) for d in deps)
        cmd = [
            "/usr/bin/make",
            "-j" + str(len(cpu)),
            "-C",
            str(kernel),
            *opts,
            f"M={folder}",
            f"KBUILD_EXTRA_SYMBOLS={extra}",
            *flags,
            "modules",
        ]
        print("Compiling", name, flush=True)
        bounded(cmd, work, a.native, work / "log" / (name + ".log"), env)
        ko = folder / (name + ".ko")
        require(ko.is_file() and not ko.is_symlink(), f"missing {ko.name}")
        require(
            command("modinfo", "-F", "name", str(ko)).strip() == name,
            f"wrong name {ko.name}",
        )
        symbols[name] = folder / "Module.symvers"
        shutil.copyfile(ko, work / "modules" / ko.name)
    shutil.copyfile(a.out / TRACE, work / "modules" / "trace_mmstat.ko")
    hashes = module_hashes(work / "modules")
    (work / "SHA256SUMS").write_text(
        "".join(f"{h}  modules/{n}\n" for n, h in hashes.items())
    )
    return work


def evaluate(a, stage, lock):
    got = module_hashes(stage / "modules")
    match(got, lock["modules"], "modules")
    print(
        "Byte-exact modules:", len(got), "/ 9 (8 external + trace_mmstat).", flush=True
    )
    args = [
        sys.executable,
        "-B",
        str(HERE / "strict.py"),
        "--native-set-sha256",
        lock["native_set_sha256"],
        "--details",
        "--out",
        str(a.out),
        "--vendor",
        str(a.native),
    ]
    for name in sorted(got):
        args.extend(("--replace", str(stage / "modules" / name)))
    result = sp.run(args, check=False, stdin=sp.DEVNULL, capture_output=True, text=True)
    print(result.stdout, end="", flush=True)
    if result.stderr:
        print(result.stderr, file=sys.stderr, end="")
    require(
        result.returncode in (0, 1) and "strict CRC:" in result.stdout,
        "strict verifier error",
    )
    if result.returncode == 1:
        print("NO-GO: strict check failed. No module installed, signed or loaded.")
    return result.returncode


def read_lock(path):
    lock = json.loads(path.read_text())
    require(
        isinstance(lock, dict)
        and set(lock) == {"inputs", "modules", "native_set_sha256"},
        "invalid lock",
    )
    names = {
        f"{target[0]}.ko" for target in json.loads((HERE / "targets.json").read_text())
    }
    require(
        len(names) == 8 and "fpsgo.ko" not in names and "trace_mmstat.ko" not in names,
        "expected eight build targets",
    )
    refs = lock["modules"]
    require(
        isinstance(refs, dict) and set(refs) == names | {"trace_mmstat.ko"},
        "expected nine reference modules",
    )
    require(isinstance(lock["inputs"], dict), "invalid inputs")
    native = lock["inputs"].get("native")
    require(
        isinstance(native, dict) and set(native) == set(refs) | {"fpsgo.ko"},
        "native module inventory",
    )
    for value in (*refs.values(), *native.values()):
        require(
            isinstance(value, str) and re.fullmatch("[a-f0-9]{64}", value),
            "invalid module checksum",
        )
    listing = "".join(f"{h}  {n}\n" for n, h in sorted(native.items()))
    require(
        hashlib.sha256(listing.encode()).hexdigest() == lock["native_set_sha256"],
        "native module fingerprint",
    )
    return lock


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["verify", "rebuild"])
    parser.add_argument(
        "--lock",
        type=Path,
        required=True,
        help="independently reviewed, private reference manifest",
    )
    parser.add_argument(
        "--out", type=Path, required=True, help="complete ARM64 output directory"
    )
    parser.add_argument(
        "--native", type=Path, required=True, help="stock vendor modules"
    )
    parser.add_argument(
        "--clang", type=Path, required=True, help="Android Clang bin directory"
    )
    parser.add_argument(
        "--reference",
        type=Path,
        required=True,
        help="reviewed stage containing modules/",
    )
    parser.add_argument(
        "--work",
        type=Path,
        help="existing external parent for fresh staging (rebuild only)",
    )
    parser.add_argument(
        "--stage", type=Path, help="alternate stage containing modules/ (verify only)"
    )
    parser.add_argument("--jobs", choices=range(1, 5), default=4, type=int)
    a = parser.parse_args()
    require(
        not (a.mode == "rebuild" and a.stage), "rebuild always uses a fresh directory"
    )
    require(not (a.mode == "verify" and a.work), "--work is for rebuild only")
    lock = read_lock(a.lock)
    for name in ("out", "native", "clang", "reference"):
        setattr(a, name, getattr(a, name).resolve(strict=True))
    if a.mode == "rebuild":
        a.work = checked_workspace(a)
    os.environ["PATH"] = "/usr/bin"
    os.environ["LC_ALL"] = "C"
    os.environ["GIT_OPTIONAL_LOCKS"] = "0"
    os.setpriority(os.PRIO_PROCESS, 0, max(17, os.getpriority(os.PRIO_PROCESS, 0)))
    match(inputs(a), lock["inputs"], "inputs")
    match(module_hashes(a.reference / "modules"), lock["modules"], "reference")
    print("Inputs and original 9-module reference pinned.", flush=True)
    stage = a.stage or a.reference
    if a.mode == "rebuild":
        try:
            stage = build(a, lock)
        finally:
            match(inputs(a), lock["inputs"], "postbuild inputs")
            match(
                module_hashes(a.reference / "modules"),
                lock["modules"],
                "postbuild reference",
            )
    return evaluate(a, stage, lock)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, sp.SubprocessError) as exc:
        print("ERROR:", exc, file=sys.stderr)
        sys.exit(2)
