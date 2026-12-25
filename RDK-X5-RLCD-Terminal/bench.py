"""On-board benchmark. Only fixed test patterns, never sends a shell command to the MCU."""
import argparse
import csv
import json
import math
import random
import statistics as stats
import struct
import time
import zlib
from collections import deque
from pathlib import Path

import serial
from PIL import Image, ImageDraw, ImageFont

clock = time.monotonic
crc = zlib.crc32
rev = bytes(int(f"{v:08b}"[::-1], 2) for v in range(256))
clear = b"\x1b[2J\x1b[H"


def packed(im):
    return im.tobytes().translate(rev)


def native_crc(data):
    return crc(b"".join(data[i::50][::-1] + bytes(4) for i in range(50)))


def grid(*lines):
    assert len(lines) <= 18 and all(len(s)<=50 for s in lines)
    return crc(b"".join(s.ljust(50)+b"\0" for s in list(lines)+[b""]*(18-len(lines))))


class Link:
    def __init__(self, port):
        self.usb = serial.Serial(port,115200,timeout=2,write_timeout=3,exclusive=True)
        self.usb.reset_input_buffer()
        self.seq = 0
        self.pending = deque()

    def send(self, mode, data, expected=None, corrupt=False):
        self.seq += 1
        c = crc(data)
        pkt = struct.pack("<3scIHI", b"X5B", mode.encode(), self.seq, len(data), c^corrupt) + data
        t = clock()
        self.usb.write(pkt)
        if not corrupt:
            self.pending.append((self.seq,t,c,expected))

    def ack(self):
        seq,t,c,expect = self.pending.popleft()
        line = self.usb.readline()
        ms = (clock()-t)*1000
        if not line.startswith(b"X5B2 "):
            raise RuntimeError((seq, line[:100]))
        num,check,state,rx,draw,flush = map(int,line.split()[1:])
        if (num,check)!=(seq,c) or (expect is not None and state!=expect):
            raise AssertionError((seq,num,c,check,expect,state))
        return seq,ms,rx,draw,flush,state

    def one(self, mode, data=b"", expect=None):
        self.send(mode,data,expect)
        return self.ack()


def functional(link):
    link.one("P",b"",0)
    link.send("T",b"bad",corrupt=True)
    assert link.usb.readline().strip()==b"ERR CRC"
    link.one("R",b"abx\bC\rZ",grid(b"ZbC"))
    link.one("T",b"\x1b[1;",grid(b"ZbC"))
    link.one("T",b"2H\x1b[K",grid(b"Z"))
    link.one("T",clear+b"X"*50+b"!",grid(b"X"*50,b"!"))
    lines=[f"row {i}".encode() for i in range(100)]
    link.one("R",b"\r\n".join(lines),grid(*lines[-18:]))
    block=random.Random(73).randbytes(15000)
    link.one("B",block,native_crc(block))
    link.one("R",b"OK",grid(b"OK"))
    print("PASS CRC rejection, recovery, BS/CR, split CSI, erase, wrap, scroll, bitmap, mode switch")


def samples(link, name, mode, frames, n, window, writer, hz=0):
    for data,expected in frames[:3]:
        link.one(mode,data,expected)
    values=[]
    size=len(frames[0][0])
    assert all(len(p)==size for p,_ in frames)
    cpu=time.process_time()
    start=clock()
    for i in range(n):
        if hz:
            time.sleep(max(0,start+i/hz-clock()))
        link.send(mode,*frames[i%len(frames)])
        if len(link.pending)>=window:
            values.append(link.ack())
    while link.pending:
        values.append(link.ack())
    elapsed=clock()-start
    cpu=time.process_time()-cpu
    for item in values:
        writer.writerow([name,*item])
    times=sorted(x[1] for x in values)
    result=dict(case=name,n=n,bytes=size,window=window,target=hz,
                seconds=elapsed,fps=n/elapsed,kBps=n*size/elapsed/1000,
                p50=stats.median(times),p95=times[math.ceil(n*.95)-1],
                worst=times[-1],cpu_pct=cpu/elapsed*100,
                late=sum(t>1000/hz for t in times) if hz else None)
    for j,label in enumerate(("rx","draw","flush"),2):
        result[label]=stats.median(v[j] for v in values)/1000
    print(name,round(result["fps"],2),round(result["p95"],2),flush=True)
    return result


def make_page(i):
    return [f"{r:02d}  X5  CPU {(r+i)%100:02d}%  | ".encode()+b"#"*((i+r)%30) for r in range(18)]


def run(link, group):
    folder=Path("results")
    folder.mkdir(exist_ok=True)
    summary=[]
    with (folder/(group+".csv")).open("w",newline="") as f:
        w=csv.writer(f)
        w.writerow(["case","seq","rtt_ms","rx_us","draw_us","flush_us","state_crc"])
        def test(label,mode,frames,n,window=1,hz=0):
            summary.append(samples(link,label,mode,frames,n,window,w,hz))
            f.flush()
            (folder/(group+".json")).write_text(json.dumps(summary,indent=2))
        raw=[random.Random(i).randbytes(15000) for i in range(12)]
        bits=[(p,native_crc(p)) for p in raw]
        pages=[make_page(i) for i in range(30)]
        texts=[(clear+b"\r\n".join(s.ljust(50) for s in page),grid(*page)) for page in pages]
        scrolling=[(f"test row {i:02d} ".encode()+b"."*34+b"\r\n",None) for i in range(30)]
        if group=="char":
            link.one("R")
            test("key","T",[(bytes([65+i]),None) for i in range(26)],180)
            test("scroll","T",scrolling,180)
            test("page","T",texts,180)
            test("page2","T",texts,180,2)
            for hz in (30,60,80):
                test("scroll_"+str(hz),"T",scrolling,hz*4,1,hz)
        elif group=="bounds":
            link.one("R",texts[0][0],texts[0][1])
            test("full_key","T",[(bytes([65+i]),None) for i in range(26)],180)
            for hz in (25,32,35):
                test("scroll_"+str(hz),"T",scrolling,hz*5,1,hz)
            for hz in (16,17):
                test("bitmap_"+str(hz),"B",bits,5*hz,1,hz)
        elif group=="bitmap":
            for window in (1,2):
                test("wire"+str(window),"N",[(p,crc(p)) for p in raw],120,window)
                test("bitmap"+str(window),"B",bits,150,window)
        elif group=="pace":
            for hz in (10,15,20,25,30):
                test("bitmap_"+str(hz),"B",bits,4*hz,1,hz)
        elif group in ("live","cached","packed"):
            # Include X5-side Pillow rendering, packing, transport and ack.
            font=ImageFont.truetype("DejaVuSansMono.ttf",13)
            glyphs={}
            if group!="live":
                for c in range(32,127):
                    glyph=Image.new("1",(8,16))
                    ImageDraw.Draw(glyph).text((0,0),chr(c),font=font,fill=1)
                    glyphs[c]=packed(glyph) if group=="packed" else glyph
            stats_ms=[]
            start=clock()
            for i in range(120):
                t=clock()
                if group=="packed":
                    buf=bytearray(15000)
                else:
                    im=Image.new("1",(400,300))
                    d=ImageDraw.Draw(im)
                for y,s in enumerate(pages[i%30]):
                    if group=="packed":
                        for x,c in enumerate(s):
                            idx=y*800+x
                            buf[idx:idx+800:50]=glyphs[c]
                    elif group=="cached":
                        for x,c in enumerate(s):
                            im.paste(glyphs[c],(8*x,16*y))
                    else:
                        d.text((0,y*16),s.decode(),font=font,fill=1)
                data=bytes(buf) if group=="packed" else packed(im)
                cost=(clock()-t)*1000
                reply=link.one("B",data)
                total=(clock()-t)*1000
                if reply[-1]!=native_crc(data):
                    raise ValueError("bitmap mismatch")
                stats_ms.append((cost,total))
                w.writerow([group,*reply])
            summary.append(dict(case=group,fps=120/(clock()-start),n=120,
                                render=stats.median(x[0] for x in stats_ms),
                                p50=stats.median(x[1] for x in stats_ms),
                                p95=sorted(x[1] for x in stats_ms)[113]))
            (folder/(group+".json")).write_text(json.dumps(summary,indent=2))
            print(summary)


def display(link, which):
    if which=="text":
        page=[b"  RDK X5    /    CHARACTER TERMINAL",b"-"*50,b"",
              b"  $ uname -m",b"  aarch64",b"",b"  $ echo Hello",b"  Hello",b"",
              b"  ASCII  50 cols x 18 rows",b"  0123456789  ABCDEFGHIJKLMNOPQRSTUVWXYZ",
              b"",b"              TEXT  4182  OK",b"",b"-"*50,b"  Serial display test",b"",b"  $ "]
        link.one("R",b"\r\n".join(page),grid(*page))
    else:
        im=Image.new("1",(400,300))
        d=ImageDraw.Draw(im)
        font=lambda n:ImageFont.truetype("NotoSansCJK-Regular.ttc",n,index=2)
        d.rectangle((1,1,398,298),outline=1,width=2)
        d.text((16,11),"RDK X5     /     BITMAP",font=font(18),fill=1)
        d.line((16,48,383,48),fill=1)
        d.text((60,69),"微雪屏幕  ·  全屏位图",font=font(25),fill=1)
        d.text((90,120),"400 × 300    /    1 bit",font=font(21),fill=1)
        d.rectangle((52,179,347,223),fill=1)
        d.text((93,181),"BITMAP   7395   OK",font=font(23),fill=0)
        for i in range(16):
            d.rectangle((40+i*20,245,40+i*20+i,271),fill=1)
        data=packed(im)
        link.one("B",data,native_crc(data))
    print("PASS",which)


if __name__=="__main__":
    a=argparse.ArgumentParser()
    a.add_argument("port")
    a.add_argument("group",choices=["check","char","bitmap","pace","live","cached","packed","bounds","text","image"])
    args=a.parse_args()
    link=Link(args.port)
    try:
        if args.group=="check": functional(link)
        elif args.group in ("text","image"): display(link,args.group)
        else: run(link,args.group)
    finally:
        link.usb.close()
