"""RMX3357 stock main only. Python 3.11+. Run from the kernel checkout:

    python3 -IB scripts/ci/rmx3357_stock/test_gate.py
    python3 -IB scripts/ci/rmx3357_stock/gate.py out

Ordinary CI exercises synthetic cases; a successful source build is not a
release approval. An explicit stock tag must pass the real gate before upload.
The kernel command prints exactly the SHA-256 of the verified profile-specific build
manifest. Pass it as --companion-for HEX after packaging, with the original
candidate under out/modules_dl; that command prints the verified ZIP digest.
CI binds both receipts to this run's stock main commit, then rechecks the
downloaded files and the remote main/tag tips before the existing release step.

System.map locates the actual linked PREL32 tables in both staged kernels.
The stock selector is derived offline by freeze.py from ten exact vendor
modules. IDs are truncated name hashes selecting the 515 required exports
and 97 forbidden peer exports. Image and Module.symvers CRCs are cross-checked
for build consistency, while exact factory CRC matching is not required because
kernel/module.c tolerates vendor CRC mismatches (TAINT_FORCED_MODULE) and
build_kernel.sh enforces pahole KABI struct layouts.
P means non-GPL export required, K any supported class, X stock peer export
which the kernel must not also provide. This checks static identity, imports
and packaging, not runtime layouts, boot trust, signatures or hardware.
"""

import argparse
import hashlib
import re
import struct
import sys
import tarfile
import zipfile
import zlib
from pathlib import Path

IDS_SHA = "6d38a3627a297fa5b843d9d5830d5f431dc2774ecda17887446e320082eb963c"
STOCK_SHA = "07812d9d9498bc076562f864595dc4b6e3f5a2561aece1c97c951bce3b77bcd3"
STOCK = "boot-rmx3357-stock-500.img"
BOOTS = ("boot-rmx3357-neocore.img", "boot-rmx3357-neocore-permissive.img")
# SHA-256 of both fixed-width cmdline fields, including NUL padding.
PROFILES = {
    BOOTS[0]: "417316372663828709a18cc5b9069a889912d2fa903d6b67ec3e170e3e5539db",
    BOOTS[1]: "f9065f0c1c11712da283eeae0d1541f3ed6f06e716dfefd1e4de5e14ddd58a32",
}
ARCHIVE = "rmx3357-neocore-modules.tar.gz"
ZIP = "rmx3357-neocore-companion.zip"
ASSETS = {*BOOTS, STOCK, ARCHIVE, "Image.gz"}
MIB = 1024 * 1024


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def stream_hash(stream):
    with stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def regular(path):
    require(
        path.is_file() and not path.is_symlink() and path.stat().st_size,
        "missing or invalid file",
    )
    return path


def manifest(out, *, release=False):
    if release:
        require(not (out / BOOTS[1]).exists(), "unexpected permissive image")
    raw = regular(out / "SHA256SUMS.txt").read_bytes()
    checks = {}
    for line in raw.decode("ascii").split("\n")[:-1]:
        match = re.fullmatch(r"([a-f0-9]{64})  ([a-z0-9A-Z._-]+)", line)
        require(
            match and match[2] in ASSETS and match[2] not in checks,
            "invalid manifest entry",
        )
        checks[match[2]] = match[1]
    if release:
        require(
            raw.endswith(b"\n") and checks.keys() == ASSETS - {BOOTS[1]},
            "incomplete release manifest",
        )
        return verify_files(out, raw, checks)
    require(raw.endswith(b"\n") and checks.keys() == ASSETS, "incomplete manifest")
    return verify_files(out, raw, checks)


def verify_files(out, raw, checks):
    require(checks[STOCK] == STOCK_SHA, "wrong stock rollback image")
    for name in sorted(checks):
        require(
            stream_hash(regular(out / name).open("rb")) == checks[name],
            "artifact hash mismatch",
        )
    return sha(raw)


def boot_kernel(boot):
    require(
        len(boot) == 32 * MIB and boot[:8] == b"ANDROID!", "unexpected boot envelope"
    )
    (size,) = struct.unpack_from("<I", boot, 8)
    page, version = struct.unpack_from("<II", boot, 36)
    require(
        (page, version) == (2048, 2) and 0 < size <= 30 * MIB, "unexpected boot layout"
    )
    return boot[page : page + size]


def image_bytes(packed):
    gz = zlib.decompressobj(31)
    data = gz.decompress(packed, 128 * MIB)
    require(
        gz.eof and not gz.unused_data and data[56:60] == b"ARM\x64",
        "invalid ARM64 Image.gz",
    )
    return data


def offsets(path):
    names = {"_text", "vermagic"}
    names.update(
        f"__{end}___{table}{suffix}"
        for end in ("start", "stop")
        for table in ("ksymtab", "kcrctab")
        for suffix in ("", "_gpl")
    )
    symbols = {}
    for line in regular(path).read_text(encoding="ascii").splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[2] in names:
            require(fields[2] not in symbols, "ambiguous System.map")
            symbols[fields[2]] = int(fields[0], 16)
    require(symbols.keys() == names, "incomplete System.map")
    return {key: value - symbols["_text"] for key, value in symbols.items()}


def exports(image, off):
    """4.19 ARM64: PREL32 value/name pairs and parallel absolute u32 CRCs."""
    found = {}
    for suffix in ("", "_gpl"):
        k, end = (off[f"__{x}___ksymtab{suffix}"] for x in ("start", "stop"))
        c, stop = (off[f"__{x}___kcrctab{suffix}"] for x in ("start", "stop"))
        require(
            0 < k < end <= c < stop <= len(image)
            and (end - k) % 8 == 0
            and end - k == 2 * (stop - c),
            "invalid PREL32 bounds",
        )
        for i in range((end - k) // 8):
            ref = k + 8 * i + 4
            addr = ref + struct.unpack_from("<i", image, ref)[0]
            require(0 < addr < len(image), "invalid PREL32 name")
            name = image[addr : image.index(b"\0", addr, addr + 256)].decode("ascii")
            require(
                re.fullmatch(r"\w+", name) and name not in found,
                "invalid or duplicate export",
            )
            (crc,) = struct.unpack_from("<I", image, c + 4 * i)
            found[name] = (crc, "EXPORT_SYMBOL" + suffix.upper())
    return found


def crosscheck(core, path):
    sidecar = {}
    for row in regular(path).read_text(encoding="ascii").splitlines():
        crc, name, provider, kind = row.split()
        if provider == "vmlinux":
            require(
                name not in sidecar and re.fullmatch(r"0x[0-9a-f]{8}", crc),
                "malformed kernel export",
            )
            sidecar[name] = (int(crc, 16), kind)
    require(core and sidecar == core, "Image and Module.symvers disagree")


def profile():
    raw = Path(__file__).with_name("ids.txt").read_bytes()
    require(sha(raw) == IDS_SHA, "unverified stock selector")
    ids = {
        key: group for group, key in map(str.split, raw.decode("ascii").splitlines())
    }
    require(
        [list(ids.values()).count(x) for x in "KPX"] == [457, 58, 97],
        "incomplete selector",
    )
    return ids


def check_exports(core, ids, *, builtin_connectivity=False):
    matched = set()
    for name, (_crc, kind) in sorted(core.items()):
        key = sha(name.encode())[:16]
        group = ids.get(key)
        if not group:
            continue
        if not builtin_connectivity:
            require(group != "X", "stock peer export collision")
        require(
            group != "P" or kind == "EXPORT_SYMBOL",
            "GPL-only export for proprietary import",
        )
        require(key not in matched, "stock selector collision")
        matched.add(key)
    expected = (
        set(ids) if builtin_connectivity else {k for k, v in ids.items() if v != "X"}
    )
    require(
        matched == expected,
        "missing required stock export",
    )


def kernels(out, *, release=False):
    packed = (out / "Image.gz").read_bytes()
    for name in BOOTS[:1] if release else BOOTS:
        boot = (out / name).read_bytes()
        require(boot_kernel(boot) == packed, "boot kernel differs from Image.gz")
        require(
            sha(boot[64:576] + boot[608:1632]) == PROFILES[name], "wrong boot profile"
        )
    return packed


def check_uncompressed(files):
    require(
        not any(name.endswith((".ko.gz", ".ko.xz", ".ko.zst")) for name in files),
        "unexpected compressed module in stock package",
    )


def check_module_order(out, prefix, actual):
    """Match the staged inventory to Kbuild, not just another copy of the stage."""
    check_uncompressed(actual)
    order = regular(out / "modules.order").read_bytes()
    base = "modules/" + prefix
    require(
        actual.get(base + "modules.order") == sha(order),
        "staged modules.order differs from Kbuild",
    )
    paths = order[:-1].decode("ascii").split("\n")
    require(
        order.endswith(b"\n")
        and len(paths) == len(set(paths))
        and all(re.fullmatch(r"kernel/[A-Za-z0-9_./+-]+\.ko", p) for p in paths),
        "invalid modules.order",
    )
    require(
        {base + p for p in paths} == {p for p in actual if p.endswith(".ko")},
        "staged module set differs from Kbuild",
    )


def kernel(out, *, release=False, builtin_connectivity=False):
    receipt = manifest(out, release=release)
    image = image_bytes(kernels(out, release=release))
    off = offsets(out / "System.map")
    pos = off["vermagic"]
    require(0 < pos < len(image), "invalid vermagic offset")
    magic = image[pos : image.index(b"\0", pos, pos + 128)].rstrip()
    # Annotated tags can omit '+'. kernel/module.c:same_magic ignores the
    # release token for versioned modules. Limit this profile to 4.19.191.
    require(
        re.fullmatch(
            rb"4\.19\.191\+? SMP preempt mod_unload modversions aarch64", magic
        ),
        "unexpected kernel vermagic",
    )
    core = exports(image, off)
    crosscheck(core, out / "Module.symvers")
    check_exports(core, profile(), builtin_connectivity=builtin_connectivity)
    stage = out / "modules_stage"
    actual = {}
    prefix = "lib/modules/" + magic.split()[0].decode("ascii") + "/"
    require(not stage.is_symlink() and stage.is_dir(), "missing module stage")
    for path in stage.rglob("*"):
        require(not path.is_symlink(), "linked module stage")
        if not path.is_dir():
            name = path.relative_to(stage).as_posix()
            require(
                path.is_file() and name.startswith(prefix), "unexpected staged file"
            )
            actual["modules/" + name] = stream_hash(path.open("rb"))
    check_module_order(out, prefix, actual)
    require(
        actual == bundle_files(out / ARCHIVE),
        "bundle differs from current module stage",
    )
    return receipt


def companion(out, receipt, *, release=False):
    folder = out / "modules_dl"
    if release:
        require(
            manifest(folder, release=True) == receipt,
            "not this run's release kernel manifest",
        )
        return verify_package(out, folder)
    require(manifest(folder) == receipt, "not this run's kernel manifest")
    return verify_package(out, folder)


def verify_package(out, folder):
    package = regular(out / ZIP)
    compare_modules(folder / ARCHIVE, package)
    return stream_hash(package.open("rb"))


def read_module_index(stream, base):
    """Check path coverage, not the ELF dependency graph computed by depmod."""
    digest = hashlib.sha256()
    rows = {}
    for line in stream:
        digest.update(line)
        module, colon, deps = line.decode("ascii").partition(":")
        path = base + module
        require(
            colon and line.endswith(b"\n") and path not in rows, "invalid modules.dep"
        )
        rows[path] = [base + dep for dep in deps.split()]
    return digest.hexdigest(), rows


def bundle_files(bundle):
    expected = {}
    index = {}
    with tarfile.open(bundle, "r:gz") as tar:
        for entry in tar:
            if entry.isdir():
                continue
            name = "modules/" + entry.name
            require(
                entry.isfile()
                and (entry.size > 0 or not entry.name.endswith(".ko"))
                and entry.name.startswith("lib/modules/")
                and all(x not in ("", ".", "..") for x in entry.name.split("/"))
                and name not in expected,
                "invalid module bundle",
            )
            stream = tar.extractfile(entry)
            if stream is None:
                raise ValueError("unreadable module bundle entry")
            if re.fullmatch(r"lib/modules/[^/]+/modules\.dep", entry.name):
                with stream:
                    require(entry.size and not index, "empty or duplicate modules.dep")
                    expected[name], index = read_module_index(
                        stream, name.removesuffix("modules.dep")
                    )
            else:
                expected[name] = stream_hash(stream)
    check_uncompressed(expected)
    modules = {name for name in expected if name.endswith(".ko")}
    require(modules, "empty module bundle")
    require(index.keys() == modules, "missing or stale modules.dep")
    require(
        all(dep in modules for row in index.values() for dep in row),
        "unknown dependency in modules.dep",
    )
    return expected


def compare_modules(bundle, package):
    expected = bundle_files(bundle)
    actual = {}
    with zipfile.ZipFile(package) as archive:
        for item in archive.infolist():
            name = item.filename
            if name.startswith("modules/") and not item.is_dir():
                require(name not in actual, "duplicate module entry")
                actual[name] = stream_hash(archive.open(item))
    require(expected == actual, "companion modules differ from this run's bundle")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--companion-for", metavar="MANIFEST_SHA256")
    parser.add_argument("--release", action="store_true", help="require Enforcing only")
    parser.add_argument(
        "--builtin-connectivity",
        action="store_true",
        help="require all 97 connectivity peer exports in vmlinux instead of forbidding them",
    )
    args = parser.parse_args()
    try:
        if args.companion_for is None:
            print(
                kernel(
                    args.out,
                    release=args.release,
                    builtin_connectivity=args.builtin_connectivity,
                )
            )
        else:
            print(companion(args.out, args.companion_for, release=args.release))
    except (
        OSError,
        ValueError,
        EOFError,
        struct.error,
        zlib.error,
        zipfile.BadZipFile,
        tarfile.TarError,
    ) as error:
        sys.exit(
            f"Stock release blocked: {error if type(error) is ValueError else 'bad or missing artifact'}"
        )
