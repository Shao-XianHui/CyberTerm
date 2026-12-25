from pathlib import Path
import re,io
from reportlab.pdfgen import canvas
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.pdfbase import pdfmetrics as fm
from reportlab.lib.colors import HexColor
from reportlab.lib.pagesizes import A4
from pypdf import PdfReader
root=Path(__file__).resolve().parent
for k,f in [('B','msyhbd.ttc'),('T','msyh.ttc')]:
 fm.registerFont(TTFont(k,'C:/Windows/Fonts/'+f,subfontIndex=0))
W,H=A4
m=43
width=W-2*m
ink='#152932'; muted='#52666C'; white='#FFFFFF'
def clean(t):return re.sub(r'\[([^\]]+)\]\([^)]+\)',r'\1',t)
def wrap(t,font,size,w):
 out=[];line=''
 for part in re.findall(r'[a-zA-Z0-9][a-zA-Z0-9_+.\-/]*|.',t):
  if line and fm.stringWidth(line+part,font,size)>w-5 and part not in '。，）》、”！？':out.append(line.rstrip());line=''
  if line or not part.isspace():line+=part
 if line:out.append(line)
 return out
def rect(x,y,w,h,col):
 c.setFillColor(HexColor(col));c.rect(x,H-y-h,w,h,fill=1,stroke=0)
def txt(x,y,t,font='T',sz=11,col=ink,right=False):
 c.setFont(font,sz);c.setFillColor(HexColor(col))
 if right:x-=fm.stringWidth(t,font,sz)
 c.drawString(x,H-y,t)
def layout(lines,size,draw):
 y=121
 while lines:
  t=lines.pop(0)
  if not t:continue
  if t.startswith('### '):
   if draw:txt(m,y+16,t[4:],'B',size+2,accent)
   y+=30
  elif t.startswith('|'):
   rows=[t]
   while lines and lines[0].startswith('|'):rows.append(lines.pop(0))
   rows.pop(1)
   rows=[[x.strip() for x in r.strip('|').split('|')] for r in rows]
   ratios={2:[.28,.72],3:[.24,.36,.40],4:[.26,.19,.28,.27]}[len(rows[0])]
   if tech and ind==0:ratios=[.23,.32,.45]
   if tech and ind==3:ratios=[.20,.40,.40]
   if tech and ind==5:ratios=[.245,.185,.29,.28]
   for n,row in enumerate(rows):
    ts=size-1.0; lh=ts*1.5; face='T' if n else 'B'
    cells=[wrap(a,face,ts,b*width-15) for a,b in zip(row,ratios)]
    h=max(map(len,cells))*lh+12
    if draw:
     rect(m,y,width,h,ink if not n else ('#F0F4F4' if n%2 else '#F9FAFA'))
     x=m
     for ls,b in zip(cells,ratios):
      for j,l in enumerate(ls):txt(x+8,y+6+ts+j*lh,l,face,ts,ink if n else white)
      x+=b*width
     rect(m,y+h-.5,width,.5,'#C8D6D6')
    y+=h
   y+=14
  else:
   lead=t.startswith('> ')
   fs=size+0.8 if lead else size
   font='B' if lead else 'T'
   ls=wrap(t[2:] if lead else t,font,fs,width-28 if lead else width)
   lh=fs*1.6
   if lead:
    if draw:rect(m,y,width,len(ls)*lh+17,tint);rect(m,y,3,len(ls)*lh+17,accent)
    y+=8
   if draw:
    for j,l in enumerate(ls):txt(m+14*lead,y+fs+j*lh,l,font,fs)
   y+=lh*len(ls)+11+lead*11
 return y
for tech,name in enumerate(['产品策划书','技术开发路线图']):
 accent,tint=('#00675E','#E6F3EE') if tech else ('#AE3C28','#FBEEE7')
 source=clean((root/(name+'.md')).read_text(encoding='utf-8-sig'))
 parts=source.split('\n## ')[1:]
 assert len(parts)==6
 pdf=root/(name+'.pdf')
 c=canvas.Canvas(str(pdf),pagesize=A4)
 c.setTitle('CyberTerm | '+name);c.setAuthor('CyberTerm')
 for ind,section in enumerate(parts):
  title,*lines=section.strip().splitlines()
  sz=12
  while layout(lines.copy(),sz,False)>785:sz-=.1
  assert sz>9.2
  c.bookmarkPage('p'+str(ind));c.addOutlineEntry(title,'p'+str(ind))
  rect(m,30,9,14,accent)
  txt(m+16,42,'CYBERTERM','Helvetica-Bold',14)
  txt(m+128,42,name,'B',10,muted)
  txt(W-m,42,'V0.2   /   2026.12.25','Courier-Bold',10,muted,True)
  rect(m,56,width,1,ink)
  txt(m,96,'%02d'%(ind+1),'Courier-Bold',21,accent)
  txt(m+42,96,title,'B',21)
  y=layout(lines.copy(),sz,True)
  rect(m,792,width,.6,'#B9C6C7')
  txt(m,811,'CYBERTERM    /    '+('ENGINEERING ROADMAP' if tech else 'PRODUCT PLAN'),'Courier-Bold',9,muted)
  txt(W-m,811,'%02d    /    06'%(ind+1),'Courier-Bold',10,accent,True)
  c.showPage()
  print(ind+1,round(sz,1),round(y))
 c.save()
 doc=PdfReader(pdf)
 assert all(part.splitlines()[0] in p.extract_text() for part,p in zip(parts,doc.pages))
