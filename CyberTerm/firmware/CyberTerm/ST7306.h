#pragma once
#include <stdint.h>
#include <string.h>

class U8G2;
namespace CT::ST7306 {
U8G2 *begin();
// U8G2_R1 stores (x,y) at byte (x/8)*304 + (299-y), bit x%8.
// The BSP mirrors Y after packing. The buffer is already in that order.
constexpr int width=400, height=300, stride=304, stripeBytes=height*2;
constexpr int bufferBytes=stride*(width/8);
struct Ink {
  uint8_t bits[bufferBytes];
  void clear(){memset(bits,0,sizeof bits);}

  // Only recolor ink. White glyphs and cutouts remain white.
  void mark(int x,int y,int w,int h,bool red=true){
    if(x<0 || y<0 || w<=0 || h<=0 || x>width-w || y>height-h)return;
    while(w){
      const int offset=x%8, n=w<8-offset?w:8-offset;
      const uint8_t mask=((1u<<n)-1)<<offset;
      uint8_t *p=bits+(x/8)*stride+height-y-h;
      if(mask==0xff)memset(p,red?0xff:0,h);
      else for(int i=0;i<h;i++)p[i]=red?(p[i]|mask):(p[i]&~mask);
      w-=n;x+=n;
    }
  }
};

// Each stripe is eight logical columns, i.e. four native columns of
// 150 cells. Bits 7,6,3,2 select ink and 5,4,1,0 distinguish black/red.
inline void packStripe(uint8_t *out,const uint8_t *pixels,const uint8_t *red){
  // U8g2 puts the left pixel in bit 0, the panel puts it in bit 1.
  constexpr uint8_t pair[]={0,2,1,3};
  for(int shift=0;shift<8;shift+=2){
    for(int i=0;i<height;i+=2){
      const unsigned top=(pixels[i]>>shift)&3, bottom=(pixels[i+1]>>shift)&3;
      const unsigned accentTop=pair[top & (red[i]>>shift)];
      const unsigned accentBottom=pair[bottom & (red[i+1]>>shift)];
      *out++=((pair[top]<<6)|(pair[bottom]<<2)|0x33) ^ ((accentTop<<4)|accentBottom);
    }
  }
}

inline Ink *ink=nullptr;
} // namespace CT::ST7306
