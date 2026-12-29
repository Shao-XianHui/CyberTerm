#!/bin/sh
# Install only system configuration. No custom process runs after this exits.
set -eu
cd "$(dirname "$0")"
test "$(id -u)" = 0 || { echo 'Run as root' >&2; exit 1; }
link=''
for candidate in \
    /dev/serial/by-id/usb-Espressif_Systems_ESP32S3_DEV_44B176A32C08-if01 \
    /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_44:B1:76:A3:2C:08-if00; do
    if test -c "$candidate"; then
        link=$candidate
        break
    fi
done
test -n "$link" && test -c "$link" || { echo 'Expected CyberTerm board not present' >&2; exit 1; }
dev=$(readlink -f "$link")
tty=$(basename "$dev")
echo "$tty" | grep -Eq '^ttyACM[0-9]+$'
unit=cyberterm-getty@$tty.service
rule=90-cyberterm.rules
template=cyberterm-getty@.service
rules=/etc/udev/rules.d
units=/etc/systemd/system
test -x /sbin/agetty
test -x /usr/bin/stty
infocmp xterm >/dev/null
command -v fuser >/dev/null
systemd-analyze verify "$PWD/$template"
for dest in "$rules/$rule" "$units/$template"; do
    if test -e "$dest" && ! cmp -s "$dest" "$(basename "$dest")"; then
        echo "Existing configuration differs at $dest" >&2
        exit 1
    fi
done
if systemctl is-active --quiet "$unit"; then
    echo "$unit already running"
    exit 0
fi
if systemctl is-active --quiet x5mini.service || systemctl is-active --quiet "serial-getty@$tty.service" || fuser -s "$dev"; then
    echo "Port busy. Finish any active session before switching." >&2
    exit 1
fi
install -m 0644 "$template" "$units/$template"
install -m 0644 "$rule" "$rules/$rule"
systemctl daemon-reload
udevadm control --reload-rules
systemctl start "$unit"
sleep 2
systemctl is-active "$unit"
stty -F "$dev" size

