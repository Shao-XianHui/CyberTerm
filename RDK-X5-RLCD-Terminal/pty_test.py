"""X5-only fixed command demo, without reading any physical keyboard or login session."""
import fcntl
import os
import pty
import pwd
import select
import struct
import sys
import termios
import time
from bench import Link, grid


def run(port):
    user=pwd.getpwnam("nobody")
    pid,fd=pty.fork()
    if not pid:
        os.chdir("/")
        os.setgroups([])
        os.setgid(user.pw_gid)
        os.setuid(user.pw_uid)
        fcntl.ioctl(0,termios.TIOCSWINSZ,struct.pack("HHHH",18,50,0,0))
        os.execve("/bin/bash",["bash","--noprofile","--norc","--noediting","-i"],
                  dict(TERM="dumb",PS1="x5$ ",PATH="/usr/bin:/bin",HISTFILE="/dev/null",LC_ALL="C"))
    try:
        link=Link(port)
        lines=[b"    RDK X5    /    LIVE BASH",b""]+[b""]*5
        link.one("R",b"\r\n".join(lines),grid(*lines))
        def receive(expected):
            out=b""
            while len(out)<len(expected):
                if not select.select([fd],[],[],2)[0]:
                    raise TimeoutError(out)
                out+=os.read(fd,2048)
            if out!=expected:
                raise ValueError((expected,out))
            parts=out.split(b"\r\n")
            lines[-1]+=parts[0]
            lines.extend(parts[1:])
            return link.one("T",out,grid(*lines))
        receive(b"x5$ ")
        latency=[]
        for cmd,result in [(b"uname -m",b"aarch64"),(b"stty size",b"18 50"),
                           (b"echo X5-PTY-6027",b"X5-PTY-6027")]:
            for ch in cmd:
                t=time.monotonic()
                os.write(fd,bytes([ch]))
                receive(bytes([ch]))
                latency.append((time.monotonic()-t)*1000)
            os.write(fd,b"\r")
            receive(b"\r\n"+result+b"\r\nx5$ ")
        print(b"\n".join(lines).decode())
        print("PASS: per-byte echo and grid CRC",len(latency),"keys, max ms",round(max(latency),2))
        link.usb.close()
    finally:
        os.close(fd)
        os.waitpid(pid,0)


if __name__=="__main__":
    run(sys.argv[1])
