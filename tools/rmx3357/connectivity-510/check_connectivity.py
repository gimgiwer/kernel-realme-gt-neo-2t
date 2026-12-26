"""Offline inventory gate for the experimental modular MT6893/5.10 profile.

Only reads a generated kernel .config, include/config/kernel.release and
one consolidated depmod index under STAGE/lib/modules/<release>/modules.dep.
It does not load modules, validate ELF/CRC data, inspect firmware or prove boot.
"""

import argparse
import re
from pathlib import Path

EXPECTED = {
    "ARM64": "y",
    "MODULES": "y",
    "MODVERSIONS": "y",
    "MTK_BTIF": "m",
    "MTK_COMBO": "m",
    "MTK_COMBO_BT": "m",
    "MTK_COMBO_CHIP_CONSYS_6893": "y",
    "MTK_COMBO_WIFI": "m",
    "MTK_CONNSYS_DEDICATED_LOG_PATH": "y",
    "CFG80211": "m",
}
WLAN = {
    "common": ("wlan_drv_gen4m_6893", "wmt_chrdev_wifi_connac2"),
    "single": ("wlan_drv_gen4m", "wmt_chrdev_wifi"),
}


def module_name(path):
    if any(
        p in ("", ".", "..") or not re.fullmatch(r"[A-Za-z0-9_+.-]+", p)
        for p in path.split("/")
    ):
        raise ValueError(f"not a relative module path: {path!r}")
    match = re.fullmatch(
        r"([A-Za-z0-9_+.-]+)\.ko(?:\.(?:gz|xz|zst))?", path.rsplit("/", 1)[-1]
    )
    if not match:
        raise ValueError(f"bad module entry: {path!r}")
    return match[1].replace("-", "_")


def check(config, deps, mode):
    """Check selected flags and the flattened, ordered kmod index, not direct imports."""
    if mode not in WLAN:
        raise ValueError("unrecognized WLAN profile")
    flags = {}
    for line in config.splitlines():
        m = re.fullmatch(r"(?:CONFIG_(\w+)=(.*)|# CONFIG_(\w+) is not set)", line)
        if not m and (
            line.lstrip().startswith(("CONFIG_", "# CONFIG_"))
            or (line.strip() and not line.startswith("#"))
        ):
            raise ValueError("malformed generated config")
        if m:
            key = m[1] or m[3]
            if key in flags:
                raise ValueError(f"duplicate CONFIG_{key}")
            flags[key] = m[2] if m[1] else "n"
    for k, v in EXPECTED.items():
        if flags.get(k) != v:
            raise ValueError(f"need CONFIG_{k}={v}, saw {flags.get(k, 'unset')}")
    if flags.get("WLAN_DRV_BUILD_IN", "n") != "n":
        raise ValueError("built-in WLAN unsupported for this modular profile")
    if mode == "single":
        for key, value in flags.items():
            if (
                key.startswith("MTK_COMBO_CHIP_CONSYS_")
                and key != "MTK_COMBO_CHIP_CONSYS_6893"
                and value != "n"
            ):
                raise ValueError("multiple or unknown chip selection in single profile")
    wlan, char = WLAN[mode]
    bt = "bt_drv_6893"
    required = {
        bt,
        wlan,
        char,
        "connadp",
        "connfem",
        "conninfra",
        "btif_drv",
        "cfg80211",
    }
    providers = {}
    graph = {}
    seen_names = set()
    ambiguous = set()
    for line in deps.splitlines():
        if not line.strip():
            continue
        path, sep, rest = line.partition(":")
        if not sep or path in graph:
            raise ValueError(f"malformed or duplicate depmod entry: {path!r}")
        name = module_name(path)
        if name in seen_names:
            ambiguous.add(name)
        seen_names.add(name)
        if name in required:
            if name in providers:
                raise ValueError(f"ambiguous provider: {name}")
            providers[name] = path
        graph[path] = rest.split()
    missing = required.difference(providers)
    if missing:
        raise ValueError("missing inventory: " + ", ".join(sorted(missing)))
    for consumer, provider in [(bt, "btif_drv"), (wlan, "cfg80211"), (wlan, char)]:
        if providers[provider] not in graph[providers[consumer]]:
            raise ValueError(f"missing depmod edge: {consumer} -> {provider}")
    other_char = WLAN["single" if mode == "common" else "common"][1]
    if any(module_name(p) == other_char for p in graph[providers[wlan]]):
        raise ValueError("mixed WLAN adapters for selected consumer")
    # Restrict the graph walk to dependencies of the selected modules.
    done = set()
    active = set()

    def visit(path):
        if path not in graph:
            raise ValueError(f"unindexed dependency: {path}")
        if path in active:
            raise ValueError(f"dependency cycle: {path}")
        if path not in done:
            if module_name(path) in ambiguous:
                raise ValueError("ambiguous transitive provider")
            active.add(path)
            for needed in graph[path]:
                visit(needed)
            active.remove(path)
            done.add(path)

    for name in sorted(required):
        visit(providers[name])
    # kmod v34 writes the transitive closure, listing consumers before providers.
    # This is index consistency only, not a reconstruction of actual imports.
    for path in sorted(done):
        deps = graph[path]
        rank = {label: i for i, label in enumerate(deps)}
        if len(rank) != len(deps):
            raise ValueError("duplicate depmod dependency")
        for dep in deps:
            for provider in graph[dep]:
                if provider not in rank:
                    raise ValueError("incomplete depmod closure")
                if rank[dep] >= rank[provider]:
                    raise ValueError("inconsistent depmod order")
    return sorted(required)


def check_stage(out, stage, mode):
    release = (out / "include/config/kernel.release").read_text().removesuffix("\n")
    if not re.fullmatch(
        r"5\.10\.236(?:\+|[-+.][A-Za-z0-9_][A-Za-z0-9_.+-]*)?", release
    ):
        raise ValueError("expected generated 5.10.236 release string")
    config = (out / ".config").read_text()
    index = (stage / "lib/modules" / release / "modules.dep").read_text()
    return check(config, index, mode)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("stage", type=Path)
    parser.add_argument("--mode", choices=WLAN, required=True)
    args = parser.parse_args()
    try:
        labels = check_stage(args.out, args.stage, args.mode)
    except OSError as err:
        parser.exit(1, f"BLOCKED: input read error (errno {err.errno})\n")
    except (ValueError, RecursionError) as err:
        parser.exit(1, f"BLOCKED: {err}\n")
    print("Selected config and depmod metadata only:", ", ".join(labels))
    print(
        "Not verified: external build flags, KMI, module load order or device behavior."
    )
