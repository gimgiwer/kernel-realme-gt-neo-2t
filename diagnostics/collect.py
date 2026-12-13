# SPDX-License-Identifier: GPL-3.0-only
"""Collect a local, filtered RMX3357 report with read-only ADB commands."""

import argparse
import json
import re
import subprocess
import sys
import zipfile
from datetime import UTC, datetime
from pathlib import Path

CODEC = r"(?:LHDC(?: V[345])?|LHDC_LL|LDAC|AAC|SBC|aptX(?: HD|-HD)?|LC3|LLAC)"
EVENTS = {
    "lhdc_packets": r"GetNextSourceDataPacket: codec: LHDC",
    "aac_packets": r"GetNextSourceDataPacket: codec: AAC",
    "lhdc_blocked_flag": r"lhdcblacklist=1\b",
    "lhdc_clear_flag": r"lhdcblacklist=0\b",
    "lhdc_underflow": r"lhdc.*underflow",
    "codec_errors": r"(?:lhdc|a2dp|avdt).*(?:fail|reject|unsupported|error)",
    "kernel_faults": r"Kernel panic|BUG: unable to handle|watchdog bite",
    "android_crashes": r"FATAL EXCEPTION:|Fatal signal \d+",
    "selinux_denials": r"avc: +denied",
}


def adb(*args: str) -> str:
    result = subprocess.run(["adb", *args], capture_output=True, timeout=15, check=True)
    return result.stdout.decode(errors="replace").strip()


def bluetooth(text: str) -> dict:
    # Never copy raw lines, peer names, identifiers or connection history.
    result = {}
    for label in ("Current Codec", "Configured codec", "Requested codec", "SEP codec"):
        match = re.search(
            rf"^ *{label}: *({CODEC}) *$", text, re.MULTILINE | re.IGNORECASE
        )
        if match:
            result[label] = match[1]
    for label in ("mIsPlaying", "mA2dpOffloadEnabled"):
        match = re.search(rf"^ *{label}: *(true|false) *$", text, re.MULTILINE)
        if match:
            result[label] = match[1] == "true"
    selected = re.search(r"^ *mCodecConfig: \{codecName:([^\n]+)", text, re.MULTILINE)
    if selected:
        fields = selected[1]
        if match := re.match(rf"({CODEC}),", fields, re.IGNORECASE):
            result["selected"] = match[1]
        for key in ("mSampleRate", "mBitsPerSample", "mChannelMode"):
            if match := re.search(
                rf"{key}:0x[\da-f]+\((\d{{1,6}}|STEREO|MONO)\)", fields
            ):
                result[key] = match[1]
    caps = re.search(
        r"^ *mCodecsSelectableCapabilities: *\n((?: +\{codecName:[^\n]+\n?)+)",
        text,
        re.MULTILINE,
    )
    if caps:
        result["selectable"] = re.findall(
            rf"codecName:({CODEC}),", caps[1], re.IGNORECASE
        )
    for key in ("LHDC transmission bitrate (Kbps)", "Counts (underflow)"):
        if match := re.search(
            rf"^ *{re.escape(key)} *: *(\d{{1,8}}) *$", text, re.MULTILINE
        ):
            result[key + " raw"] = int(match[1])
    return result


def counters(log: str) -> dict[str, int]:
    return {
        name: len(re.findall(pattern, log, re.IGNORECASE))
        for name, pattern in EVENTS.items()
    }


def collect() -> dict:
    if adb("get-state") != "device":
        raise ValueError("ADB unavailable")
    report = {}
    unavailable = []

    def read(key: str, *args: str) -> str:
        try:
            return adb("shell", *args)
        except (subprocess.SubprocessError, OSError):
            unavailable.append(key)
            return ""

    for key, command, pattern in (
        ("model", "getprop ro.product.model", r"RMX3357|RE5469"),
        ("build", "getprop ro.build.display.id", r"RMX3357_[0-9.]+\([A-Z]{2}\d{2}\)"),
        ("android", "getprop ro.build.version.release", r"\d{1,2}(?:\.\d)?"),
        ("patch", "getprop ro.build.version.security_patch", r"\d{4}-\d{2}-\d{2}"),
        ("selinux", "getenforce", r"Enforcing|Permissive|Disabled"),
        ("boot_completed", "getprop sys.boot_completed", "[01]"),
        ("lhdc", "getprop persist.bluetooth.a2dp.lhdc", "true|false|0|1"),
        (
            "lhdc_codec",
            "getprop persist.bluetooth.lhdc_codec.enabled",
            "true|false|0|1",
        ),
        (
            "offload_disabled",
            "getprop persist.bluetooth.a2dp_offload.disabled",
            "true|false|0|1",
        ),
    ):
        value = read(key, *command.split())
        report[key] = value if re.fullmatch(pattern, value) else None
    kernel = read("kernel", "uname", "-r")
    if match := re.match(r"\d{1,3}\.\d{1,3}\.\d{1,4}", kernel):
        report["kernel_base"] = match[0]
    uptime = read("uptime", "cat", "/proc/uptime")
    if match := re.match(r"(\d{1,10})\.\d+ ", uptime):
        report["uptime_seconds"] = int(match[1])
    taint = read("taint", "cat", "/proc/sys/kernel/tainted")
    if re.fullmatch(r"[0-9]{1,10}", taint):
        report["kernel_taint_mask"] = int(taint)
    memory = read("memory", "cat", "/proc/meminfo")
    report["memory_kib"] = {
        key: int(value)
        for key, value in re.findall(
            r"^(MemTotal|MemAvailable|SwapTotal|SwapFree): +(\d{1,10}) kB$",
            memory,
            re.MULTILINE,
        )
    }
    modules = read("modules", "cat", "/proc/modules")
    report["loaded_kernel_module_count"] = (
        len(modules.splitlines()) if modules else None
    )
    report["bluetooth"] = bluetooth(read("bluetooth", "dumpsys", "bluetooth_manager"))
    log = read("logcat", "logcat", "-d", "-t", "5000", "-v", "brief")
    report["recent_matches"] = counters(log) if log else None
    report["unavailable"] = unavailable
    if adb("get-state") != "device" or not kernel:
        raise ValueError("Device disconnected")
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="New ZIP path")
    args = parser.parse_args()
    stamp = datetime.now(UTC).strftime("%Y%m%d-%H%M%S")
    dest = args.output or Path(f"RMX3357-report-{stamp}.zip")
    try:
        data = collect()
    except (OSError, ValueError, subprocess.SubprocessError):
        print(
            "Check adb, USB debugging and authorization. Connect one device or set ANDROID_SERIAL.",
            file=sys.stderr,
        )
        return 1
    try:
        with zipfile.ZipFile(dest, "x", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("report.json", json.dumps(data, indent=2) + "\n")
    except OSError:
        print(
            "Cannot create ZIP. Choose a new writable path with --output.",
            file=sys.stderr,
        )
        return 1
    print(
        f"Saved {dest.name}. Review report.json before sharing. Nothing was uploaded."
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
