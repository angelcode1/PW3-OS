#!/bin/sh
# PW3-OS Alpine entrypoint, derived from Inkwell own-init (MIT, Pragyaan Gaur).
# Userstore /mnt/us is bind-mounted by the early-boot runner.
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin HOME=/root
D=/mnt/us/pw3os
mkdir -p /run /tmp /var/log "$D/logs" /root/.ssh
chmod 1777 /tmp
chmod 700 /root/.ssh
exec >>"$D/logs/alpine-own-init.log" 2>&1
echo "=== Codex Alpine boot $(date) ==="
uname -a
cat /etc/alpine-release
# Avoid boot-time APK upgrades and nested tmpfs mounts: the image was assembled offline.
# Remove previous session PID files before Home's Wi-Fi utility can read them.
rm -f /run/dropbear.pid /run/udhcpc.wlan0.pid /run/wpa_supplicant.pid || exit 3
# The control FIFO lives on the writable image and may survive a previous boot.
if mkdir -p /run/pw3-ssh && chmod 700 /run/pw3-ssh && rm -f /run/pw3-ssh/control /run/pw3-ssh/control.[0-9]*; then
    /usr/local/bin/pw3-ssh serve || echo 'PW3OS: SSH settings service unavailable'
fi
ifconfig lo 127.0.0.1 up || :
start_network() {
    ticks=0
    while [ ! -d /sys/class/net/wlan0 ] && [ "$ticks" -lt 30 ]; do
        sleep 1
        ticks=$((ticks+1))
    done
    [ -d /sys/class/net/wlan0 ] || { echo 'PW3OS: wlan0 unavailable'; return; }
    mkdir -p /run/wpa_supplicant || return
    ifconfig wlan0 up || return
    wpa_supplicant -B -i wlan0 -D nl80211 -c "$D/wifi.conf" -P /run/wpa_supplicant.pid || return
    if [ "$PW3_NETWORK" = ssh ]; then
        /usr/local/bin/pw3-ssh ready
        case $? in 0|1) : ;; *) echo 'PW3OS: SSH unavailable' ;; esac
    fi
    exec udhcpc -i wlan0 -f -S -p /run/udhcpc.wlan0.pid
}
case "${PW3_NETWORK:-offline}" in
    wifi|ssh) start_network & ;;
    *) echo 'PW3OS: offline session' ;;
esac
# Boot milestones are always recorded. Minute-by-minute logging is opt-in.
if [ -f "$D/DEBUG_HEARTBEAT" ]; then (
  while :; do
    echo "PW3OS_HEARTBEAT $(date) $(cat /proc/uptime)" >> "$D/logs/heartbeat.log"
    sleep 60
  done
) &
fi
crashes=0
while :; do
    read -r up idle < /proc/uptime && echo "PW3_BOOT_UPTIME=$up launch_home"
    echo 'PW3OS: starting graphical home'
    /usr/local/bin/home
    status=$?
    echo "PW3OS: home exited with $status"
    case "$status" in
        10|11|12) break ;;
    esac
    crashes=$((crashes + 1))
    if [ "$crashes" -ge 5 ]; then
        echo 'PW3OS: home repeatedly failed; hand back to stock next boot'
        status=13
        break
    fi
    sleep 1
done
# The outer runner terminates processes whose /proc/PID/root matches this
# chroot, including the optional network worker and heartbeat. Stale PID
# files from a writable image must never be used to signal stock processes.
sync
exit "$status"
