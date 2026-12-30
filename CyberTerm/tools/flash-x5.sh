#!/bin/sh
# Invoked in a private staging directory by ct.py using pinned SSH.
set -eu
port=$1
tty=$2
tool=$3
expected=$4
test "$5" = Mono
unit=cyberterm-getty@$tty.service
case "$port" in
    /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_44:B1:76:A3:2C:08-if00|\
    /dev/serial/by-id/usb-Espressif_Systems_ESP32S3_DEV_44B176A32C08-if01) ;;
    *) exit 1 ;;
esac
printf '%s\n' "$tty" | grep -Eq '^ttyACM[0-9]+$'
test "$(readlink -e "$port")" = "/dev/$tty"
printf '%s  CyberTerm.bin\n' "$expected" | sha256sum -c -
# Verify the transferred application with the same parser as the host and derive expected partition layout.
expected_part=$(python3 -I -B - <<'PY'
import runpy
from pathlib import Path
fw = runpy.run_path("firmware.py")
meta = fw["identity"](Path("CyberTerm.bin").read_bytes(), "Mono")
fw["check"](not meta["dirty"] and meta["commit"] != "unknown", "Unverified build")
print(fw["expected_partition"]("Mono", meta["version"]))
PY
)
command -v fuser >/dev/null
exec 9>/run/lock/cyberterm-flash.lock
flock -n 9 || { echo "CyberTerm update in progress"; exit 1; }
for u in x5mini.service "serial-getty@$tty.service"; do
    if systemctl is-active --quiet "$u"; then echo "Busy $u"; exit 1; fi
done
restore=0
masked=0
safe=1
cleanup(){
    if test "$masked" = 1; then
        systemctl unmask --runtime "$unit" || echo "Check runtime mask: $unit"
    fi
    if test "$restore" = 1 && test "$safe" = 1 && test -c "$port"; then
        systemctl start "$unit" || echo "Check login service: $unit"
    fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
if systemctl is-active --quiet "$unit"; then
    test "$(ps -t "$tty" -o comm=)" = agetty || { echo 'Active session'; exit 1; }
    test "$(systemctl show "$unit" -p MainPID --value)" = "$(ps -t "$tty" -o pid= | tr -d ' ')" || exit 1
    restore=1
fi
test ! -e "/run/systemd/system/$unit" && test ! -L "/run/systemd/system/$unit" || exit 1
systemctl mask --runtime "$unit"
masked=1
if test "$restore" = 1; then
    test "$(ps -t "$tty" -o comm=)" = agetty || { echo 'Login started, aborting'; exit 1; }
    systemctl stop "$unit"
fi
idle(){
    test -c "$port" && test "$(readlink -e "$port")" = "/dev/$tty" || exit 1
    if fuser -s "$port"; then echo "Port busy"; exit 1; fi
}
idle
"$tool" --chip esp32s3 --port "$port" --baud 921600 read-flash 0x8000 3072 partitions.bin >layout.log 2>&1 || { tail -c 450 layout.log; exit 1; }
printf '%s  partitions.bin\n' "$expected_part" | sha256sum -c - || { echo "Partition layout mismatch (run USB Migrate for V2.6+)"; exit 1; }
sleep 3
idle
printf '%s  CyberTerm.bin\n' "$expected" | sha256sum -c -
safe=0
"$tool" --chip esp32s3 --port "$port" --baud 921600 write-flash 0x10000 CyberTerm.bin >flash.log 2>&1 || { tail -c 500 flash.log; exit 1; }
grep -q 'Hash of data verified' flash.log
grep -q 'Hard resetting' flash.log
sleep 3
idle
# Probe a terminal response only while the login service is stopped.
python3 - "$port" <<'PY'
import serial,sys
with serial.Serial(sys.argv[1],115200,timeout=1,exclusive=True) as link:
    for _ in range(3):
        link.reset_input_buffer()
        link.write(b"\x1b[5;1H\x1b[6n")
        if b"\x1b[5;1R" in link.read_until(b"R",64):
            link.write(b"\x1b[2J\x1b[H")
            print("PASS application verified and DSR 5;1")
            break
    else:
        raise SystemExit("No terminal response. Check firmware before starting getty")
PY
safe=1
trap - EXIT
cleanup
if test "$restore" = 1; then
    systemctl is-active --quiet "$unit"
fi
