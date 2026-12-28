"""USB-only application update. No erases outside the application or automatic retries."""
import argparse
from datetime import datetime
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

import firmware as fw
from firmware import check, digest
import release

# Actual on-device tables. The compile-time 3 MiB budget still applies to both.
FACTORY_TABLE = "4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9"
FACTORY_BOOT = "8d43366a78d2b1dda31a27dd18c7b59af95e40520006ff3a12460bcdd031100c"
REGISTRATION = {"Mono":"mono-usb.txt", "4.2C":"4.2c-usb.txt"}


def normalized(value):
    return re.sub("[:-]", "", value or "").upper()


def registration(board):
    def read(name):
        return normalized((fw.LOCAL/name).read_text(encoding="utf-8-sig").strip())
    wanted = read(REGISTRATION[board])
    for other, filename in REGISTRATION.items():
        if other != board and (fw.LOCAL/filename).exists():
            check(read(filename) != wanted, "Device registered for both boards")
    return wanted


def usb_port(ports, registered, request):
    check(re.fullmatch("[0-9A-F]{12}", registered), "Invalid private USB registration")
    found = [p.device.upper() for p in ports if p.vid == 0x303a and normalized(p.serial_number)==registered]
    check(len(found)==1 and request.upper() in ("",found[0]), "Missing, mismatched or ambiguous USB identity")
    return found[0]


def source(board, candidate):
    app, record = fw.verified(fw.folder(board), board, current=candidate is None)
    if candidate is None:
        return app
    # Staging changes HEAD. An explicit archived pair may be used only if the
    # tracked firmware tree still matches and the original build is intact.
    release.version_key(candidate)
    check(record["version"] == candidate and not record["dirty"] and record["commit"]!="unknown",
          "Wrong candidate version or source")
    check(not fw.revision()[1], "Dirty checkout")
    release.check_table(release.OUT)
    archive = release.OUT/f"CyberTerm-{candidate}-{board}.bin"
    check(archive.read_bytes()==app, "Local application differs from archived candidate")
    same = subprocess.run(["git","-C",str(fw.ROOT),"diff","--quiet",record["commit"],"HEAD","--",
                           "CyberTerm/firmware"]).returncode
    check(same==0, "Firmware source changed since staging")
    return app


def layout(board, table, boot):
    expected = {"Mono":fw.PARTITION, "4.2C":FACTORY_TABLE}[board]
    check(len(table)==3072 and digest(table)==expected, "Device partition table does not match target")
    if board=="4.2C":
        check(len(boot)==0x8000 and digest(boot)==FACTORY_BOOT, "Unrecognized factory bootloader")
        return "factory"
    # The verified Mono boot_app0 initializes ota_0 with sequence 1, no valid ota_1.
    check(len(boot)==8192 and boot[:4]==b"\x01\0\0\0" and boot[24:32]==bytes.fromhex("ffffffff9a984347")
          and boot[4096:4100]==bytes(4) and boot[4120:4128]==b"\xff"*8, "Unknown Mono OTA selection")
    return "app0"


def security(text, wanted):
    check("ESP32-S3" in text and "Secure Boot: Disabled" in text and "Flash Encryption: Disabled" in text
          and "Flags: 0x00000000" in text, "Unexpected chip or security state")
    mac = re.search(r"(?im)^\s*MAC:\s*([a-f0-9:]{17})\s*$",text)
    check(mac and normalized(mac[1])==wanted, "Chip and USB identity differ")


def deploy(board, requested, candidate=None):
    check(re.fullmatch(r"COM[0-9]+", requested, re.I), "Expected COM port")
    app = source(board,candidate)
    info = fw.identity(app,board)
    print(board, info["version"], info["commit"], info["features"], digest(app),flush=True)
    esp = fw.LOCAL/"data/packages/esp32/tools/esptool_py/5.3.1/esptool.exe"
    check(esp.is_file(), "Missing esptool 5.3.1")
    wanted = registration(board)
    import serial
    import serial.tools.list_ports

    def match(request=""):
        return usb_port(serial.tools.list_ports.comports(), wanted, request)

    initial = match(requested)
    logs = fw.LOCAL/"CyberTerm/verification"/datetime.now().strftime(f"direct-{board}-%Y%m%d-%H%M%S-%f")
    logs.mkdir(parents=True)
    print("Local evidence",logs,flush=True)
    try:
        with serial.Serial(initial,1200,timeout=0.5):
            pass
    except serial.SerialException as exc:
        # TinyUSB can disappear in the middle of Windows SetCommState.
        if "433" not in str(exc):
            raise
    time.sleep(2)
    loader = match()

    def tool(label,*args,first=False,last=False):
        match(loader)
        cmd = [str(esp),"--chip","esp32s3","--port",loader,"--baud","921600",
               "--before","usb-reset" if first else "no-reset",
               "--after","hard-reset" if last else "no-reset-stub",*args]
        result = subprocess.run(cmd,cwd=logs,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=150)
        (logs/(label+".log")).write_bytes(result.stdout)
        check(result.returncode==0, f"esptool failed at {label}. Inspect local evidence, do not retry automatically")
        return result.stdout.decode(errors="replace")

    # Use one loader version throughout. Never write a partition or a merged image.
    security(tool("security","get-security-info",first=True),wanted)
    check("Detected flash size: 16MB" in tool("capacity","flash-id"),"Expected 16 MiB device")
    with tempfile.TemporaryDirectory(dir=logs) as work:
        scratch = Path(work)/"sector.bin"

        def read(offset,length):
            # USB Serial/JTAG can stall on a full sector of bootloader data.
            data = bytearray()
            for pos in range(offset,offset+length,1024):
                size = min(1024,offset+length-pos)
                tool(f"read-{pos:x}","read-flash",hex(pos),hex(size),str(scratch))
                chunk = scratch.read_bytes()
                scratch.unlink()
                check(len(chunk)==size, "Short device read")
                data.extend(chunk)
            return bytes(data)

        table = read(0x8000,3072)
        boot = read(0,0x8000) if board=="4.2C" else read(0xe000,8192)
        slot = layout(board,table,boot)
        check(registration(board)==wanted and source(board,candidate)==app,"Device or source changed")
        image = Path(work)/"application.bin"
        image.write_bytes(app)
        check(image.read_bytes()==app,"Staging mismatch")
        print("Verified",board,slot,"at 0x10000. Writing only the application",flush=True)
        result = tool("flash","write-flash","0x10000",str(image))
        check("Hash of data verified" in result and image.read_bytes()==app, "Write verification missing")
        tool("verify","verify-flash","0x10000",str(image),last=True)
    time.sleep(4)
    print("Verified",board,slot,digest(app),"USB returned on",match())


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("board",choices=fw.TARGETS)
    parser.add_argument("port")
    parser.add_argument("--candidate")
    args=parser.parse_args()
    try:
        deploy(args.board,args.port,args.candidate)
    except (OSError,RuntimeError,ValueError,KeyError,subprocess.SubprocessError) as exc:
        sys.exit(f"Direct update stopped: {exc}")
