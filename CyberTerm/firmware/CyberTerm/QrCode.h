#pragma once
#include <cstdint>
#include <cstring>

// Compact ISO/IEC 18004 QR Code encoder (Byte mode, ECC Level L, Versions 1..8).
// Capacity up to 192 bytes (Version 8-L), ample for ssh-ed25519 public keys (~90 B).
namespace QrCode {
struct Matrix {
  int size=0; // 21..49
  uint8_t mod[49][49]{};
  uint8_t func[49][49]{};
  bool get(int x,int y)const{return x>=0 && y>=0 && x<size && y<size && mod[y][x];}
};

namespace detail {
struct Spec { uint8_t ver,dataCw,ecPerBlock,blocks,align; };
// ECC Level L parameters for Versions 1..8 (ISO/IEC 18004 Table 9).
static constexpr Spec specs[]={
  {1,  19,  7, 1,  0},
  {2,  34, 10, 1, 18},
  {3,  55, 15, 1, 22},
  {4,  80, 20, 1, 26},
  {5, 108, 26, 1, 30},
  {6, 136, 18, 2, 34},
  {7, 156, 20, 2, 22}, // alignment at 6,22,38
  {8, 194, 24, 2, 24}, // alignment at 6,24,42
};
inline uint8_t gfMul(uint8_t a,uint8_t b){
  uint8_t r=0;
  for(int i=0;i<8;i++){
    if(b&1)r^=a;
    bool hi=(a&0x80)!=0;
    a<<=1;
    if(hi)a^=0x1D;
    b>>=1;
  }
  return r;
}
inline void rsCompute(const uint8_t *data,int len,int ecLen,uint8_t *out){
  uint8_t gen[30]{};
  gen[ecLen-1]=1;
  uint8_t root=1;
  for(int i=0;i<ecLen;i++){
    for(int j=0;j<ecLen;j++){
      gen[j]=gfMul(gen[j],root);
      if(j+1<ecLen)gen[j]^=gen[j+1];
    }
    root=gfMul(root,2);
  }
  memset(out,0,ecLen);
  for(int i=0;i<len;i++){
    uint8_t factor=data[i]^out[0];
    memmove(out,out+1,ecLen-1);
    out[ecLen-1]=0;
    for(int j=0;j<ecLen;j++)out[j]^=gfMul(gen[j],factor);
  }
}
inline void setFunc(Matrix &m,int x,int y,bool dark){
  m.mod[y][x]=dark?1:0;
  m.func[y][x]=1;
}
inline void drawFinder(Matrix &m,int cx,int cy){
  for(int dy=-4;dy<=4;dy++)for(int dx=-4;dx<=4;dx++){
    int x=cx+dx,y=cy+dy;
    if(x<0 || y<0 || x>=m.size || y>=m.size)continue;
    int d=(dx<0?-dx:dx)>(dy<0?-dy:dy)?(dx<0?-dx:dx):(dy<0?-dy:dy);
    setFunc(m,x,y,d!=2 && d!=4);
  }
}
inline void drawAlign(Matrix &m,int cx,int cy){
  for(int dy=-2;dy<=2;dy++)for(int dx=-2;dx<=2;dx++){
    int d=(dx<0?-dx:dx)>(dy<0?-dy:dy)?(dx<0?-dx:dx):(dy<0?-dy:dy);
    setFunc(m,cx+dx,cy+dy,d!=1);
  }
}
inline void drawFormat(Matrix &m,int mask){
  uint32_t data=(1u<<3)|uint32_t(mask); // Level L = 01
  uint32_t rem=data;
  for(int i=0;i<10;i++)rem=(rem<<1)^((rem>>9)*0x537u);
  uint32_t bits=((data<<10)|rem)^0x5412u;
  for(int i=0;i<=5;i++)setFunc(m,8,i,(bits>>i)&1);
  setFunc(m,8,7,(bits>>6)&1);
  setFunc(m,8,8,(bits>>7)&1);
  setFunc(m,7,8,(bits>>8)&1);
  for(int i=9;i<15;i++)setFunc(m,14-i,8,(bits>>i)&1);
  for(int i=0;i<8;i++)setFunc(m,m.size-1-i,8,(bits>>i)&1);
  for(int i=8;i<15;i++)setFunc(m,8,m.size-15+i,(bits>>i)&1);
  setFunc(m,8,m.size-8,true);
}
inline void drawVersion(Matrix &m,int ver){
  if(ver<7)return;
  uint32_t rem=ver;
  for(int i=0;i<12;i++)rem=(rem<<1)^((rem>>11)*0x1F25u);
  uint32_t bits=(uint32_t(ver)<<12)|rem;
  for(int i=0;i<18;i++){
    bool dark=((bits>>i)&1)!=0;
    int a=m.size-11+i%3,b=i/3;
    setFunc(m,a,b,dark);
    setFunc(m,b,a,dark);
  }
}
inline bool maskBit(int mask,int x,int y){
  switch(mask){
    case 0:return (x+y)%2==0;
    case 1:return y%2==0;
    case 2:return x%3==0;
    case 3:return (x+y)%3==0;
    case 4:return (y/2+x/3)%2==0;
    case 5:return (x*y)%2+(x*y)%3==0;
    case 6:return ((x*y)%2+(x*y)%3)%2==0;
    default:return ((x+y)%2+(x*y)%3)%2==0;
  }
}
inline int penalty(const Matrix &m){
  int score=0;
  for(int y=0;y<m.size;y++){
    int run=1;
    for(int x=1;x<m.size;x++){
      if(m.mod[y][x]==m.mod[y][x-1])++run;
      else{if(run>=5)score+=run-2;run=1;}
    }
    if(run>=5)score+=run-2;
  }
  for(int x=0;x<m.size;x++){
    int run=1;
    for(int y=1;y<m.size;y++){
      if(m.mod[y][x]==m.mod[y-1][x])++run;
      else{if(run>=5)score+=run-2;run=1;}
    }
    if(run>=5)score+=run-2;
  }
  for(int y=0;y<m.size-1;y++)for(int x=0;x<m.size-1;x++){
    uint8_t v=m.mod[y][x];
    if(v==m.mod[y][x+1] && v==m.mod[y+1][x] && v==m.mod[y+1][x+1])score+=3;
  }
  return score;
}
} // namespace detail

inline bool encode(const char *text,Matrix &out){
  if(!text || !*text)return false;
  size_t len=strlen(text);
  const detail::Spec *sp=nullptr;
  for(const auto &s:detail::specs){
    if(len+2<=s.dataCw){sp=&s;break;}
  }
  if(!sp)return false;
  // Build data codewords: 4-bit mode (0100), 8-bit length, payload, terminator, pad.
  uint8_t cw[200]{};
  int bitPos=0;
  auto pushBits=[&](uint32_t val,int n){
    for(int i=n-1;i>=0;i--){
      if((val>>i)&1)cw[bitPos>>3]|=uint8_t(1u<<(7-(bitPos&7)));
      ++bitPos;
    }
  };
  pushBits(0x4,4);
  pushBits(uint32_t(len),8);
  for(size_t i=0;i<len;i++)pushBits(uint8_t(text[i]),8);
  int capBits=sp->dataCw*8;
  int term=capBits-bitPos;
  if(term>4)term=4;
  pushBits(0,term);
  while(bitPos&7)pushBits(0,1);
  int idx=bitPos>>3;
  for(uint8_t pad=0xEC;idx<sp->dataCw;pad=pad==0xEC?0x11:0xEC)cw[idx++]=pad;

  // Split into blocks, compute RS ECC, and interleave.
  uint8_t finalCw[260]{};
  int finalLen=0;
  int bData=sp->dataCw/sp->blocks;
  uint8_t ec[2][30]{};
  for(int b=0;b<sp->blocks;b++){
    detail::rsCompute(cw+b*bData,bData,sp->ecPerBlock,ec[b]);
  }
  for(int i=0;i<bData;i++)for(int b=0;b<sp->blocks;b++)finalCw[finalLen++]=cw[b*bData+i];
  for(int i=0;i<sp->ecPerBlock;i++)for(int b=0;b<sp->blocks;b++)finalCw[finalLen++]=ec[b][i];

  // Populate function patterns.
  memset(&out,0,sizeof out);
  out.size=17+sp->ver*4;
  for(int i=0;i<out.size;i++){
    detail::setFunc(out,6,i,(i&1)==0);
    detail::setFunc(out,i,6,(i&1)==0);
  }
  detail::drawFinder(out,3,3);
  detail::drawFinder(out,out.size-4,3);
  detail::drawFinder(out,3,out.size-4);
  if(sp->ver>=2){
    int pos[3]={6,sp->align,out.size-7};
    int count=sp->ver>=7?3:2;
    for(int i=0;i<count;i++)for(int j=0;j<count;j++){
      if((i==0 && j==0)||(i==0 && j==count-1)||(i==count-1 && j==0))continue;
      detail::drawAlign(out,pos[i],pos[j]);
    }
  }
  detail::drawFormat(out,0);
  detail::drawVersion(out,sp->ver);

  // Place data + ECC bits in standard upward/downward zigzag.
  int bi=0,totalBits=finalLen*8;
  bool upward=true;
  for(int right=out.size-1;right>=1;right-=2){
    if(right==6)right=5;
    for(int step=0;step<out.size;step++){
      int y=upward?(out.size-1-step):step;
      for(int dx=0;dx<2;dx++){
        int x=right-dx;
        if(out.func[y][x])continue;
        bool dark=bi<totalBits && ((finalCw[bi>>3]>>(7-(bi&7)))&1);
        out.mod[y][x]=dark?1:0;
        ++bi;
      }
    }
    upward=!upward;
  }

  // Pick the lowest-penalty mask among masks 0..7.
  int bestMask=0,bestScore=1<<30;
  for(int m=0;m<8;m++){
    for(int y=0;y<out.size;y++)for(int x=0;x<out.size;x++)
      if(!out.func[y][x] && detail::maskBit(m,x,y))out.mod[y][x]^=1;
    detail::drawFormat(out,m);
    int sc=detail::penalty(out);
    if(sc<bestScore){bestScore=sc;bestMask=m;}
    for(int y=0;y<out.size;y++)for(int x=0;x<out.size;x++)
      if(!out.func[y][x] && detail::maskBit(m,x,y))out.mod[y][x]^=1;
  }
  for(int y=0;y<out.size;y++)for(int x=0;x<out.size;x++)
    if(!out.func[y][x] && detail::maskBit(bestMask,x,y))out.mod[y][x]^=1;
  detail::drawFormat(out,bestMask);
  return true;
}
}
