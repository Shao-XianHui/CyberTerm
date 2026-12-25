"""X5 on-device checks. Run as a normal user before starting the login service."""
import csv
import math
import os
import pty
import random
import select
import statistics
import struct
import sys
import time
import termios
import fcntl
from mini import Display, Terminal, PORT


def bench(d):
    rng=random.Random(59)
    base=rng.randbytes(14400)+bytes(600)
    writer=csv.writer(sys.stdout)
    writer.writerow(["case","sample","mode","wire_bytes","rtt_ms","spi_us"])
    for case,w,op in [("cell",1,"R"),("wide",2,"R"),("line",50,"R"),
                      ("scroll",50,"S"),("full",50,"F")]:
        d.old=None
        d.show(base)
        values=[]
        for i in range(100):
            b=bytearray(d.old)
            if op=="S":
                b[:13600]=b[800:14400]
                b[13600:14400]=rng.randbytes(800)
            elif op=="F":
                b[:]=rng.randbytes(15000)
            else:
                x=rng.randint(0,50-w)
                y=rng.randrange(18)*800
                for j in range(16):
                    pos=y+50*j+x
                    b[pos:pos+w]=rng.randbytes(w)
            result=d.show(bytes(b))
            assert result[0]==op, result
            writer.writerow([case,i,*result])
            values.append(result[2])
        print(case,"median",round(statistics.median(values),3),
              "p95",round(sorted(values)[94],3),file=sys.stderr)
    assert d.show(d.old) is None
    d.seq+=1
    assert d.show(base)[0]=="F"
    print("PASS: unchanged suppressed; deliberate sequence gap recovered",file=sys.stderr)


def shell(d):
    t=Terminal()
    t.feed(b"\x1b[?1049hTEMP\x1b[?1049l")
    t.frame()
    assert all(c==32 for c in t.cells)
    t.feed(b"\r\n"*6+b"            X5 MINI  /  LIVE BASH\r\n\r\n")
    d.show(t.frame())
    pid,fd=pty.fork()
    if pid==0:
        fcntl.ioctl(0,termios.TIOCSWINSZ,struct.pack("HHHH",18,50,0,0))
        os.execve("/bin/bash",["bash","--noprofile","--norc","-i"],
                  dict(TERM="xterm",LANG="C.UTF-8",PATH="/usr/bin:/bin",PS1="x5$ ",HISTFILE="/dev/null"))
    def read_until(pattern):
        end=time.monotonic()+3
        out=b""
        while pattern not in out:
            if not select.select([fd],[],[],max(0,end-time.monotonic()))[0]:
                raise TimeoutError(repr(out))
            chunk=os.read(fd,4096)
            out+=chunk
            reply=t.feed(chunk)
            if reply: os.write(fd,reply)
            d.show(t.frame())
    try:
        read_until(b"x5$ ")
        for key in b"uname -m":
            os.write(fd,bytes([key]))
            read_until(bytes([key]))
        os.write(fd,b"\r")
        read_until(b"x5$ ")
        os.write(fd,b"stty size\r")
        read_until(b"x5$ ")
        os.write(fd,b"echo X5-MINI-3186\r")
        read_until(b"x5$ ")
        text="".join(chr(c&0x1fffff) for c in t.cells)
        assert "aarch64" in text and "18 50" in text and text.count("X5-MINI-3186")==2
        t.feed("\r\n        微雪终端  /  局部刷新通过".encode())
        print("Final update",d.show(t.frame()),file=sys.stderr)
        assert any(c&0x200000 for c in t.cells)
        print("PASS: alternate screen, Bash, PTY dimensions, wide glyphs",file=sys.stderr)
    finally:
        os.close(fd)
        os.waitpid(pid,0)


if __name__=="__main__":
    d=Display(PORT)
    try:
        bench(d)
        shell(d)
    finally:
        d.io.close()
