#!/system/bin/sh
# Sync ColorOS power tiles to kernel sched_power_profile via inotifyd.
# Profiles mapping for /proc/sys/kernel/sched_power_profile:
#   GT Mode tile         (gt_mode_state_setting=1)      -> 3 (GT Mode)
#   Super Power Saving   (super_powersave_mode_state=1) -> 0 (Super Power Saving)
#   Power Saving         (global low_power=1)           -> 1 (Power Saving)
#   Normal daily state                                  -> 2 (Balanced)

if [ -x /system_ext/bin/neocore-power-sync ]; then
    if [ "${1:-}" != "--sync-bt" ] &&
        grep -q '^service neocore_power_sync ' /system_ext/etc/init/init.rmx3357_defaults.rc 2>/dev/null; then
        exit 0
    fi
    exec /system_ext/bin/neocore-power-sync "$@"
fi

PROFILE_NODE="/proc/sys/kernel/sched_power_profile"
GED_HAL_MARGIN_NODE="/sys/kernel/ged/hal/dvfs_margin_value"
GPU_MARGIN_NODE="/sys/module/ged/parameters/gx_fb_dvfs_margin"
TARGET_DIR="/data/system/users/0"
BT_STATE_DIR="/data/misc/bluetooth"
STATE_FILE="/dev/.power_sync_last"
DEFER_FLAG="/dev/.power_sync_deferred"

save_state() {
    _tmp=$(mktemp "${STATE_FILE}.tmp.XXXXXX" 2>/dev/null) || _tmp="${STATE_FILE}.tmp.$$"
    if ! { printf '%s %s\n' "$last_profile" "$_last_sync_ts" > "$_tmp" 2>/dev/null &&
           mv -f "$_tmp" "$STATE_FILE" 2>/dev/null; }; then
        rm -f "$_tmp" 2>/dev/null
    fi
}

read_flag() {
    _flag=$(settings get "$1" "$2" 2>/dev/null) || return 1
    case "$_flag" in
        0|1) ;;
        null) _flag=0 ;;
        *) return 1 ;;
    esac
}

node_is() {
    [ -r "$1" ] && _value=$(cat "$1" 2>/dev/null) && [ "$_value" = "$2" ]
}

set_margin() {
    node_is "$1" "$2" && return 0
    if [ ! -e "$1" ]; then
        _missing="$_missing$3"
        return 0
    fi
    # init can change the profile between the two independent stores.
    [ -w "$1" ] && node_is "$PROFILE_NODE" "$target_profile" || return 1
    # A GED store can return success without changing the value.
    { printf '%s\n' "$2" > "$1"; } 2>/dev/null && node_is "$1" "$2"
}

sync_margins() {
    # Check the other node before retrying a partial update.
    case "$_nodes" in
        hal) node_is "$GPU_MARGIN_NODE" "$fb_margin" &&
             set_margin "$GED_HAL_MARGIN_NODE" "$margin" hal ;;
        gpu) node_is "$GED_HAL_MARGIN_NODE" "$margin" &&
             set_margin "$GPU_MARGIN_NODE" "$fb_margin" gpu ;;
        halgpu) set_margin "$GED_HAL_MARGIN_NODE" "$margin" hal &&
                set_margin "$GPU_MARGIN_NODE" "$fb_margin" gpu ;;
    esac
}

sync_profile() {
    if [ -r "$STATE_FILE" ]; then
        read -r last_profile _last_sync_ts < "$STATE_FILE" 2>/dev/null
    fi
    [ -n "$last_profile" ] || last_profile=-1
    [ -n "$_last_sync_ts" ] || _last_sync_ts=0

    read -r _up _ < /proc/uptime 2>/dev/null
    _sec="${_up%%.*}"
    _frac="${_up#*.}"
    _dec="${_frac%"${_frac#?}"}"
    _ts="$(( ${_sec:-0} * 10 + ${_dec:-0} ))"

    if [ "$(( _ts - _last_sync_ts ))" -lt 3 ]; then
        if [ ! -f "$DEFER_FLAG" ]; then
            : > "$DEFER_FLAG" 2>/dev/null
            (
                sleep 1
                # A replacement owner may already have scheduled its own sync.
                kill -0 "$$" 2>/dev/null || exit 0
                rm -f "$DEFER_FLAG" 2>/dev/null
                sync_profile
            ) </dev/null >/dev/null 2>&1 &
        fi
        return 0
    fi
    _last_sync_ts=$_ts
    save_state

    read_flag system gt_mode_state_setting || return 1
    if [ "$_flag" = "1" ]; then
        target_profile=3
        profile_name="GT Mode"
    else
        read_flag system super_powersave_mode_state || return 1
        if [ "$_flag" = "1" ]; then
            target_profile=0
            profile_name="Super Power Saving"
        else
            read_flag global low_power || return 1
            if [ "$_flag" = "1" ]; then
                target_profile=1
                profile_name="Power Saving"
            else
                target_profile=2
                profile_name="Balanced"
            fi
        fi
    fi

    # A settings read can outlive the watcher owner and its lock.
    kill -0 "$$" 2>/dev/null || return 1

    case "$target_profile" in
        0|1) margin=10 ;;
        *) margin=15 ;;
    esac
    fb_margin=$((margin * 10))

    # Retry only nodes that were missing, and only on a new settings event.
    # A rejected write or a later change by another owner waits for a new profile.
    case "$last_profile" in
        "$target_profile"|held:"$target_profile") _nodes= ;;
        pending:"$target_profile":*) _nodes=${last_profile##*:} ;;
        *)
            if ! { printf '%s\n' "$target_profile" > "$PROFILE_NODE"; } 2>/dev/null; then
                last_profile="held:$target_profile"
                save_state
                log -t power_sync "Could not apply profile $target_profile ($profile_name)"
                return 1
            fi
            _nodes=halgpu
            ;;
    esac

    _missing=
    _next="held:$target_profile"
    if node_is "$PROFILE_NODE" "$target_profile" && sync_margins &&
       node_is "$PROFILE_NODE" "$target_profile"; then
        if [ -n "$_missing" ]; then
            _next="pending:$target_profile:$_missing"
        elif node_is "$GED_HAL_MARGIN_NODE" "$margin" &&
             node_is "$GPU_MARGIN_NODE" "$fb_margin"; then
            _next=$target_profile
        fi
    fi
    if [ "$last_profile" != "$_next" ]; then
        last_profile=$_next
        save_state
        log -t power_sync "Profile $profile_name: $last_profile"
    fi
}

sync_bt_affinity() {
    bt_pid=$(pidof com.android.bluetooth 2>/dev/null)
    if [ -n "$bt_pid" ]; then
        for _pid in $bt_pid; do
            for task in /proc/"$_pid"/task/*; do
                [ -r "$task/comm" ] || continue
                read -r comm < "$task/comm" 2>/dev/null
                case "$comm" in
                    bt_a2dp_source_*|bt_stack_manage*|bta_media_*|BluetoothA2dp*)
                        tid="${task##*/}"
                        [ -w /dev/cpuset/system-background/tasks ] && echo "$tid" > /dev/cpuset/system-background/tasks 2>/dev/null
                        taskset -p 0f "$tid" >/dev/null 2>&1
                        ;;
                esac
            done
        done
    fi

    hal_pid=$(pidof android.hardware.bluetooth@1.1-service-mediatek 2>/dev/null)
    if [ -n "$hal_pid" ]; then
        for _pid in $hal_pid; do
            [ -w /dev/cpuset/system-background/cgroup.procs ] && echo "$_pid" > /dev/cpuset/system-background/cgroup.procs 2>/dev/null
            for task in /proc/"$_pid"/task/*; do
                [ -d "$task" ] || continue
                tid="${task##*/}"
                taskset -p 0f "$tid" >/dev/null 2>&1
            done
        done
    fi

    # Resolve BT/BTIF IRQ numbers dynamically from /proc/interrupts
    if [ -r /proc/interrupts ]; then
        while IFS= read -r line; do
            case "$line" in
                *:*)
                    irq="${line%%:*}"
                    irq="${irq##* }"
                    case "$irq" in
                        ""|*[!0-9]*) continue ;;
                    esac
                    ;;
                *) continue ;;
            esac
            mask=""
            case "$line" in
                *"mtk btif tx dma irq"*) mask="01" ;; # Core 0
                *"mtk btif rx dma irq"*) mask="02" ;; # Core 1
                *"BTIF_WAKEUP_IRQ"*)     mask="04" ;; # Core 2
                *"mtk btif irq"*)        mask="08" ;; # Core 3
                *"BTCVSD_ISR_Handle"*)   mask="08" ;; # Core 3
            esac
            if [ -n "$mask" ] && [ -w "/proc/irq/$irq/smp_affinity" ]; then
                echo "$mask" > "/proc/irq/$irq/smp_affinity" 2>/dev/null
            fi
        done < /proc/interrupts
    fi

    for b in android.hardware.health@2.1-service android.hardware.power.stats-impl.oplus android.hardware.thermal@2.0-service.mtk; do
        spid=$(pidof "$b" 2>/dev/null)
        if [ -n "$spid" ]; then
            for _pid in $spid; do
                [ -w /dev/cpuset/system-background/cgroup.procs ] && echo "$_pid" > /dev/cpuset/system-background/cgroup.procs 2>/dev/null
                for task in /proc/"$_pid"/task/*; do
                    [ -d "$task" ] || continue
                    tid="${task##*/}"
                    taskset -p 0f "$tid" >/dev/null 2>&1
                done
            done
        fi
    done

    ril_pid=$(pidof mtkfusionrild 2>/dev/null)
    if [ -n "$ril_pid" ]; then
        for _pid in $ril_pid; do
            [ -w /dev/cpuset/system-background/cgroup.procs ] && echo "$_pid" > /dev/cpuset/system-background/cgroup.procs 2>/dev/null
        done
    fi
}

if [ "${1:-}" = "--sync-bt" ]; then
    sync_bt_affinity
    exit 0
fi

# Direct starts share the same lock as service.sh. A boot launch inherits it.
if [ "${1:-}" != "--boot-ready" ] && command -v flock >/dev/null 2>&1; then
    exec < "$0"
    flock -n 0 || exit 0
fi

# Wait for Android framework to fully boot
while [ "$(getprop sys.boot_completed)" != "1" ]; do
    sleep 3
done
# service.sh has already observed the post-boot delay.
[ "${1:-}" = "--boot-ready" ] || sleep 5

if [ ! -w "$PROFILE_NODE" ]; then
    log -t power_sync "Kernel does not expose $PROFILE_NODE, exiting"
    exit 0
fi

# A one-shot restart must not inherit a previously applied profile.
rm -f "$STATE_FILE" "${STATE_FILE}".tmp* "$DEFER_FLAG" 2>/dev/null

if ! command -v inotifyd >/dev/null 2>&1; then
    log -t power_sync "inotifyd binary missing, running one-shot sync only"
    sync_profile
    sync_bt_affinity
    exit 0
fi

trap 'rm -f "${STATE_FILE}".tmp* 2>/dev/null' EXIT

# Initial synchronization on boot
sync_profile
sync_bt_affinity

# Watch system settings and Bluetooth state updates via inotify
backoff=2
fast_fails=0
while true; do
    set --
    [ -d "$TARGET_DIR" ] && set -- "$@" "$TARGET_DIR:cy"
    [ -d "$BT_STATE_DIR" ] && set -- "$@" "$BT_STATE_DIR:cy"
    if [ "$#" -eq 0 ]; then
        log -t power_sync "No watch directories exist ($TARGET_DIR, $BT_STATE_DIR), exiting"
        exit 1
    fi

    read -r start_s _ < /proc/uptime 2>/dev/null
    start_s="${start_s%%.*}"

    # Do not let the watcher keep the lock after its owner exits.
    owner_pid=$$
    inotifyd - "$@" </dev/null 2>/dev/null | while read -r _event _dir file; do
        # A reader left behind by a killed owner must not apply new events.
        kill -0 "$owner_pid" 2>/dev/null || break
        case "$file" in
            settings_system.xml|settings_global.xml)
                sync_profile
                ;;
            cached_hci*|*bt*|*blue*)
                sync_bt_affinity
                ;;
        esac
    done

    read -r end_s _ < /proc/uptime 2>/dev/null
    end_s="${end_s%%.*}"
    elapsed=$(( ${end_s:-0} - ${start_s:-0} ))
    if [ "$elapsed" -ge 10 ]; then
        backoff=2
        fast_fails=0
    else
        fast_fails=$(( fast_fails + 1 ))
        if [ "$fast_fails" -ge 6 ]; then
            log -t power_sync "inotifyd exited $fast_fails times in <10s, stopping"
            exit 1
        fi
        sleep "$backoff" <&-
        [ "$backoff" -lt 64 ] && backoff=$(( backoff * 2 ))
    fi
done
