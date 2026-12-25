"""Offline PTY exercise. No serial devices or user credentials are opened."""
import fcntl, os, pathlib, select, struct, subprocess, tempfile, termios, time
root = pathlib.Path(__file__).resolve().parents[2]
out = root / '.cyberterm' / 'build' / 'CyberTerm-host'
out.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    config = root / 'CyberTerm/host/x5/cyberterm-getty@.service'
    unit = pathlib.Path(tmp)/'cyberterm-getty@ttyACM0.service'
    unit.write_bytes(config.read_bytes())
    subprocess.run(['systemd-analyze','verify',str(unit)],check=True)
    print('PASS systemd-analyze verify')
    if subprocess.run(['udevadm','--help'],capture_output=True).stdout.find(b'verify')>=0:
        subprocess.run(['udevadm','verify',str(config.with_name('90-cyberterm.rules'))],check=True)
    m,s=os.openpty()
    fcntl.ioctl(s,termios.TIOCSWINSZ,struct.pack('HHHH',18,50,0,0))
    env=dict(PATH='/usr/bin:/bin',TERM='xterm',LC_ALL='C',HOME=tmp)
    # Only top itself is listed. Stop at the interactive frame before q clears it.
    p=subprocess.Popen(['top','-d','0.4','-p','0'],stdin=s,stdout=s,stderr=s,env=env)
    try:
        deadline=time.monotonic()+1.3
        data=bytearray()
        while time.monotonic()<deadline:
            if select.select([m],[],[],.05)[0]:
                data.extend(os.read(m,8192))
        assert p.poll() is None and b'top -' in data and b'PID' in data
        (out/'live-top.bin').write_bytes(data)
        os.write(m,b'q')
        assert p.wait(timeout=3)==0
        print('PASS interactive top and q, bytes',len(data))
    finally:
        if p.poll() is None:
            p.terminate()
            p.wait()
        os.close(m)
        os.close(s)

