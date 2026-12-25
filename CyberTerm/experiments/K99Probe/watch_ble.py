"""Capture only K99Probe state and BLE metadata, without toggling reset."""
from datetime import datetime
from pathlib import Path
import sys
import time
import serial
from serial.tools.list_ports import comports

ports = [p.device for p in comports() if p.vid == 0x303A and p.pid == 0x1001
         and (p.serial_number or "").upper() == "44:B1:76:A3:2C:08"]
if len(ports) != 1:
    sys.exit("Expected one matching RLCD board")
folder = Path(__file__).resolve().parents[3] / ".cyberterm/CyberTerm/experiments/K99Logs"
folder.mkdir(parents=True, exist_ok=True)
path = folder / datetime.now().strftime("ble-%Y%m%d-%H%M%S.log")
with serial.Serial(ports[0], 115200, timeout=0.4) as device, path.open("x", encoding="ascii") as log:
    print("Monitoring", ports[0], path, flush=True)
    end = time.monotonic() + int(sys.argv[1] if len(sys.argv)>1 else 120)
    pending = b""
    while time.monotonic() < end:
        pending += device.read_until()
        if not pending.endswith(b"\n"):
            if len(pending)>512:
                pending=b""
            continue
        line = pending.decode("ascii",errors="ignore").strip()
        pending = b""
        if line.startswith(("BLE ", "K99v2.")):
            log.write(datetime.now().isoformat(timespec="milliseconds")+" "+line+"\n")
            log.flush()
            if line.startswith("BLE "):
                print(line,flush=True)
