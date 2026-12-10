#!/bin/sh
# Batch 4.2: association-gated Alpine SSH trial for Alpine SSH session on Amazon kernel 3.0.35-lab126.
# Separate writable debug image; no stock root/kernel/Upstart edits.
# The installed one-shot Upstart job consumes the marker and owns boot.log.
# On a verified complete cleanup, return stock even if SSH/network startup fails.
# On UNVERIFIED cleanup, exit nonzero: existing Upstart hook blocks stock startup.
# Primary sessions are persistent: the runner re-creates the hook's marker so
# every boot enters Alpine. A failed attempt reboots into Alpine again; the
# third consecutive failure leaves the marker unset and stock Kindle continues.
set -u
SESSION=debug
BB=/bin/busybox
D=/mnt/base-us/pw3os
IMG=$D/alpine-debug.img
R=$D/.pw3os-alpine-live-root
SRC=$D/pw3-debugmount
BIN=/tmp/pw3-debugmount-live
LOCK=/tmp/pw3os-alpine-session.lock
stop_requested=0
LOOPDEV=''
CREATED=0
COPIED=0
ATTACH_UNCERTAIN=0
ASSOCIATED=0
MOUNTED=0
B_DEV=0
B_PTS=0
B_PROC=0
B_SYS=0
B_US=0
FIREWALL_RULE=0
FW_BIN=''
MARK=$D/BOOT_ALPINE_ONCE
FAILS=$D/BOOT_FAILURES
PERSIST=0
ATTEMPT=0
HOME_REQUEST=0
REBOOT=reboot
POWEROFF=poweroff

ensure_no_session() {
    if [ -e "$LOCK" ] || [ -L "$LOCK" ]; then
        echo 'HOLD: ANOTHER_OR_INTERRUPTED_SESSION' >&2
        exit 7
    fi
}
preflight_fail() { ensure_no_session; echo "HOLD: $*" >&2; echo 'RESULT: DEBUG_PREFLIGHT_FAILED_STOCK_CONTINUES'; persist_failed; exit 0; }
trial_fail() { echo "HOLD: $*" >&2; exit 3; }
is_mounted() {
    while read -r dev mp typ opts rest; do
        [ "$mp" = "$1" ] && return 0
    done < /proc/mounts
    return 1
}
loop_is_free() {
    loop_query=$($BB losetup "$1" 2>&1)
    loop_query_rc=$?
    [ "$loop_query_rc" -ne 0 ] || return 1
    case "$loop_query" in *'No such device or address'*) return 0 ;; *) return 1 ;; esac
}
boot_mark() {
    read -r up idle < /proc/uptime && echo "PW3_BOOT_UPTIME=$up $1"
    return 0
}
require_mount_table() {
    [ -r /proc/mounts ] || { echo 'HOLD: MOUNT_TABLE_UNREADABLE' >&2; exit 7; }
    read -r first_mount < /proc/mounts || { echo 'HOLD: MOUNT_TABLE_EMPTY' >&2; exit 7; }
}
rearm() {
    if "$BB" touch "$MARK" && "$BB" sync; then
        echo 'RESULT: BOOT_ALPINE_ONCE_REARMED'
    else
        echo 'PW3_PERSIST: rearm failed; next boot is stock' >&2
    fi
}
write_failures() {
    echo "$1" > "$FAILS.tmp" && "$BB" mv -f "$FAILS.tmp" "$FAILS" && "$BB" sync
}
# BOOT_FAILURES counts consecutive unsuccessful attempts. It is written before
# each attempt, so a crash or power loss also counts. Re-arming happens before
# the attempt for the same reason. A stored 3 means a previous fallback; the
# runner only runs again if someone re-armed by hand, so start afresh.
persist_start() {
    [ "$SESSION" = primary ] || return 0
    if [ -e "$MARK" ] || [ -L "$MARK" ]; then
        # The hook has not consumed the marker before running us; re-arming
        # could be undone by the hook, so keep the one-shot behaviour.
        echo 'PW3_PERSIST=off_marker_not_consumed'
        return 0
    fi
    previous=0
    if [ -e "$FAILS" ]; then read -r previous < "$FAILS" || previous=x; fi
    case "$previous" in
        0|1|2) ATTEMPT=$((previous + 1)) ;;
        3) ATTEMPT=1 ;;
        *) ATTEMPT=3 ;;
    esac
    write_failures "$ATTEMPT" || { echo 'PW3_PERSIST=off_counter_write_failed'; return 0; }
    PERSIST=1
    echo "PW3_BOOT_ATTEMPT=$ATTEMPT"
    [ "$ATTEMPT" -ge 3 ] || rearm
}
persist_succeeded() {
    [ "$PERSIST" -eq 1 ] || return 0
    write_failures 0 || echo 'PW3_PERSIST: failure counter reset failed' >&2
    rearm
}
persist_failed() {
    [ "$PERSIST" -eq 1 ] || return 0
    if [ "$ATTEMPT" -ge 3 ]; then
        echo 'RESULT: THIRD_CONSECUTIVE_FAILURE_STOCK_CONTINUES'
        return 0
    fi
    # A signal usually means the system is shutting down; never turn a
    # shutdown into a reboot. The attempt stays counted for the next boot.
    if [ "$stop_requested" -ne 0 ]; then
        echo 'PW3_PERSIST: interrupted; no reboot'
        return 0
    fi
    echo "RESULT: BOOT_ATTEMPT_${ATTEMPT}_FAILED_REBOOTING"
    "$BB" sync
    # If the reboot never takes effect, stock continues with the marker armed.
    if "$REBOOT"; then "$BB" sleep 120; fi
    echo 'PW3_PERSIST: reboot did not happen; stock continues' >&2
}
# Settings > Restart (11) and Power off (12) act only after verified cleanup,
# so the image is released first. Stock Kindle UI (10) continues to stock.
home_power_action() {
    case "$HOME_REQUEST" in
        11) echo 'RESULT: HOME_RESTART_REBOOTING'; "$BB" sync
            if "$REBOOT"; then "$BB" sleep 120; fi ;;
        12) echo 'RESULT: HOME_POWER_OFF'; "$BB" sync
            if "$POWEROFF"; then "$BB" sleep 120; fi ;;
        *) return 0 ;;
    esac
    echo 'PW3_HOME: restart or power off did not happen; stock continues' >&2
}
# After a verified clean unmount the image is consistent; record its new digest
# so the next boot accepts this state and still rejects any later change.
reseal_image() {
    [ "$SESSION" = primary ] && [ "$MOUNTED" -eq 1 ] || return 0
    boot_mark reseal_start
    sealed=$("$BB" sha256sum "$IMG") || { echo 'PW3_RESEAL: image hash failed' >&2; return 0; }
    if echo "${sealed%% *}  ${IMG##*/}" > "$IMG.sha256.tmp" &&
        "$BB" mv -f "$IMG.sha256.tmp" "$IMG.sha256" && "$BB" sync; then
        echo 'RESULT: IMAGE_RESEALED'
    else
        echo 'PW3_RESEAL: manifest update failed' >&2
    fi
    boot_mark reseal_done
}
cleanup() {
    trial_exit_status=$?
    trap - 0
    trap '' HUP INT TERM
    # Drop the temporary inbound SSH exception before any potentially
    # unsafe mount cleanup. Never silently resume stock with an open rule.
    if [ "$FIREWALL_RULE" -eq 1 ]; then
        "$FW_BIN" -D INPUT -i wlan0 -p tcp --dport 2223 -j ACCEPT || {
            echo 'HOLD: TEMP_SSH_PORT_2223_RULE_REMOVE_FAILED' >&2
            exit 7
        }
        FIREWALL_RULE=0
        echo 'RESULT: TEMP_SSH_PORT_2223_REMOVED'
    fi
    # Stop any remaining Alpine-rooted process (including interactive SSH shells)
    # before unmounting. Inkwell uses the same /proc/<pid>/root technique.
    for process in /proc/[0-9]*; do
        [ -d "$process" ] || continue
        process_root=$($BB readlink "$process/root" 2>/dev/null) || continue
        if [ "$process_root" = "$R" ]; then
            $BB kill -TERM "${process#/proc/}" 2>/dev/null || :
        fi
    done
    "$BB" sleep 1
    for process in /proc/[0-9]*; do
        [ -d "$process" ] || continue
        process_root=$($BB readlink "$process/root" 2>/dev/null) || continue
        if [ "$process_root" = "$R" ]; then
            $BB kill -KILL "${process#/proc/}" 2>/dev/null || :
        fi
    done
    "$BB" sleep 1
    if [ "$B_US" -eq 1 ]; then
        "$BIN" umount "$R/mnt/us" || { echo 'HOLD: USERSTORE_BIND_UNMOUNT_UNSAFE' >&2; exit 7; }
    fi
    if [ "$B_SYS" -eq 1 ]; then
        "$BIN" umount "$R/sys" || { echo 'HOLD: SYS_BIND_UNMOUNT_UNSAFE' >&2; exit 7; }
    fi
    if [ "$B_PROC" -eq 1 ]; then
        "$BIN" umount "$R/proc" || { echo 'HOLD: PROC_BIND_UNMOUNT_UNSAFE' >&2; exit 7; }
    fi
    if [ "$B_PTS" -eq 1 ]; then
        "$BIN" umount "$R/dev/pts" || { echo 'HOLD: PTS_BIND_UNMOUNT_UNSAFE' >&2; exit 7; }
    fi
    if [ "$B_DEV" -eq 1 ]; then
        "$BIN" umount "$R/dev" || { echo 'HOLD: DEV_BIND_UNMOUNT_UNSAFE' >&2; exit 7; }
    fi
    require_mount_table
    # Kernel mount table, not script flags, decides whether stock may resume.
    while read -r dev mp typ opts rest; do
        case "$mp" in "$R/"*) echo "HOLD: CHILD_MOUNT_REMAINS=$mp" >&2; exit 7 ;; esac
    done < /proc/mounts || { echo 'HOLD: MOUNT_TABLE_READ_FAILED' >&2; exit 7; }
    if [ "$MOUNTED" -eq 1 ]; then
        "$BIN" umount "$R" || { echo 'HOLD: DEBUG_EXT3_UNMOUNT_FAILED' >&2; exit 7; }
    fi
    if is_mounted "$R"; then echo 'HOLD: ALPINE_ROOT_STILL_MOUNTED' >&2; exit 7; fi
    if [ "$ATTACH_UNCERTAIN" -eq 1 ]; then
        echo 'HOLD: LOOP_ASSOCIATION_UNCERTAIN' >&2
        exit 8
    fi
    if [ "$ASSOCIATED" -eq 1 ]; then
        "$BB" losetup -d "$LOOPDEV" || { echo 'HOLD: LOOP_DETACH_FAILED' >&2; exit 8; }
    fi
    if [ -n "$LOOPDEV" ]; then
        loop_is_free "$LOOPDEV" || { echo 'HOLD: LOOP_NOT_FREE_AFTER_DETACH' >&2; exit 8; }
    fi
    if [ "$CREATED" -eq 1 ]; then "$BB" rmdir "$R" || { echo 'HOLD: MOUNTPOINT_RMDIR_FAILED' >&2; exit 9; }; fi
    if [ "$COPIED" -eq 1 ]; then "$BB" rm -f "$BIN" || { echo 'HOLD: TEMP_HELPER_REMOVE_FAILED' >&2; exit 9; }; fi
    "$BB" sync
    reseal_image
    "$BB" rmdir "$LOCK" || { echo 'HOLD: SESSION_LOCK_RELEASE_FAILED' >&2; exit 9; }
    echo 'RESULT: DEBUG_EXT3_BIND_AND_LOOP_CLEANLY_RELEASED'
    if [ "$trial_exit_status" -eq 0 ]; then
        echo 'RESULT: ALPINE_SSH_DEBUG_SESSION_PASS_STOCK_CONTINUES'
        persist_succeeded
        home_power_action
    else
        echo "RESULT: ALPINE_SSH_DEBUG_SESSION_ERROR_RC=${trial_exit_status}_SAFE_STOCK_FALLBACK"
        persist_failed
    fi
    # An SSH failure after successful cleanup is NOT a reason to block Amazon.
    exit 0
}

[ "${1:-}" = --run ] || { echo 'Usage: --run' >&2; exit 2; }
ensure_no_session
require_mount_table
while read -r dev mp typ opts rest; do
    case "$mp" in "$R"|"$R/"*) echo 'HOLD: PRIOR_ALPINE_MOUNT_ACTIVE' >&2; exit 7 ;; esac
done < /proc/mounts || exit 7
boot_mark preflight
[ -x "$BB" ] && [ -d "$D" ] || preflight_fail 'BASE_ENV_MISSING'
base_ok=0
while read -r dev mp fs opts rest; do
    if [ "$mp" = /mnt/base-us ]; then
        [ "$dev" = /dev/loop/0 ] && [ "$fs" = vfat ] || preflight_fail 'USERSTORE_NOT_EXPECTED_VFAT_LOOP0'
        base_ok=1
    fi
done < /proc/mounts
[ "$base_ok" -eq 1 ] || preflight_fail 'USERSTORE_MOUNT_ABSENT'
persist_start
[ ! -e "$R" ] && [ ! -L "$R" ] && [ ! -e "$BIN" ] && [ ! -L "$BIN" ] || preflight_fail 'STALE_MOUNT_OR_HELPER'
[ -s "$IMG" ] && [ -s "$D/alpine-debug.img.sha256" ] || preflight_fail 'DEBUG_IMAGE_NOT_STAGED'
[ -s "$SRC" ] && [ -s "$D/DEBUG_MOUNT_BRIDGE.sha256" ] || preflight_fail 'DEBUG_MOUNT_HELPER_NOT_STAGED'
[ "$SESSION" = primary ] || [ -s "$D/wifi.conf" ] || preflight_fail 'WIFI_CONF_MISSING'
read -r expected_image image_filename image_extra < "$D/alpine-debug.img.sha256" || preflight_fail 'IMAGE_HASH_MANIFEST_READ'
[ "$image_filename" = alpine-debug.img ] && [ -z "$image_extra" ] || preflight_fail 'IMAGE_HASH_MANIFEST_FORMAT'
boot_mark hash_image_start
actual=$($BB sha256sum "$IMG") || preflight_fail 'IMAGE_SHA256_FAILED'
[ "${actual%% *}" = "$expected_image" ] || preflight_fail 'IMAGE_SHA256_MISMATCH'
boot_mark hash_image_done
read -r expected_helper helper_filename helper_extra < "$D/DEBUG_MOUNT_BRIDGE.sha256" || preflight_fail 'HELPER_HASH_MANIFEST_READ'
[ "$helper_filename" = pw3-debugmount ] && [ -z "$helper_extra" ] || preflight_fail 'HELPER_HASH_MANIFEST_FORMAT'
actual=$($BB sha256sum "$SRC") || preflight_fail 'HELPER_SHA256_FAILED'
[ "${actual%% *}" = "$expected_helper" ] || preflight_fail 'HELPER_SHA256_MISMATCH'
echo 'RESULT: PINNED_DEBUG_IMAGE_AND_MOUNT_HELPER_HASH_PASS'

# Check attached backings even if a different loop is free. A second writable
# mount of the same file through another loop can corrupt the ext3 filesystem.
for entry in /sys/block/loop*/loop/backing_file; do
    [ -e "$entry" ] || continue
    IFS= read -r backing < "$entry" || preflight_fail 'LOOP_BACKING_UNREADABLE'
    case "$backing" in */"${IMG##*/}") echo 'HOLD: IMAGE_ALREADY_ATTACHED' >&2; exit 7 ;; esac
done
for n in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16; do
    candidate=/dev/loop/$n
    [ -b "$candidate" ] || continue
    if loop_is_free "$candidate"; then
        [ -z "$LOOPDEV" ] || continue
        used=0
        while read -r dev mp typ opts rest; do [ "$dev" = "$candidate" ] && used=1; done < /proc/mounts
        [ "$used" -ne 0 ] || LOOPDEV=$candidate
    else
        [ "$loop_query_rc" -eq 0 ] || preflight_fail 'LOOP_STATUS_UNKNOWN'
        case "$loop_query" in *"/${IMG##*/}"*) echo 'HOLD: IMAGE_ALREADY_ATTACHED' >&2; exit 7 ;; esac
    fi
done
[ -n "$LOOPDEV" ] || preflight_fail 'NO_FREE_LOOP_1_TO_16'
echo "SELECTED_FREE_LOOP=$LOOPDEV"

"$BB" mkdir "$LOCK" || preflight_fail 'SESSION_LOCK_CREATE_FAILED'
trap cleanup 0
trap 'stop_requested=1' HUP INT TERM
"$BB" cp "$SRC" "$BIN" || trial_fail 'HELPER_COPY_FAILED'
COPIED=1
actual=$($BB sha256sum "$BIN") || trial_fail 'COPIED_HELPER_HASH_FAILED'
[ "${actual%% *}" = "$expected_helper" ] || trial_fail 'COPIED_HELPER_HASH_MISMATCH'
"$BB" chmod 700 "$BIN" || trial_fail 'HELPER_CHMOD_FAILED'
"$BIN" >/dev/null 2>&1
[ "$?" -eq 2 ] || trial_fail 'ARM_HELPER_NOT_EXECUTABLE'
"$BB" mkdir "$R" || trial_fail 'MOUNTPOINT_CREATE_FAILED'
CREATED=1
[ "$stop_requested" -eq 0 ] || trial_fail 'SESSION_INTERRUPTED'
loop_is_free "$LOOPDEV" || trial_fail 'LOOP_CHANGED_BEFORE_ATTACH'
ATTACH_UNCERTAIN=1
"$BB" losetup "$LOOPDEV" "$IMG" || trial_fail 'LOOP_ATTACH_FAILED_UNCERTAIN'
ASSOCIATED=1
ATTACH_UNCERTAIN=0
"$BIN" mount-rw "$LOOPDEV" "$R" || trial_fail 'EXT3_RW_MOUNT_FAILED'
MOUNTED=1
for child in dev proc sys mnt mnt/us; do
    [ -d "$R/$child" ] && [ ! -L "$R/$child" ] || trial_fail "BIND_TARGET_UNSAFE_$child"
done
"$BIN" bind /dev "$R/dev" || trial_fail 'DEV_BIND_FAILED'
B_DEV=1
[ -d "$R/dev/pts" ] && [ ! -L "$R/dev/pts" ] || trial_fail 'BIND_TARGET_UNSAFE_dev/pts'
"$BIN" bind /dev/pts "$R/dev/pts" || trial_fail 'PTS_BIND_FAILED'
B_PTS=1
echo 'RESULT: ALPINE_DEVPTS_BIND_READY'
"$BIN" bind /proc "$R/proc" || trial_fail 'PROC_BIND_FAILED'
B_PROC=1
"$BIN" bind /sys "$R/sys" || trial_fail 'SYS_BIND_FAILED'
B_SYS=1
"$BIN" bind /mnt/base-us "$R/mnt/us" || trial_fail 'USERSTORE_BIND_FAILED'
B_US=1
# The SSH-only diagnostic requires networking. Graphical Home can run offline.
setup_network() {
    if [ "$SESSION" = primary ] && { [ -e "$D/OFFLINE" ] || [ -e "$D/wifi.off" ] || [ ! -s "$D/wifi.conf" ]; }; then
        echo 'PW3_NETWORK=offline'
        return 0
    fi
    if [ ! -d /sys/class/net/wlan0 ]; then
        loader=''
        for mod in /sbin/modprobe /usr/sbin/modprobe /bin/modprobe /usr/bin/modprobe; do
            if [ -x "$mod" ]; then loader=$mod; break; fi
        done
        if [ -n "$loader" ]; then "$loader" ath6kl_sdio; else "$BB" modprobe ath6kl_sdio; fi
    fi
    if [ "$SESSION" = debug ]; then
        ticks=0
        while [ ! -d /sys/class/net/wlan0 ] && [ "$ticks" -lt 30 ]; do
            "$BB" sleep 1
            ticks=$((ticks+1))
        done
        [ -d /sys/class/net/wlan0 ] || trial_fail 'WLAN0_NOT_PRESENT'
    fi
    PW3_NETWORK=wifi
    if [ "$SESSION" = primary ] && [ ! -s "$D/authorized_keys" ]; then return 0; fi
    for ipt in /usr/sbin/iptables /sbin/iptables /usr/bin/iptables /bin/iptables; do
        if [ -x "$ipt" ]; then FW_BIN=$ipt; break; fi
    done
    if [ -n "$FW_BIN" ] && "$FW_BIN" -I INPUT 1 -i wlan0 -p tcp --dport 2223 -j ACCEPT; then
        FIREWALL_RULE=1
        PW3_NETWORK=ssh
        echo 'RESULT: TEMP_SSH_PORT_2223_ALLOWED'
    elif [ "$SESSION" = debug ]; then
        trial_fail 'SSH_FIREWALL_RULE_UNAVAILABLE'
    else
        echo 'PW3OS: SSH unavailable for this session'
    fi
}
PW3_NETWORK=offline
[ "$stop_requested" -eq 0 ] || trial_fail 'SESSION_INTERRUPTED'
setup_network
export PW3_NETWORK
boot_mark enter_alpine
# Wait separately so an attended cancellation can enter the normal cleanup.
[ "$stop_requested" -eq 0 ] || trial_fail 'SESSION_INTERRUPTED'
"$BB" timeout -t 330 "$BB" chroot "$R" /bin/sh /mnt/us/pw3os/PW3-DEBUG-INIT-WIFI42.sh --run <&0 &
session_pid=$!
[ "$stop_requested" -eq 0 ] || trial_fail 'SESSION_INTERRUPTED'
wait "$session_pid"
session_status=$?
[ "$stop_requested" -eq 0 ] || trial_fail 'SESSION_INTERRUPTED'
echo "PW3_DEBUG_ALPINE_SESSION_EXIT=$session_status"
if [ "$SESSION" = primary ]; then
    case "$session_status" in
        10)
            echo 'RESULT: HOME_REQUEST_10_RELEASE_TO_STOCK'
            session_status=0
            ;;
        11|12)
            echo "RESULT: HOME_REQUEST_${session_status}_AFTER_RELEASE"
            HOME_REQUEST=$session_status
            session_status=0
            ;;
    esac
fi
[ "$session_status" -eq 0 ] || trial_fail 'ALPINE_DEBUG_INIT_NONZERO_OR_TIMEOUT'
exit 0
