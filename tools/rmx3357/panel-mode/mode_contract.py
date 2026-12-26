# SPDX-License-Identifier: GPL-2.0-only
"""Pure host contract: public GPL mode tables and interfaces, not clean-room.
No driver, kernel build, display commands, DT changes, or device access.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from dataclasses import dataclass
from pathlib import Path

STOCK = "drivers/gpu/drm/panel/oplus20615_samsung_ams643ye01_pvt_1080p_dsi_cmd.c"
DRM = "include/drm/drm_panel.h"
MODES = "drivers/gpu/drm/drm_modes.c"
MTK = "drivers/gpu/drm/mediatek/mediatek_v2/mtk_panel_ext.h"
DSI = "drivers/gpu/drm/mediatek/mediatek_v2/mtk_dsi.c"
CONTROL = "drivers/gpu/drm/panel/oplus21007_samsung_amb670yf01_qhd_dsi_cmd.c"
PINS = {
    STOCK: "a3b06e026e01157b9b7bb9b6cd14004a0a6865cf5b89d5223a655b02b4df0bc9",
    DRM: "2e31aeec015d4a1541de85a94360848cc7a059f06d2eb079749e7904f6421651",
    MODES: "b223656dc16aff93a4297d9736697c728bff7844eda3e1d8353a5b9d4c1e41a2",
    MTK: "36c91420363ff7ae48ad2591e60dd52cd9be30ed9027e39e7e2c44a4ee22e72f",
    DSI: "20c35325ba255559e56e2d79e822582b74506dc29c8e4d280fe4aee46468c5cc",
    CONTROL: "7afc4610519a023903f7a6770c569af7356d9046af24b94f12b125971aec4a17",
}


def read_inputs(stock: Path, ref: Path, flat: bool = False):
    data = {}
    for path, pin in PINS.items():
        p = stock / path if path == STOCK else ref / (Path(path).name if flat else path)
        blob = p.read_bytes()
        if hashlib.sha256(blob).hexdigest() != pin:
            raise ValueError(f"not pinned: {path}")
        data[path] = blob.decode().replace("\r", "")
    return data


def exact(s, rx):
    values = re.findall(rx, s, flags=re.DOTALL)
    if len(values) != 1:
        raise ValueError("expected one match for " + rx)
    return values[0]


def callbacks(data):
    wanted = {
        "get_modes": ["struct drm_panel*", "struct drm_connector*"],
        "ext_param_set": ["struct drm_panel*", "struct drm_connector*", "unsigned int"],
        "mode_switch": [
            "struct drm_panel*",
            "struct drm_connector*",
            "unsigned int",
            "unsigned int",
            "enum MTK_PANEL_MODE_SWITCH_STAGE",
        ],
    }
    for key, types in wanted.items():
        arglist = exact(
            data[DRM if key == "get_modes" else MTK],
            r"int\s*\(\*" + key + r"\)\(([^()]*)\);",
        )
        args = [
            " ".join(re.sub(r"\b[a-zA-Z_]\w*\s*$", "", v).split()).replace(" *", "*")
            for v in arglist.split(",")
        ]
        if args != types:
            raise ValueError("unsupported signature of " + key)
    if not re.search(
        r"->mode_switch\(dsi->panel,\s*&dsi->conn,\s*0,\s*mode_id,", data[DSI]
    ):
        raise ValueError("reassess reference recovery indexing")
    if "DIV_ROUND_CLOSEST_ULL(mul_u32_u32(num, 1000), den)" not in data[MODES]:
        raise ValueError("reassess target refresh handling")
    return wanted


@dataclass(frozen=True)
class Mode:
    clock: int
    hdisplay: int
    hsync_start: int
    hsync_end: int
    htotal: int
    vdisplay: int
    vsync_start: int
    vsync_end: int
    vtotal: int
    hskew: int = 0

    def reported(self):
        # The two pinned progressive modes have no interlace/doublescan/vscan multiplier.
        divisor = self.htotal * self.vtotal
        if divisor <= 0 or self.clock <= 0:
            raise ValueError("invalid totals")
        return (self.clock * 1000 + divisor // 2) // divisor


def parse(body, constants):
    fields = {}
    for name, value in re.findall(r"\.(\w+)\s*=\s*([^,]+),", body):
        if name == "vrefresh":
            continue
        if name not in Mode.__annotations__ or name in fields:
            raise ValueError("unexpected or duplicate field " + name)
        terms = [s.strip() for s in value.split("+")]
        fields[name] = sum(int(t) if t.isdecimal() else constants[t] for t in terms)
    return Mode(**fields)


def profiles(data):
    stock, control = data[STOCK], data[CONTROL]
    pvt = {}
    for label, params in [
        ("default_mode", "ext_params"),
        ("performance_mode", "ext_params_120hz"),
    ]:
        body = exact(
            stock, r"struct drm_display_mode " + label + r"\s*=\s*\{(.*?)\n\};"
        )
        hz = int(exact(body, r"\.vrefresh\s*=\s*(\d+)"))
        ext = exact(
            stock, r"struct mtk_panel_params " + params + r"\s*=\s*\{(.*?)\n\};"
        )
        if hz != int(exact(ext, r"\.vact_timing_fps\s*=\s*(\d+)")):
            raise ValueError("stock mode and extension disagree")
        pvt[parse(body, {})] = hz
    defs = {
        k: int(v)
        for k, v in re.findall(
            r"#define (HAC_FHD|VAC_FHD|HFP|HSA|HBP|VFP|VSA|VBP)\s+\((\d+)\)", control
        )
    }
    rows = exact(
        control, r"drm_display_mode display_mode\[MODE_NUM\]\s*=\s*\{(.*?)\n\};"
    )
    ext_rates = re.findall(r"\.vact_timing_fps\s*=\s*(\d+)", control)
    other = {}
    for i, rate in enumerate((60, 120)):
        body = exact(rows, rf"//fhd_sdc_{rate}_mode\s*\{{(.*?)\}},")
        if int(ext_rates[i]) != rate:
            raise ValueError("control mode and extension disagree")
        other[parse(body, defs)] = rate
    for table in (pvt, other):
        if sorted(table.values()) != [60, 120]:
            raise ValueError("expected one 60 and one 120 profile per fixture")
    return pvt, other


@dataclass(frozen=True)
class Connector:
    # Immutable snapshot only: no DRM object or hardware binding.
    modes: tuple[Mode, ...]


def get_modes(panel):
    modes = tuple(panel)
    return len(modes), Connector(modes)


def resolve(panel, conn, index):
    # Reject foreign modes, even those with the right rounded frequency.
    if len(conn.modes) != len(panel) or set(conn.modes) != set(panel):
        raise ValueError("connector must contain each pinned mode exactly once")
    if not 0 <= index < len(conn.modes):
        raise ValueError("invalid connector index")
    return panel[conn.modes[index]]


def ext_param_set(panel, conn, index):
    nominal = resolve(panel, conn, index)
    if nominal != conn.modes[index].reported():
        raise ValueError("DRM-reported Hz conflicts with nominal profile")
    return nominal


def mode_switch(panel, conn, src, dst):
    # Pure pair validation only. No timing changes, lifecycle or power sequencing.
    if src == dst:
        raise ValueError("not a transition")
    return ext_param_set(panel, conn, src), ext_param_set(panel, conn, dst)


def recovery_index_zero(panel, conn):
    return resolve(panel, conn, 0) == next(iter(panel.values()))


def report(panel):
    n, conn = get_modes(panel)
    reversed_conn = Connector(conn.modes[::-1])
    try:
        forward = mode_switch(panel, conn, 0, 1)
        reverse = mode_switch(panel, conn, 1, 0)
        verdict = (
            "PROFILE_PAIR_MATCH"
            if forward == (60, 120) and reverse == (120, 60)
            else "UNEXPECTED"
        )
    except ValueError as exc:
        verdict = str(exc)
    return {
        "mode_count": n,
        "nominal_hz": list(panel.values()),
        "reported_hz": [m.reported() for m in conn.modes],
        "nominal_after_reorder": [resolve(panel, reversed_conn, i) for i in range(n)],
        "index_zero_default": [
            recovery_index_zero(panel, c) for c in (conn, reversed_conn)
        ],
        "transition_pair": verdict,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("--flat-target", action="store_true")
    ns = parser.parse_args()
    try:
        data = read_inputs(ns.stock, ns.target, ns.flat_target)
        signatures = callbacks(data)
        pvt, other = profiles(data)
        comparison = report(other)
        if comparison["transition_pair"] != "PROFILE_PAIR_MATCH":
            raise ValueError("control failed")
        actual = report(pvt)
        print(
            json.dumps(
                {
                    "scope": "host model only, not a driver or runtime test",
                    "callbacks": signatures,
                    "AMS643YE01-PVT": actual,
                    "AMB670YF01-FHD-independent-control": comparison,
                },
                indent=2,
            )
        )
        return 1 if actual["transition_pair"] != "PROFILE_PAIR_MATCH" else 0
    except OSError as exc:
        # Keep user-specific paths out of shareable host diagnostics.
        print(json.dumps({"error": "cannot read source input", "errno": exc.errno}))
        return 2
    except (ValueError, TypeError, KeyError, IndexError) as exc:
        print(json.dumps({"error": str(exc)}))
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
