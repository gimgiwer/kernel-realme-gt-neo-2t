#!/system/bin/sh
# Boot service for RMX3357 (MT6893); runs post-/data-decrypt

case "$0" in
    /*) MODDIR="${0%/*}" ;;
    *)  MODDIR="/data/adb/modules/rmx3357_neocore_companion" ;;
esac

# F.20 init already applies the boot settings and starts the Rust daemon.
if [ -x /system_ext/bin/neocore-power-sync ] &&
    grep -q '^service neocore_power_sync ' /system_ext/etc/init/init.rmx3357_defaults.rc 2>/dev/null; then
    exit 0
fi

# Main system tuning and debloat (runs after boot completed)
(
    while [ "$(getprop sys.boot_completed)" != "1" ]; do
        sleep 2
    done
    sleep 5

    write_node() {
        [ -w "$1" ] && echo "$2" > "$1" 2>/dev/null
    }

    # Seed the fallback before starting the profile owner, never after it.
    (
        # The worker inherits fd 0. No PID file; release on last close.
        # Only fall back to pgrep where the Toybox flock applet is absent.
        if [ -r "$MODDIR/power_sync.sh" ] && command -v flock >/dev/null 2>&1; then
            exec < "$MODDIR/power_sync.sh"
            flock -n 0 || exit 0
        elif pgrep -f "$MODDIR/power_sync.sh" >/dev/null 2>&1; then
            exit 0
        fi
        # Android init can switch profiles without taking the companion lock.
        seed_ged_margin() {
            profile_node=/proc/sys/kernel/sched_power_profile
            if [ -e "$profile_node" ]; then
                active_profile=$(cat "$profile_node" 2>/dev/null) || return 1
                case "$active_profile" in
                    2 | 3) ;;
                    *) return 0 ;;
                esac
            fi
            write_node "$1" "$2"
        }
        seed_ged_margin /sys/kernel/ged/hal/dvfs_margin_value 15
        seed_ged_margin /sys/module/ged/parameters/gx_fb_dvfs_margin 150
        if [ -f "$MODDIR/power_sync.sh" ]; then
            nohup /system/bin/sh "$MODDIR/power_sync.sh" --boot-ready
        fi
    ) >/dev/null 2>&1 &

    # Telemetry and logging
    setprop persist.sys.hans.enable false
    setprop sys.hans.enable false

    # Stop MediaTek debug & baseband loggers
    for svc in emdlogger connsyslogger mobile_log_d bt_dump wifi_dump lbs_dbg netdiag; do
        stop "$svc" 2>/dev/null
    done

    # Stop ColorOS telemetry & crash aggregators (oiface kept for GPU DVFS & touch-boost)
    for svc in common_dcs criticallog phoenix_log_manager; do
        stop "$svc" 2>/dev/null
    done

    write_node /proc/perfmgr/boost_ctrl/eas_ctrl/sched_boost 0

    # App Freeze opens pinned BPF maps from system_server on this kernel.
    # Changing unprivileged_bpf_disabled blocks that access.
    write_node /proc/sys/fs/protected_symlinks 1
    write_node /proc/sys/fs/protected_hardlinks 1
    write_node /proc/sys/fs/protected_fifos 2
    write_node /proc/sys/fs/protected_regular 2

    # Cpusets
    write_node /dev/cpuset/restricted/cpus 0-3
    write_node /dev/cpuset/foreground/cpus 0-7

    # BT & HAL affinity via shared helper
    if [ -f "$MODDIR/power_sync.sh" ]; then
        /system/bin/sh "$MODDIR/power_sync.sh" --sync-bt
    fi

    write_node /proc/sys/kernel/sched_migration_cost_ns 200000
    write_node /proc/sys/kernel/timer_migration 1
    write_node /sys/module/ged/parameters/gx_force_cpu_boost 0
    write_node /sys/module/ged/parameters/boost_amp 1

    # Storage and VM
    for dev in /sys/block/sd*; do
        if [ -d "$dev/queue" ]; then
            write_node "$dev/queue/nr_requests" 256
            write_node "$dev/queue/read_ahead_kb" 256
            write_node "$dev/queue/rq_affinity" 1
            write_node "$dev/queue/nomerges" 0
            write_node "$dev/queue/add_random" 0
        fi
    done

    write_node /proc/sys/vm/swappiness 100
    write_node /proc/sys/vm/watermark_scale_factor 150
    write_node /proc/sys/vm/vfs_cache_pressure 100

    # TCP tuning
    write_node /proc/sys/net/ipv4/tcp_congestion_control cubic
    write_node /proc/sys/net/ipv4/tcp_ecn 2
    write_node /proc/sys/net/ipv4/tcp_slow_start_after_idle 0
    write_node /proc/sys/net/ipv4/tcp_autocorking 0
    write_node /proc/sys/net/ipv4/tcp_fastopen 3

    write_node /proc/net/wlan/dbgLevel "0xff:0x00"
    if chown root:system /proc/config.gz; then
        chmod 0440 /proc/config.gz 2>/dev/null || true
    fi
    setprop persist.vendor.aee.log.status 0
    stop aee_aed 2>/dev/null || true
    stop aee_aed64 2>/dev/null || true
    stop aee_aedv 2>/dev/null || true
    stop aee_aedv64 2>/dev/null || true
) &
