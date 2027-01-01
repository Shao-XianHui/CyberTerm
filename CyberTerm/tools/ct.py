"""CyberTerm 4.2 workstation CLI. X5 is bound to Mono. Both boards support registered USB."""
import argparse
import getpass
import importlib.util
import io
import os
from pathlib import Path
import re
import shutil
import sys
import time
from datetime import datetime

import firmware
from firmware import check, digest

CT = Path(__file__).resolve().parents[1]
ROOT = CT.parent
LOCAL = ROOT / ".cyberterm"
BUILD = firmware.folder("Mono")
BUILD_42C = firmware.folder("4.2C")
HOST = "192.168.128.10"
KNOWN = LOCAL / "RDK-X5-RLCD-Terminal/known_hosts"
ID = "44:B1:76:A3:2C:08"
ID_COMPACT = ID.replace(":", "")
PORT = "/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_" + ID + "-if00"
PORTS = (
    "/dev/serial/by-id/usb-Espressif_Systems_ESP32S3_DEV_" + ID_COMPACT + "-if01",
    PORT,
)
REMOTE = "/root/cyberterm-rlcd"
ESPTOOL = "/root/rdk-x5-rlcd-link/esptool"
CONFIG = ("install.sh", "cyberterm-getty@.service", "90-cyberterm.rules")
ACTIONS = ("doctor", "plan", "plan-4.2c", "status", "flash", "install", "capture", "pairshots")


def application(folder=BUILD, *, tricolor=False, current=False):
    board = "4.2C" if tricolor else "Mono"
    app, meta = firmware.verified(folder, board, current=current)
    if "ssh_profile" in meta:
        import ssh_profile
        ssh_mode = "Server" if meta["features"].get("CT_FEATURE_SSHD") else "Client"
        spec = ssh_profile.profile(ssh_mode, board)
        ssh_profile.verify(spec)
        check(meta["ssh_profile"] == ssh_profile.audit_build(folder, spec), "SSH profile changed")
        print("LibSSH", spec["kind"], spec["sha"], "r"+str(spec["revision"]), board)
    head, dirty = firmware.revision()
    same = head == meta["commit"] and not dirty and not meta["dirty"]
    print(meta["version"], board, meta["commit"], "dirty" if meta["dirty"] else "clean",
          meta["features"], "current" if same else "not verified as current")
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
    checks = " ".join(f'"{p}"' for p in PORTS)
    result = run(client, f'for p in {checks}; do if test -c "$p"; then readlink -e "$p"; fi; done')
    check(re.fullmatch(r"/dev/ttyACM[0-9]+",result),
          f"Expected board {ID} unavailable. No alternative device selected")
    return result.split("/")[-1]


def active_port(client):
    checks = " ".join(f'"{p}"' for p in PORTS)
    result = run(client, f'for p in {checks}; do if test -c "$p"; then printf "%s\\n" "$p"; fi; done')
    check(result in PORTS, f"Expected board {ID} unavailable. No alternative device selected")
    return result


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
        port = active_port(client)
        # No terminal service may hold the port during a DSR query.
        run(client,f"""command -v fuser >/dev/null
if fuser -s {port}; then echo 'Port busy'; exit 1; fi
python3 - {port} <<'PY'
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
    firmware.identity(app, "Mono")
    image = LOCAL / "tools/esptool-linux-aarch64/esptool"
    check(run(client,"sha256sum "+ESPTOOL).split()[0]==digest(image.read_bytes()),
          "Remote esptool differs from validated tool")
    port = active_port(client)
    folder = stage(client,{"CyberTerm.bin":app, "firmware.py":Path(firmware.__file__).read_bytes()})
    script = (CT/"tools/flash-x5.sh").read_text(encoding="utf-8")
    command = f"cd {folder} || exit 1\nset -- {port} {tty} {ESPTOOL} {digest(app)} Mono\n"+script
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


def main(action, board=None):
    if action=="flash":
        check(board=="Mono", "Explicit --board Mono required for X5 flash")
    if action=="doctor":
        doctor()
        return
    if action in ("plan","plan-4.2c","flash"):
        color = action == "plan-4.2c"
        app = application(BUILD_42C, tricolor=True) if color else application(current=action=="flash")
        meta = firmware.identity(app, "4.2C" if color else "Mono")
        board = "RLCD-4.2C ST7306" if color else "RLCD-4.2 mono"
        target = f" {ID} | X5 {HOST}" if action == "flash" else ""
        cap_mb = firmware.expected_capacity(meta["version"]) // (1024 * 1024)
        layout_tag = firmware.LAYOUT_VERSION if firmware.is_unified_version(meta["version"]) else "legacy"
        print(f"{board}{target} | app only 0x10000 | {len(app)} bytes ({cap_mb} MiB {layout_tag})")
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
        parser.add_argument("--board", choices=["Mono"])
        args=parser.parse_args()
        main(args.action, args.board)
    except Exception as exc:
        sys.exit(f"CyberTerm: {exc}")
