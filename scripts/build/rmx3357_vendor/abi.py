"""Read-only checks on packaged AArch64 exports and module metadata."""

import gzip
import hashlib
import os
import struct
import subprocess
import zlib

VERMAGIC = "4.19.191+ SMP preempt mod_unload modversions aarch64"
BOOT = "boot-rmx3357-neocore.img"
ARCHIVE = "rmx3357-neocore-modules.tar.gz"
EXPECTED = {BOOT, ARCHIVE, "boot-rmx3357-stock-500.img", "Image.gz"}
SLOTS = {
    19: "cgroup_storage_map_ops",
    20: "reuseport_array_ops",
    21: "cgroup_storage_map_ops",
    24: "sk_storage_map_ops",
    25: "dev_map_hash_ops",
    27: "ringbuf_map_ops",
}


def require(value, message):
    if not value:
        raise ValueError(message)


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def command(*cmd):
    p = subprocess.run(
        cmd,
        env={**os.environ, "LC_ALL": "C"},
        check=True,
        stdin=subprocess.DEVNULL,
        capture_output=True,
        text=True,
    )
    return p.stdout


def symvers(path, only_core=True):
    entries = {}
    for row in path.read_text().splitlines():
        crc, symbol, provider, kind, *_ = row.split()
        if only_core and provider != "vmlinux":
            continue
        require(symbol not in entries, f"duplicate export: {symbol}")
        entries[symbol] = (int(crc, 16), kind)
    require(entries, f"empty symbol set: {path}")
    return entries


def verify_cmdline(boot):
    parts = boot[64:576].split(b"\0")[0] + boot[608:1632].split(b"\0")[0]
    for arg in parts.split():
        require(
            arg.partition(b"=")[0] != b"neocore.coloros17_bpf",
            "unexpected kernel version override",
        )
        require(
            arg not in (b"androidboot.selinux=permissive", b"enforcing=0", b"selinux=0"),
            "permissive boot argument",
        )


def verify_boot(out, core, failures):
    manifest = {}
    for row in (out / "SHA256SUMS.txt").read_text().splitlines():
        checksum, name = row.split()
        require(name in EXPECTED and name not in manifest, f"unexpected file {name}")
        manifest[name] = checksum
    require(set(manifest) == EXPECTED, "incomplete SHA256SUMS")
    for name, expected in manifest.items():
        require(digest(out / name) == expected, f"bad checksum: {name}")
    boot = (out / BOOT).read_bytes()
    require(len(boot) == 32 * 1024**2 and boot[:8] == b"ANDROID!", "boot size/magic")
    ksize = struct.unpack_from("<I", boot, 8)[0]
    page, version = struct.unpack_from("<II", boot, 36)
    require((page, version) == (2048, 2), "unexpected Android boot header")
    verify_cmdline(boot)
    packed = boot[page : page + ksize]
    require(packed == (out / "Image.gz").read_bytes(), "packaged kernel mismatch")
    image = gzip.decompress(packed)
    require(image[56:60] == b"ARM\x64", "not ARM64 Image")
    start = image.index(b"IKCFG_ST\x1f\x8b\x08") + 8
    embedded = zlib.decompress(image[start:], wbits=31)
    require(embedded == (out / ".config").read_bytes(), "embedded .config mismatch")
    lines = set(embedded.decode().splitlines())
    for name in [
        "ARM64",
        "COMPAT",
        "ARCH_MEDIATEK",
        "MACH_MT6893",
        "MODULES",
        "MODVERSIONS",
        "BLK_CGROUP",
        "BPF",
        "BPF_SYSCALL",
        "CGROUP_BPF",
        "BPF_JIT",
        "BPF_JIT_ALWAYS_ON",
        "SECURITY_SELINUX",
        "SECURITY_DMESG_RESTRICT",
        "HAVE_ARCH_PREL32_RELOCATIONS",
    ]:
        require(f"CONFIG_{name}=y" in lines, f"missing CONFIG_{name}")
    for name in [
        "SECURITY_SELINUX_BOOTPARAM",
        "SECURITY_SELINUX_DEVELOP",
        "SECURITY_SELINUX_DISABLE",
        "DYNAMIC_DEBUG",
        "KSU_DEBUG",
        "KGDB",
        "DEBUG_FS",
        "PRINTK_MTK_UART_CONSOLE",
        "SERIAL_8250_CONSOLE",
        "USB_SERIAL_CONSOLE",
        "U_SERIAL_CONSOLE",
        "MAGIC_SYSRQ_SERIAL",
    ]:
        require(f"# CONFIG_{name} is not set" in lines, f"unexpected CONFIG_{name}")
    require("CONFIG_MAGIC_SYSRQ_DEFAULT_ENABLE=0x0" in lines, "SysRq default")
    print(
        "boot v2 / ARM64 / embedded release config / command line / file hashes verified"
    )

    syms = {}
    for row in (out / "System.map").read_text().splitlines():
        values = row.split()
        if len(values) == 3:
            addr, kind, name = values
            syms[name] = (int(addr, 16), kind)
    base = syms["_text"][0]

    def offset(name):
        return syms[name][0] - base

    require(syms["oplus_touch_set_high_frame_rate"][1] == "T", "touchpanel symbol")
    slots = []
    for index, name in SLOTS.items():
        (ptr,) = struct.unpack_from("<Q", image, offset("bpf_map_types") + index * 8)
        if ptr != syms[name][0]:
            failures.append(f"BPF slot {index} does not point to {name}")
        else:
            slots.append(index)
    print("matching ARM64 BPF slots:", slots)
    # This branch stores PREL32 value/name pairs and parallel 32-bit CRC arrays.
    # Read the actual Image embedded in boot, not just Module.symvers.
    found = {}
    for suffix in ("", "_gpl"):
        k = offset("__start___ksymtab" + suffix)
        c = offset("__start___kcrctab" + suffix)
        length = offset("__stop___ksymtab" + suffix) - k
        require(
            length % 8 == 0 and length == 2 * (offset("__stop___kcrctab" + suffix) - c),
            "unsupported export table layout",
        )
        for i in range(length // 8):
            name_ref = k + 8 * i + 4
            (delta,) = struct.unpack_from("<i", image, name_ref)
            addr = name_ref + delta
            require(0 < addr < len(image), "invalid export name offset")
            name = image[addr : image.index(b"\0", addr)].decode()
            require(name not in found, f"duplicate Image export {name}")
            (crc,) = struct.unpack_from("<I", image, c + 4 * i)
            found[name] = (crc, "EXPORT_SYMBOL" + suffix.upper())
    require(found == core, "Image and Module.symvers exports/CRCs differ")
    print(
        f"{len(found)} packaged kernel exports, classes and CRCs match Module.symvers"
    )


def mod_info(path):
    # The kmod options below only display ELF metadata; no module loading.
    header = command("readelf", "-h", str(path))
    require(
        "AArch64" in header and "ELF64" in header, f"wrong architecture: {path.name}"
    )
    ver = command("modinfo", "-F", "vermagic", str(path)).strip()
    require(ver == VERMAGIC, f"vermagic mismatch: {path.name}: {ver}")
    imports = {
        v[7]
        for v in map(str.split, command("readelf", "-Ws", str(path)).splitlines())
        if len(v) >= 8 and v[4] == "GLOBAL" and v[6] == "UND"
    }
    crc = {}
    for row in command("modprobe", "--show-modversions", str(path)).splitlines():
        value, name = row.split()
        require(name not in crc, f"duplicate import CRC: {path.name}: {name}")
        crc[name] = int(value, 16)
    require("module_layout" in crc and imports, f"no imports/CRC: {path.name}")
    return imports, crc
