"""PC: capture over pinned SSH, download, verify and compare fixed-camera test screens."""
import argparse
import datetime
import getpass
import hashlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter
import paramiko

ROOT = Path(__file__).resolve().parents[1] / ".cyberterm/RDK-X5-RLCD-Terminal"
FOLDER = ROOT / "captures"
REMOTE = "/root/rdk-x5-rlcd-bench"
# Coordinates in the original 1920x1080 fixture. Exclude the top-left reflection.
REFS = {
    "pty": ("06-pty.jpg", [(600,395,960,438),(580,438,800,480),(601,332,834,395)]),
    "text": ("02-text.jpg", [(932,466,1140,538),(625,393,1370,462),(580,584,997,643)]),
    "image": ("03-bitmap.jpg", [(1004,463,1308,536),(1040,203,1350,307),(628,593,1457,702)]),
    "hello": ("01-hello.jpg", [(711,642,900,709),(651,327,984,392)]),
}


def compare(file, pattern):
    name, boxes = REFS[pattern]
    def features(path):
        with Image.open(path) as im:
            if im.size != (1920,1080):
                raise ValueError("Expected 1920 x 1080")
            gray = im.convert("L")
            return [np.asarray(gray.crop(box).filter(ImageFilter.GaussianBlur(1.4)),
                               dtype=float).ravel() for box in boxes]
    a,b = features(file),features(FOLDER/name)
    scores = [float(np.corrcoef(x,y)[0,1]) if x.std()>3 else 0.0 for x,y in zip(a,b)]
    print(pattern, "ROI correlation:", *(round(s,3) for s in scores))
    return min(scores) >= .75


def grab(password):
    FOLDER.mkdir(parents=True, exist_ok=True)
    name = datetime.datetime.now().strftime("%Y%m%d-%H%M%S-%f.jpg")
    target = FOLDER/name
    remote = "captures/"+name
    with paramiko.SSHClient() as c:
        c.load_host_keys(str(ROOT/"known_hosts"))
        c.connect("192.168.128.10",username="root",password=password,
                  allow_agent=False,look_for_keys=False,timeout=8)
        _,out,err=c.exec_command(
            f"cd {REMOTE} && timeout 25 python3 capture.py {remote} >camera.log 2>&1"
            f" && sha256sum {remote}",timeout=35)
        digest=out.read().decode().split()
        if out.channel.recv_exit_status() or not digest:
            raise RuntimeError("Check X5 camera.log: "+err.read().decode())
        with c.open_sftp() as s:
            s.get(REMOTE+"/"+remote,str(target))
        if hashlib.sha256(target.read_bytes()).hexdigest()!=digest[0]:
            raise IOError("SFTP file checksum mismatch")
    return target


if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--expect",choices=REFS)
    ap.add_argument("--file",type=Path,help="Check a local photo instead of taking one")
    args=ap.parse_args()
    path=args.file or grab(getpass.getpass("X5 SSH password: "))
    print(path)
    if args.expect:
        ok=compare(path,args.expect)
        print("MATCH" if ok else "REVIEW")
        raise SystemExit(0 if ok else 2)
