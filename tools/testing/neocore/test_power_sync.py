# SPDX-License-Identifier: GPL-2.0
"""Exercise the companion's GED boot order on temporary files, never a device."""

import fcntl
import itertools
import re
import subprocess
import tempfile
import unittest
from contextlib import ExitStack
from pathlib import Path

MODULE = Path(__file__).resolve().parents[3] / "userspace/module"
HAL = "/sys/kernel/ged/hal/dvfs_margin_value"
GPU = "/sys/module/ged/parameters/gx_fb_dvfs_margin"

MOCK = """
MODDIR=. PROFILE_NODE=profile GED_HAL_MARGIN_NODE=hal GPU_MARGIN_NODE=gpu
STATE_FILE=state DEFER_FLAG=deferred
getprop() { echo 1; }
sleep() { echo "$1" >> delays; }
pgrep() { [ "$MODE" = running ] || [ "$MODE" = stale ]; }
log() { :; }
sync_bt_affinity() { :; }
command() {
    case "$2" in
        flock) [ "$MODE" != no-flock ] && [ "$MODE" != running ] ;;
        inotifyd) [ "$MODE" = listener ] ;;
    esac
}
settings() {
    case "$3" in
        gt_mode_state_setting) echo "$GT" ;;
        super_powersave_mode_state) echo "$SUPER" ;;
        low_power) echo "$ECO" ;;
    esac
}
launch() {
    echo "$*" >> launches
    if [ "$MODE" = failed ]; then return 1; fi
    if [ "$WHEN" = now ]; then worker "$@"; fi
}
"""


def fixture():
    service = (MODULE / "service.sh").read_text()
    sync = (MODULE / "power_sync.sh").read_text()
    # Only the boot wait, write_node, profile launch and GED defaults.
    # An out-of-block launch runs independently of the boot service.
    wait = 'while [ "$(getprop sys.boot_completed)"'
    early = service[service.index(wait) : service.index("# Telemetry and logging")]
    later = service.split("write_node /sys/module/ged/parameters/boost_amp 1\n")[1]
    launch = service.split("\n) &\n")[1]
    boot = launch + "\n" + early + "\n" + later.split("# Storage and VM")[0]
    boot = boot.replace(HAL, "hal").replace(GPU, "gpu")
    boot = boot.replace('nohup /system/bin/sh "$MODDIR/power_sync.sh"', "launch")
    # Select the ordering without scheduling a real background service.
    boot = re.sub(r" < /dev/null &\s*$", "", boot, flags=re.MULTILINE)
    boot = boot.replace(") >/dev/null 2>&1 &", ")")
    functions = sync[sync.index("save_state() {") : sync.index("sync_bt_affinity() {")]
    once = sync[sync.index(wait) : sync.index("# Watch system settings")]
    result = MOCK + functions + "\nworker() (\n" + once + "\n)\n" + boot
    return result.replace("/proc/uptime", "uptime")


class PowerSync(unittest.TestCase):
    def simulate(self, flags=(0, 0, 1), when="now", mode="normal"):
        script = fixture()
        self.assertNotRegex(
            script.replace("/dev/null", ""), r"/(sys|proc|dev|data|system)/"
        )
        with tempfile.TemporaryDirectory() as tmp, ExitStack() as stack:
            root = Path(tmp)
            for name, val in zip(("profile", "hal", "gpu"), (2, 10, 100)):
                (root / name).write_text(f"{val}\n")
            (root / "uptime").write_text("10.00 0.00\n")
            if mode != "missing":
                (root / "power_sync.sh").touch()
            if mode == "no-profile":
                script = script.replace(
                    "PROFILE_NODE=profile ", "PROFILE_NODE=unavailable "
                )
            if mode == "restart":
                (root / "state").write_text("1 90\n")
            if mode in ("running", "restart", "contended"):
                (root / "profile").write_text("1\n")
            script += """
if [ "$WHEN" = later ] && [ -f launches ]; then worker "$(cat launches)"; fi
if [ "$MODE" = normal ] || [ "$MODE" = listener ]; then
    [ -f state ] || exit 1
    echo "11.00 0.00" > uptime
    sync_profile
fi
if [ "$MODE" = change ]; then
    echo "11.00 0.00" > uptime
    ECO=0 GT=1
    sync_profile
    [ "$(cat profile hal gpu | xargs)" = "3 15 150" ] || exit 1
    echo "12.00 0.00" > uptime
    GT=0 SUPER=1
    sync_profile
fi
:
"""
            env = dict(zip(("GT", "SUPER", "ECO"), map(str, flags)))
            env.update(PATH="/usr/bin:/bin", MODE=mode, WHEN=when)
            if mode == "contended":
                owner = stack.enter_context((root / "power_sync.sh").open())
                fcntl.flock(owner, fcntl.LOCK_EX | fcntl.LOCK_NB)
            subprocess.run(
                ["/bin/sh", "-c", script], cwd=root, env=env, check=True, timeout=3
            )
            launches = root / "launches"
            count = len(launches.read_text().splitlines()) if launches.exists() else 0
            self.assertEqual(
                count, int(mode not in ("running", "missing", "contended"))
            )
            state = tuple(
                int((root / n).read_text()) for n in ("profile", "hal", "gpu")
            )
            return state, (root / "delays").read_text().splitlines()

    def test_orders_and_profile_priority(self):
        for flags in itertools.product((0, 1), repeat=3):
            gt, super_save, eco = flags
            profile = 3 if gt else 0 if super_save else 1 if eco else 2
            margin = 10 if profile < 2 else 15
            for when, mode in itertools.product(
                ("now", "later"), ("normal", "listener")
            ):
                with self.subTest(flags=flags, when=when, mode=mode):
                    state, _ = self.simulate(flags, when, mode)
                    self.assertEqual(state, (profile, margin, margin * 10))

    def test_profile_changes(self):
        self.assertEqual(self.simulate(mode="change")[0], (0, 10, 100))

    def test_wait_once(self):
        self.assertEqual(self.simulate()[1], ["5"])

    def test_same_profile_after_one_shot_restart(self):
        self.assertEqual(self.simulate(mode="restart")[0], (1, 10, 100))

    def test_fallback(self):
        for mode in ("missing", "no-profile", "failed"):
            with self.subTest(mode=mode):
                self.assertEqual(self.simulate(mode=mode)[0], (2, 15, 150))

    def test_busy_lock_even_if_pgrep_missed(self):
        self.assertEqual(self.simulate(mode="contended")[0], (1, 10, 100))

    def test_missing_flock(self):
        self.assertEqual(self.simulate(mode="no-flock")[0], (1, 10, 100))

    def test_stale_process_name_after_crash(self):
        self.assertEqual(self.simulate(mode="stale")[0], (1, 10, 100))

    def test_late_events_after_owner_exit(self):
        source = (MODULE / "power_sync.sh").read_text()
        start = source.index("    owner_pid=$$")
        reader = source[start : source.index("    read -r end_s", start)]
        defer = source[
            source.index("                sleep 1\n") : source.index(
                "            ) </dev/null"
            )
        ]
        # Deliver an old notification and a delayed task after the owner dies.
        script = (
            """
DEFER_FLAG=flag
kill() { [ "$1" = -0 ] && [ "$2" = "$$" ] && [ "$LIVE" = yes ]; }
inotifyd() { echo "event dir settings_global.xml"; }
sleep() { :; }
sync_profile() { echo event; }
"""
            + reader
            + "\n(\n"
            + defer
            + "\n)\n"
        )
        self.assertNotRegex(
            script.replace("/dev/null", ""), r"/(sys|proc|dev|data|system)/"
        )
        for live, count in (("yes", 2), ("no", 0)):
            with self.subTest(live=live), tempfile.TemporaryDirectory() as tmp:
                flag = Path(tmp, "flag")
                flag.touch()
                result = subprocess.run(
                    ["/bin/sh", "-c", script],
                    cwd=tmp,
                    check=True,
                    timeout=3,
                    env={"PATH": "/usr/bin:/bin", "LIVE": live},
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(result.stdout.splitlines(), ["event"] * count)
                self.assertEqual(flag.exists(), live == "no")

    def test_running_owner(self):
        self.assertEqual(self.simulate(mode="running")[0], (1, 10, 100))


if __name__ == "__main__":
    unittest.main()
