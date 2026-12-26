#pragma once
#include <U8g2lib.h>
#include <stdint.h>
#include <string.h>

namespace CT::Text {
// The UI fonts have fixed ASCII advances. All non-ASCII glyphs use the
// same WenQuanYi face as terminal cells, independent of the UI language.
inline uint16_t next(const char *&p){
  unsigned cp=uint8_t(*p++);
  if(cp<128)return cp;
  if(cp<0xc2 || cp>0xf4)return '?';
  int n=cp<0xe0?1:cp<0xf0?2:3;
  cp&=0x3f>>n;
  for(int i=0;i<n;++i){
    if((uint8_t(*p)&0xc0)!=0x80)return '?';
    cp=(cp<<6)|(uint8_t(*p++)&63);
  }
  if(n==3 || (n==2 && cp<0x800) || (cp>=0xd800 && cp<=0xdfff))return '?';
  return uint16_t(cp);
}

// Render just one glyph into two tile rows. The terminal's 12px strip
// must not overwrite any of its 18 full-height rows.
#ifdef ARDUINO_ARCH_ESP32
inline void smallGlyph(U8G2 *g,int x,int y,uint16_t cp){
  u8g2_t glyph{};
  u8x8_display_info_t screen{};
  screen.tile_width=screen.tile_height=2;
  screen.pixel_width=screen.pixel_height=16;
  glyph.u8x8.display_info=&screen;
  uint8_t pixels[32]{};
  u8g2_SetupBuffer(&glyph,pixels,2,u8g2_ll_hvline_vertical_top_lsb,U8G2_R0);
  u8g2_SetFont(&glyph,u8g2_font_wqy16_t_gb2312);
  u8g2_DrawGlyph(&glyph,0,14,cp);
  for(int j=0;j<12;++j)for(int i=0;i<12;++i){
    // Area sample at a 4:3 ratio to retain single-pixel strokes.
    int sum=0;
    for(int b=0;b<4;++b){
      int row=(j*4+b)/3;
      for(int a=0;a<4;++a)
        sum+=(pixels[(row/8)*16+(i*4+a)/3]>>(row%8))&1;
    }
    if(sum>=6)g->drawPixel(x+i,y-10+j);
  }
}
#endif

// Never start a path suffix or end a printf precision inside a code point.
inline const char *boundary(const char *s){
  while((uint8_t(*s)&0xc0)==0x80)++s;
  return s;
}
inline int prefixBytes(const char *s,int maxBytes){
  if(int(strlen(s))<=maxBytes)return maxBytes;
  while(maxBytes && (uint8_t(s[maxBytes])&0xc0)==0x80)--maxBytes;
  return maxBytes;
}
inline int layout(U8G2 *g,const char *s,int x,int y,int limit,bool paint,bool compact,
                  const char **rest=nullptr){
  const auto font=g->getU8g2()->font;
  int used=0;
  while(*s && *s!='\n'){
    const char *start=s;
    uint16_t cp=next(s);
    bool wide=cp>=128;
    if(wide){
      g->setFont(u8g2_font_wqy16_t_gb2312);
      if(!u8g2_IsGlyph(g->getU8g2(),cp)){cp='?';wide=false;}
    }
    if(!wide)g->setFont(font);
    int step=wide && compact?12:u8g2_GetGlyphWidth(g->getU8g2(),cp);
    if(step<=0)continue;
    if(used+step>limit){s=start;break;}
    if(paint){
#ifdef ARDUINO_ARCH_ESP32
      if(wide && compact)smallGlyph(g,x+used,y,cp);
      else
#endif
      g->drawGlyph(x+used,y,cp);
    }
    used+=step;
  }
  g->setFont(font);
  if(rest)*rest=*s=='\n'?s+1:s;
  return used;
}
inline void wrapped(U8G2 *g,int x,int y,const char *s,int limit,int rows){
  for(int i=0;*s && i<rows;++i)
    layout(g,s,x,y+22*i,limit,true,false,&s);
}
inline int width(U8G2 *g,const char *s){
  for(const char *p=s;*p;++p)if(uint8_t(*p)>=128)return layout(g,s,0,0,32767,false,false);
  return g->getStrWidth(s);
}
inline void draw(U8G2 *g,int x,int y,const char *s,int limit=384,bool compact=false){
  const char *p=s;
  while(*p && uint8_t(*p)<128 && *p!='\n')++p;
  if(!*p && int(g->getStrWidth(s))<=limit){g->drawStr(x,y,s);return;}
  layout(g,s,x,y,limit,true,compact);
}
inline void small(U8G2 *g,int x,int y,const char *s,int limit){
  draw(g,x,y,s,limit,true);
}
}
