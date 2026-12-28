"""CyberTerm 4.2 workstation CLI. The 4.2C target is offline only."""
import argparse
import getpass
import hashlib
import importlib.util
import io
import os
from pathlib import Path
import re
import shutil
import sys
import time
from datetime import datetime

CT = Path(__file__).resolve().parents[1]
ROOT = CT.parent
LOCAL = ROOT / ".cyberterm"
BUILD = LOCAL / "build/CyberTerm"
BUILD_42C = LOCAL / "build/CyberTerm-4.2C"
HOST = "192.168.128.10"
KNOWN = LOCAL / "RDK-X5-RLCD-Terminal/known_hosts"
ID = "44:B1:76:A3:2C:08"
PORT = "/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_" + ID + "-if00"
PARTITION = "ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9"
REMOTE = "/root/cyberterm-rlcd"
ESPTOOL = "/root/rdk-x5-rlcd-link/esptool"
CONFIG = ("install.sh", "cyberterm-getty@.service", "90-cyberterm.rules")
ACTIONS = ("doctor", "plan", "plan-4.2c", "status", "flash", "install", "capture", "pairshots")


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def application(folder=BUILD, *, tricolor=False):
    name = "CyberTerm.ino.bin"
    app = (folder / name).read_bytes()
    check((b"ST7306" in app) == tricolor, "Display controller does not match requested board")
    check(24 < len(app) <= 3 * 1024**2 and app[0] == 0xe9 and
          int.from_bytes(app[12:14], "little") == 9, "Not an ESP32-S3 application")
    args = (folder / "flash_args").read_text().split()
    check(args[-2:] == ["0x10000", name], "Unexpected app offset or file")
    check(digest((folder / "CyberTerm.ino.partitions.bin").read_bytes()) == PARTITION,
          "Partition layout changed. Refusing app-only update")
    return app


def doctor():
    for path in ("rlcd.ps1", "CyberTerm/firmware/CyberTerm/CyberTerm.ino"):
        check((ROOT / path).is_file(), "Missing source " + path)
    for path in ("tools/arduino-cli.exe",
                 "libraries/ssh-client/LibSSH_ESP32-5.10.0/client.ready",
                 "libraries/ssh-client/LibSSH_ESP32-5.10.0/src/libssh_esp32.h",
                 "ESP32-S3-RLCD-4.2/.github/product.json",
                 "ESP32-S3-RLCD-4.2/examples/arduino/libraries/U8g2/library.properties",
                 "data/packages/esp32/hardware/esp32/3.3.12/platform.txt"):
        check((LOCAL / path).is_file(), "Missing .cyberterm/" + path + ". Run cyberterm.ps1 Init")
    print("OK local build files")
    pinned = KNOWN.is_file() and any(line.startswith(HOST+" ") for line in KNOWN.read_text().splitlines())
    print("X5 SSH host pin:", "present" if pinned else "optional, verify before SSH")
    print("X5 flash tool:", "present" if (LOCAL/"tools/esptool-linux-aarch64/esptool").is_file()
          else "optional, use Init -WithX5")
    folder = LOCAL / "CyberTerm/firmware/artifacts/rlcd42-mono"
    if (folder/"CyberTerm.bin").is_file():
        check(digest((folder/"CyberTerm.bin").read_bytes()) ==
              (CT/"firmware/artifacts/rlcd42-mono/SHA256SUMS").read_text().split()[0], "Archived firmware checksum mismatch")
        print("Archived application verified")
    else:
        print("Archived application absent (optional, Build creates a separate image)")
    print("Python",sys.executable)
    for module in ("paramiko", "PIL", "serial"):
        print(module, "available" if importlib.util.find_spec(module) else "missing")
    print("Host test compiler", shutil.which("g++") or "optional, install MSYS2 UCRT64 GCC")
    try:
        import features
        if features.EXAMPLE_PATH.is_file():
            eff, notes = features.resolve(resolved=None, init_missing=False)
            for note in notes:
                print(note)
            print("Build features:", features.format_summary(eff))
    except Exception as exc:
        print("Build features error:", exc)
    print("Live SSH, USB and camera not tested")


def run(client, cmd, timeout=45):
    # Merge streams at the remote shell to avoid blocking on a full stderr channel.
    _, out, _ = client.exec_command("exec 2>&1\nset -eu\n"+cmd, timeout=timeout)
    data = out.read().decode(errors="replace").strip()
    if out.channel.recv_exit_status():
        raise RuntimeError(data[-1400:] or "Remote command failed")
    return data


def identify(client):
    result = run(client, f'test -c {PORT} && readlink -e {PORT} || echo missing')
    check(re.fullmatch(r"/dev/ttyACM[0-9]+",result),
          f"Expected board {ID} unavailable. No alternative device selected")
    return result.split("/")[-1]


def status(client, tty):
    unit = f"cyberterm-getty@{tty}.service"
    return run(client, f"""uptime -p
echo '{ID} -> {tty}'
systemctl show {unit} -p ActiveState -p Result -p NRestarts -p ActiveEnterTimestampMonotonic
echo 'Processes (no arguments)'
ps -t {tty} -o pid,comm || true
if systemctl is-active --quiet {unit}; then stty -F /dev/{tty} size; fi
printf 'X5Mini='
systemctl is-active x5mini || true""")


def stage(client, files):
    folder = run(client, "mktemp -d /root/cyberterm-stage.XXXXXXXX")
    check(re.fullmatch(r"/root/cyberterm-stage\.[a-zA-Z0-9]+",folder), "Unexpected staging path")
    with client.open_sftp() as s:
        for name, data in files.items():
            target = folder+"/"+name
            s.putfo(io.BytesIO(data),target)
            check(run(client,"sha256sum "+target).split()[0]==digest(data),
                  "SFTP checksum mismatch: "+name)
    print("Verified staging",folder)
    return folder


def port_users(client, tty):
    return run(client, f"ps -t {tty} -o comm= || test $? -eq 1").split()


def install(client, tty):
    users=port_users(client,tty)
    check(users in ([],["agetty"]), "Active session. Log out first")
    if users:
        run(client,f"systemctl is-active --quiet cyberterm-getty@{tty}.service")
    else:
        # No terminal service may hold the port during a DSR query.
        run(client,f"""command -v fuser >/dev/null
if fuser -s {PORT}; then echo 'Port busy'; exit 1; fi
python3 - {PORT} <<'PY'
import serial,sys
with serial.Serial(sys.argv[1],115200,timeout=2,exclusive=True) as link:
    link.reset_input_buffer()
    link.write(b'\\x1b[5;1H\\x1b[6n')
    if b'\\x1b[5;1R' not in link.read_until(b'R',64):
        raise SystemExit('No DSR. Install the terminal firmware first')
    link.write(b'\\x1b[2J\\x1b[H')
PY""")
    files={name:(CT/"host/x5"/name).read_bytes() for name in CONFIG}
    folder=stage(client,files)
    print(run(client,"cd "+folder+"\nsh install.sh"))


def flash(client, tty, app):
    check(port_users(client,tty) in ([],["agetty"]), "Active terminal session. Save and log out first")
    image = LOCAL / "tools/esptool-linux-aarch64/esptool"
    check(run(client,"sha256sum "+ESPTOOL).split()[0]==digest(image.read_bytes()),
          "Remote esptool differs from validated tool")
    folder = stage(client,{"CyberTerm.bin":app})
    script = (CT/"tools/flash-x5.sh").read_text(encoding="utf-8")
    command = f"cd {folder}\nset -- {PORT} {tty} {ESPTOOL} {digest(app)}\n"+script
    try:
        print(run(client,command,timeout=110))
    finally:
        # Preserve evidence even for a failed or interrupted upload.
        report = LOCAL/"CyberTerm/verification"/("flash-"+stamp()+".log")
        report.parent.mkdir(parents=True,exist_ok=True)
        with client.open_sftp() as s:
            try:
                s.get(folder+"/flash.log",str(report))
                print(report)
            except FileNotFoundError:
                pass


def stamp():
    return datetime.now().strftime("%Y%m%d-%H%M%S-%f")


def capture(client, tty, top_only):
    # Camera access is explicit. Check the active foreground immediately before each shot.
    fg = run(client,f"ps -t {tty} -o stat=,comm= | awk '$1 ~ /[+]/ {{print $2}}'")
    check(fg=="top" or (not top_only and fg in ("vi","vim","vim.basic","nano","htop","less")),
          "No approved foreground screen. Do not capture login, shell, PIN or credentials")
    capture_frame(client,fg)


def capture_frame(client,fg):
    # Callers must first verify the visible page. USB processes cannot identify ESP-side pages.
    path = LOCAL/"CyberTerm/verification/captures"/(stamp()+"-"+fg+".jpg")
    path.parent.mkdir(parents=True,exist_ok=True)
    src = ROOT/"RDK-X5-RLCD-Terminal/capture.py"
    check(run(client,f"sha256sum {REMOTE}/capture.py").split()[0]==digest(src.read_bytes()),
          "Camera helper missing or changed")
    remote = REMOTE+"/"+path.name
    checksum = run(client,f"cd {REMOTE}\ntimeout 25 python3 capture.py {path.name} >camera.log 2>&1\nsha256sum {path.name}").split()[0]
    with client.open_sftp() as s:
        with s.open(remote,"rb") as f:
            data=f.read()
    check(digest(data)==checksum,"Capture checksum mismatch")
    from PIL import Image
    with Image.open(io.BytesIO(data)) as im:
        check(im.format=="JPEG" and im.size==(1920,1080),"Unexpected camera format")
        im.verify()
    with path.open("xb") as f:
        f.write(data)
    print("Verified JPEG",path,checksum)


def main(action):
    if action=="doctor":
        doctor()
        return
    if action in ("plan","plan-4.2c","flash"):
        color = action == "plan-4.2c"
        app = application(BUILD_42C, tricolor=True) if color else application()
        board = "RLCD-4.2C ST7306 (no touch)" if color else "RLCD-4.2 mono"
        target = f" {ID} | X5 {HOST}" if action == "flash" else ""
        print(f"{board}{target} | app only 0x10000 | {len(app)} bytes")
        print("SHA256",digest(app))
        if action != "flash":
            print("Offline plan only. On-device layout and session not checked")
            return
    check(KNOWN.is_file(), "Missing verified X5 host key at " + str(KNOWN))
    import paramiko
    # Use a supplied session secret, an SSH agent/key, or an interactive prompt.
    password=os.environ.pop("CYBERTERM_SSH_PASSWORD",None)
    with paramiko.SSHClient() as client:
        client.load_host_keys(str(KNOWN))
        check(client.get_host_keys().lookup(HOST),"Missing trusted X5 host key")
        def connect(secret):
            client.connect(HOST,username="root",password=secret,allow_agent=not secret,
                           look_for_keys=not secret,timeout=8,banner_timeout=10,auth_timeout=10)
        if not password and sys.stdin.isatty():
            password=getpass.getpass("X5 SSH password (empty for agent/key): ") or None
        connect(password)
        tty=identify(client)
        if action=="flash":
            flash(client,tty,app)
            tty=identify(client)
        elif action=="install":
            install(client,tty)
        elif action in ("capture","pairshots"):
            capture(client,tty,action=="pairshots")
            if action=="pairshots":
                time.sleep(4)
                capture(client,tty,True)
        print(status(client,tty))


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action",choices=ACTIONS)
    try:
        main(parser.parse_args().action)
    except Exception as exc:
        sys.exit(f"CyberTerm: {exc}")
