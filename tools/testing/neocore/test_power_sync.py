# SPDX-License-Identifier: GPL-2.0
"""Exercise the companion's GED boot order on temporary files, never a device."""

import fcntl
import itertools
import os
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
    if [ "$3" = "$FAIL" ]; then echo 0; return 1; fi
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
    end = ") >/dev/null 2>&1 &"
    early = service[service.index(wait) : service.index(end) + len(end)]
    later = service.split("write_node /sys/module/ged/parameters/boost_amp 1\n")[1]
    launch = service.split("\n) &\n")[1]
    boot = launch + "\n" + early + "\n" + later.split("# Storage and VM")[0]
    boot = boot.replace(HAL, "hal").replace(GPU, "gpu")
    boot = boot.replace("/proc/sys/kernel/sched_power_profile", "profile")
    boot = boot.replace('nohup /system/bin/sh "$MODDIR/power_sync.sh"', "launch")
    # Select the ordering without scheduling a real background service.
    boot = re.sub(r" < /dev/null &\s*$", "", boot, flags=re.MULTILINE)
    boot = boot.replace(end, ")")
    functions = sync[sync.index("save_state() {") : sync.index("sync_bt_affinity() {")]
    once = sync[sync.index(wait) : sync.index("# Watch system settings")]
    result = MOCK + functions + "\nworker() (\n" + once + "\n)\n" + boot
    return result.replace("/proc/uptime", "uptime")


class ProfileEvents(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.nodes = [self.root / name for name in ("profile", "hal", "gpu")]
        self.set_nodes(2, 15, 150)
        self.time = 10

    def set_nodes(self, *values):
        for node, value in zip(self.nodes, values):
            node.write_text(f"{value}\n")

    def event(self, gt="0", super_save="0", eco="1", fail="", drop=""):
        script = fixture().split("\nworker() (", 1)[0]
        if drop == "restart":
            # The blocked reader outlives its owner. A new worker has selected GT.
            script += r"""
kill() { [ ! -f restarted ]; }
settings() {
    case "$3" in
        low_power)
            echo 3 > profile
            echo 15 > hal
            echo 150 > gpu
            echo "3 $_last_sync_ts" > state
            : > restarted
            echo 1 ;;
        *) echo 0 ;;
    esac
}
"""
        elif drop:
            # Simulate failed stores and an overlapping HAL write.
            script += """
unset -f command
echo() {
    case "$DROP:$1" in
        hal:10) command echo attempt >> stores; command echo 15 ;;
        peer:100) command echo 15 > hal; command echo "$@" ;;
        owner:10) command echo "$@"; command echo 3 > profile ;;
        *) command echo "$@" ;;
    esac
}
printf() {
    case "$DROP:$2" in
        hal:10) echo attempt >> stores; echo 15 ;;
        profile:1) echo attempt >> stores; echo 2; return 1 ;;
        peer:100) echo 15 > hal; command printf "$@" ;;
        owner:10) command printf "$@"; echo 3 > profile ;;
        *) command printf "$@" ;;
    esac
}
"""
        script += "\nsync_profile\n"
        self.assertNotRegex(
            script.replace("/dev/null", ""), r"/(sys|proc|dev|data|system)/"
        )
        self.time += 1
        (self.root / "uptime").write_text(f"{self.time}.00 0.00\n")
        result = subprocess.run(
            ["/bin/sh", "-c", script],
            env={
                "PATH": "/usr/bin:/bin",
                "GT": gt,
                "SUPER": super_save,
                "ECO": eco,
                "FAIL": fail,
                "DROP": drop,
            },
            cwd=self.root,
            timeout=3,
            check=False,
        )
        self.assertIn(result.returncode, (0, 1))
        status, timestamp = (self.root / "state").read_text().split()
        self.assertEqual(int(timestamp), self.time * 10)
        return status

    def values(self):
        return tuple(int(node.read_text()) for node in self.nodes)

    def test_owner_exits_during_settings_read(self):
        self.assertEqual(self.event(drop="restart"), "3")
        self.assertEqual(self.values(), (3, 15, 150))

    def test_partial_ged_write_recovers_on_next_event(self):
        for node in self.nodes[1:]:
            with self.subTest(node=node.name):
                self.event(eco="0")
                saved = node.rename(self.root / "offline")
                try:
                    self.assertNotEqual(self.event(), "1")
                    self.assertEqual(self.nodes[0].read_text(), "1\n")
                finally:
                    saved.rename(node)
                self.assertEqual(self.event(), "1")
                self.assertEqual(self.values(), (1, 10, 100))

    def test_silent_store_failure_does_not_repeat(self):
        for _ in range(3):
            self.assertNotEqual(self.event(drop="hal"), "1")
            self.assertEqual(self.nodes[1].read_text(), "15\n")
        self.assertEqual((self.root / "stores").read_text(), "attempt\n")

    def test_peer_changed_during_second_write(self):
        self.assertNotEqual(self.event(drop="peer"), "1")
        self.assertEqual(self.values(), (1, 15, 100))
        self.assertNotEqual(self.event(), "1")
        self.assertEqual(self.values(), (1, 15, 100))

    def test_new_owner_between_margin_writes(self):
        self.assertNotEqual(self.event(drop="owner"), "1")
        self.assertEqual(self.values(), (3, 10, 150))
        self.assertNotEqual(self.event(), "1")
        self.assertEqual(self.values(), (3, 10, 150))

    def test_rejected_profile_does_not_repeat(self):
        for _ in range(3):
            self.assertNotEqual(self.event(drop="profile"), "1")
            self.assertEqual(self.values(), (2, 15, 150))
        self.assertEqual((self.root / "stores").read_text(), "attempt\n")

    def test_pending_retry_leaves_changed_peer_alone(self):
        saved = self.nodes[2].rename(self.root / "offline")
        self.assertNotEqual(self.event(), "1")
        saved.rename(self.nodes[2])
        self.nodes[1].write_text("15\n")
        for _ in range(2):
            self.assertNotEqual(self.event(), "1")
            self.assertEqual(self.values(), (1, 15, 150))

    def test_settings_failure_keeps_previous_profile(self):
        self.assertEqual(self.event(), "1")
        for key in ("gt_mode_state_setting", "super_powersave_mode_state", "low_power"):
            with self.subTest(key=key):
                self.assertEqual(self.event(eco="0", fail=key), "1")
                self.assertEqual(self.values(), (1, 10, 100))

    def test_missing_optional_setting_is_not_an_error(self):
        self.assertEqual(self.event(gt="null", super_save="null"), "1")
        self.assertEqual(self.values(), (1, 10, 100))

    def test_other_writer_gets_no_repeated_writeback(self):
        self.assertEqual(self.event(), "1")
        self.set_nodes(2, 15, 150)
        for node in self.nodes:
            os.utime(node, (1, 1))
        for _ in range(3):
            self.assertNotEqual(self.event(), "1")
            self.assertEqual(self.values(), (2, 15, 150))
            self.assertEqual([node.stat().st_mtime for node in self.nodes], [1, 1, 1])
        self.assertEqual(self.event(gt="1"), "3")
        self.assertEqual(self.values(), (3, 15, 150))


class PowerSync(unittest.TestCase):
    def test_embedded_service_owns_profiles_and_boot_tuning(self):
        service = (MODULE / "service.sh").read_text().split("# Main system tuning")[0]
        sync = (MODULE / "power_sync.sh").read_text().split("PROFILE_NODE=")[0]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "system_ext"
            binary = root / "bin/neocore-power-sync"
            binary.parent.mkdir(parents=True)
            binary.write_text('#!/bin/sh\necho "rust $*"\n')
            binary.chmod(0o700)
            rc = root / "etc/init/init.rmx3357_defaults.rc"
            rc.parent.mkdir(parents=True)
            rc.write_text("service neocore_power_sync /system_ext/bin/neocore-power-sync --boot-ready\n")

            def start(script, *args):
                code = script.replace("/system_ext/", "./system_ext/") + "\necho legacy"
                return subprocess.check_output(
                    ["/bin/sh", "-c", code, "test", *args], cwd=tmp, text=True
                ).strip()

            self.assertEqual(start(service), "")
            self.assertEqual(start(sync, "--sync-bt"), "rust --sync-bt")
            self.assertEqual(start(sync, "--boot-ready"), "")
            binary.unlink()
            self.assertEqual(start(service), "legacy")
            self.assertEqual(start(sync), "legacy")

    def simulate(self, flags=(0, 0, 1), when="now", mode="normal", boot_profile=2):
        script = fixture()
        self.assertNotRegex(
            script.replace("/dev/null", ""), r"/(sys|proc|dev|data|system)/"
        )
        with tempfile.TemporaryDirectory() as tmp, ExitStack() as stack:
            root = Path(tmp)
            for name, val in zip(("profile", "hal", "gpu"), (boot_profile, 10, 100)):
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
            if mode == "handover":
                # A separate owner selects Eco after the first default store.
                script = """
echo() {
    printf '%s\\n' "$*"
    if [ "$1" = 15 ]; then
        printf '1\\n' > profile
        printf '10\\n' > hal
    fi
}
""" + script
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
            if mode in ("settings-error", "handover"):
                env["FAIL"] = "gt_mode_state_setting"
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

    def test_fallback_keeps_existing_power_saver(self):
        for profile in (0, 1):
            for mode in ("missing", "failed", "settings-error"):
                with self.subTest(profile=profile, mode=mode):
                    state, _ = self.simulate(mode=mode, boot_profile=profile)
                    self.assertEqual(state, (profile, 10, 100))

    def test_boot_fallback_reads_the_real_profile_path_in_the_fixture(self):
        script = fixture()
        self.assertNotRegex(
            script.replace("/dev/null", ""), r"/(sys|proc|dev|data|system)/"
        )
        for raw in (None, b"0\n", b"1\n", b"2\n", b"3\n", b"4\n", b"", b"bad\n"):
            with self.subTest(raw=raw), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                profile = root / "profile"
                if raw is not None:
                    profile.write_bytes(raw)
                (root / "hal").write_text("11\n")
                (root / "gpu").write_text("110\n")
                subprocess.run(
                    ["/bin/sh", "-c", script],
                    cwd=tmp,
                    env={"PATH": "/usr/bin:/bin", "MODE": "missing"},
                    check=True,
                    timeout=3,
                )
                self.assertEqual(profile.read_bytes() if profile.exists() else None, raw)
                expected = (15, 150) if raw in (None, b"2\n", b"3\n") else (11, 110)
                self.assertEqual(
                    tuple(int((root / n).read_text()) for n in ("hal", "gpu")), expected
                )

    def test_fallback_rechecks_owner_before_second_default(self):
        state, _ = self.simulate(mode="handover")
        self.assertEqual(state, (1, 10, 100))

    def test_boot_saver_does_not_block_a_real_gt_request(self):
        state, _ = self.simulate(flags=(1, 0, 0), boot_profile=1)
        self.assertEqual(state, (3, 15, 150))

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
