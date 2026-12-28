"""Run the shell lifecycle in a temp dir with stub commands, never as root."""
import os
import subprocess
import tempfile
from pathlib import Path

if os.geteuid()==0:
    raise SystemExit('Run offline flash simulations as a normal user')
from test_tools import sample
source=(Path(__file__).resolve().parents[1]/"tools/flash-x5.sh").read_text()
port='/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_44:B1:76:A3:2C:08-if00'
source=source.replace(port,'/dev/null').replace('/dev/$tty','/dev/null')
source=source.replace('/run/lock/','./').replace('/run/systemd/system/','./')
stub="""#!/bin/sh
echo "$0 $*" >>calls
case "$0" in
 *systemctl)
    case "$1 $2" in
      "is-active --quiet") case "$3" in cyberterm-*) exit 0;; *) exit 3;; esac ;;
      "show "*) echo 222 ;;
    esac ;;
 *ps) case "$*" in *pid=*) echo 222;; *) echo agetty;; esac ;;
 *sha256sum) read -r row; case "$row:$CASE" in *partitions.bin:layout) exit 1;; esac ;;
 *readlink) echo /dev/null ;;
 *fuser) test "$CASE" = busy ;;
 *esptool) if echo "$*" | grep -q write-flash; then
     if test "$CASE" = write; then exit 2; fi
     echo 'Hash of data verified.'
     echo 'Hard resetting'
   fi ;;
 *python3) if test "$1" = -I; then exec /usr/bin/python3 "$@"; fi
     test "$CASE" != dsr ;;
esac
"""
for case in ('wrong_board','unknown','success','busy','layout','write','dsr'):
    with tempfile.TemporaryDirectory() as tmp:
        for name in ('systemctl','esptool','readlink','ps','fuser','flock','sleep','sha256sum','python3'):
            p=Path(tmp)/name
            p.write_text(stub)
            p.chmod(0o700)
        (Path(tmp)/"CyberTerm.bin").write_bytes(sample("4.2C") if case=="wrong_board" else
                                                sample(commit="unknown") if case=="unknown" else sample())
        (Path(tmp)/"firmware.py").write_bytes((Path(__file__).resolve().parents[1]/"tools/firmware.py").read_bytes())
        result=subprocess.run(['/bin/sh','-s','--','/dev/null','ttyACM0','esptool','dummy','Mono'],
                cwd=tmp,input=source,text=True,env=dict(CASE=case,PATH=tmp+':/usr/bin:/bin'),
                capture_output=True,timeout=6)
        calls=(Path(tmp)/'calls').read_text()
        assert (result.returncode==0)==(case=='success'),(case,calls,result.stderr)
        if case in ('wrong_board','unknown'):
            assert 'esptool' not in calls and 'systemctl' not in calls,calls
            assert ('Firmware target mismatch' if case=='wrong_board' else 'Unverified build') in result.stderr,result.stderr
            print('PASS rejected before device access',case)
            continue
        assert ('write-flash' in calls)==(case not in ('busy','layout')),calls
        assert 'systemctl unmask --runtime' in calls,calls
        assert ('systemctl start ' in calls)==(case not in ('write','dsr')),calls
        print('PASS simulated flash',case)
