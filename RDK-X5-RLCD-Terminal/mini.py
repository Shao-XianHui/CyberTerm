"""One foreground 50x18 Linux terminal. No keystroke logging or shell history capture."""
import argparse
import ctypes as C
import errno
import fcntl
import functools
import os
from pathlib import Path
import pty
import select
import struct
import sys
import termios
import time
import tty
import zlib

from PIL import Image, ImageDraw, ImageFont
import serial

PORT = "/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_44:B1:76:A3:2C:08-if00"
REV = bytes(int(f"{i:08b}"[::-1],2) for i in range(256))
crc = zlib.crc32


def native_crc(frame):
    return crc(b"".join(frame[i::50][::-1]+bytes(4) for i in range(50)))


class Display:
    def __init__(self, port):
        self.io=serial.Serial(port,115200,exclusive=True,timeout=1,write_timeout=2)
        self.io.reset_input_buffer()
        self.seq=0
        self.old=None

    def send(self, op, box, data, frame):
        self.seq=(self.seq+1)&0xffffffff
        h=struct.pack("<3scI4B",b"X5M",op,self.seq,*box)
        packet=h+struct.pack("<I",crc(h+data))+data
        start=time.monotonic_ns()
        self.io.write(packet)
        ack=self.io.readline().split()
        ms=(time.monotonic_ns()-start)/1e6
        if len(ack)!=4 or ack[:3]!=[b"X5M",str(self.seq).encode(),str(native_crc(frame)).encode()]:
            raise IOError("Missing acknowledgement or display state mismatch")
        self.old=frame
        return op.decode(),len(packet),ms,int(ack[3])

    def show(self, frame):
        if len(frame)!=15000:
            raise ValueError("expected 400 x 300 x 1 bit")
        old=self.old
        if old==frame:
            return None
        if old is not None and frame[14400:]==old[14400:]:
            # Compare both possible bases, including the cursor and the new bottom line.
            def difference(base):
                dirty=[i for i in range(18) if base[i*800:i*800+800]!=frame[i*800:i*800+800]]
                if not dirty:
                    return 1,(0,17,1,1)
                y,last=dirty[0],dirty[-1]+1
                cols=[j for j in range(50) if base[y*800+j:last*800:50]!=frame[y*800+j:last*800:50]]
                w=cols[-1]+1-cols[0]
                return w*(last-y),(cols[0],y,w,last-y)
            area,box=difference(old)
            op=b"R"
            if area>=100:
                shifted=old[800:14400]+bytes(800)
                cost,other=difference(shifted)
                if cost<area:
                    op,box=b"S",other
            x,y,w,r=box
            data=b"".join(frame[p:p+w] for p in range(y*800+x,(y+r)*800+x,50))
            try:
                return self.send(op,box,data,frame)
            except IOError:
                self.old=None
                self.io.reset_input_buffer()
        return self.send(b"F",(0,0,50,18),frame,frame)


class Terminal:
    def __init__(self):
        self.lib=C.CDLL(str(Path(__file__).with_name("mini_vt.so").resolve()))
        self.lib.mini_init.restype=None
        self.lib.mini_init()
        self.cells=(C.c_uint32*900)()
        self.reply=C.create_string_buffer(4096)
        self.ascii=ImageFont.truetype("DejaVuSansMono.ttf",13)
        self.cjk=ImageFont.truetype("NotoSansCJK-Regular.ttc",15,index=2)
        self.cache=functools.lru_cache(maxsize=2048)(self.glyph)

    def feed(self,data):
        n=self.lib.mini_feed(data,len(data),self.reply)
        return self.reply.raw[:n]

    def glyph(self,c):
        cp=c&0x1fffff
        wide=bool(c&0x200000)
        bg=int(bool(c&0x400000))
        img=Image.new("1",(16 if wide else 8,16),bg)
        draw=ImageDraw.Draw(img)
        if cp!=32:
            font=self.cjk if wide else self.ascii
            draw.text((0,13),chr(cp),font=font,anchor="ls",fill=1-bg)
        if c&0x800000:
            draw.line((0,15,img.width-1,15),fill=1-bg)
        return img.tobytes().translate(REV)

    def frame(self):
        cursor=self.lib.mini_grid(self.cells)
        buf=bytearray(15000)
        for i,c in enumerate(self.cells):
            if not c or c==32:
                continue
            start=(i//50)*800+i%50
            bits=self.cache(c)
            if len(bits)==16:
                buf[start:start+800:50]=bits
            elif i%50<49:
                buf[start:start+800:50]=bits[::2]
                buf[start+1:start+801:50]=bits[1::2]
        if 0<=cursor<900:
            buf[(cursor//50)*800+750+cursor%50]^=255
        return bytes(buf)


def session(port,login):
    if not os.isatty(0) or (login and os.ttyname(0)!="/dev/tty9"):
        raise RuntimeError("Use a foreground tty; login is restricted to tty9")
    term=Terminal()
    display=Display(port)
    attrs=termios.tcgetattr(0)
    try:
        tty.setraw(0)
        term.feed(b"\r\n"*6+b"           RDK X5    /    TERMINAL\r\n\r\n")
        display.show(term.frame())
        pid,fd=pty.fork()
        if pid==0:
            try:
                fcntl.ioctl(0,termios.TIOCSWINSZ,struct.pack("HHHH",18,50,0,0))
                env=dict(TERM="xterm",LANG="C.UTF-8",PATH="/usr/local/bin:/usr/bin:/bin")
                if login:
                    os.chdir("/")
                    os.execve("/bin/login",["login"],env)
                os.execve("/bin/bash",["bash","--noprofile","--norc","-i"],
                          dict(os.environ,**env,PS1="x5$ ",HISTFILE="/dev/null"))
            finally:
                os._exit(127)
        again=False
        try:
            while True:
                ready,_,_=select.select([0,fd],[],[],1)
                if fd in ready:
                    try:
                        data=os.read(fd,8192)
                    except OSError as exc:
                        if exc.errno==errno.EIO:
                            again=True
                            break
                        raise
                    if not data:
                        again=True
                        break
                    response=term.feed(data)
                    if response:
                        os.write(fd,response)
                    display.show(term.frame())
                if 0 in ready:
                    keys=os.read(0,1024)
                    if not keys or b"\x1d" in keys: # Ctrl+] releases the session
                        break
                    os.write(fd,keys)
                if not ready and not os.path.exists(port):
                    break
        finally:
            os.close(fd)
            os.waitpid(pid,0)
            display.show(bytes(15000))
        return again
    finally:
        termios.tcsetattr(0,termios.TCSAFLUSH,attrs)
        display.io.close()


if __name__=="__main__":
    ap=argparse.ArgumentParser()
    ap.add_argument("--port",default=PORT)
    ap.add_argument("--login",action="store_true")
    args=ap.parse_args()
    if os.geteuid()==0 and not args.login:
        ap.error("Run as a regular user or use --login on tty9")
    while session(args.port,args.login) and args.login:
        time.sleep(1)
