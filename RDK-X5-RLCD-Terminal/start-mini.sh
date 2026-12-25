#!/bin/sh
# Temporary console. openvt -w -s restores the previous VT when the bridge exits.
set -eu
cd /opt/x5mini-proto
test "$(id -u)" = 0
test -c /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_44:B1:76:A3:2C:08-if00
if fuser /dev/tty9 >/dev/null 2>&1 || systemctl is-active --quiet getty@tty9.service; then
  echo 'tty9 busy' >&2
  exit 1
fi
systemd-run --unit=x5mini --collect --working-directory=/opt/x5mini-proto \
  /usr/bin/openvt -c 9 -s -w -- /usr/bin/python3 -B /opt/x5mini-proto/mini.py --login
