#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
struct u8g2_cb_t {};
struct u8x8_t {};
constexpr auto U8G2_R0=nullptr,U8G2_R1=nullptr;
enum {u8g2_font_8x13B_tf,u8g2_font_8x13_tf,u8g2_font_wqy16_t_gb2312,u8g2_font_6x10_tf,u8g2_font_10x20_tf,u8g2_font_logisoso32_tf};
struct u8g2_t {int font=0;};
inline bool u8g2_IsGlyph(u8g2_t*,uint16_t cp){return cp!=0xfffd;}
inline int u8g2_GetGlyphWidth(u8g2_t *g,uint16_t cp){
  return cp>=128?16:g->font==u8g2_font_6x10_tf?6:g->font==u8g2_font_10x20_tf?10:8;
}
class U8G2{
public:
 u8g2_t state;
 u8g2_t *getU8g2(){return &state;}
 struct Area { int x,y,w,h; };
 std::string text;
 int charWidth=8;
 std::vector<Area> areas;
 void clearBuffer(){text.clear();areas.clear();}
 void setFont(int font){state.font=font;charWidth=u8g2_GetGlyphWidth(&state,'A');}
 void setFontMode(int){}
 int drawGlyph(int,int,int cp){
   if(cp<128)text+=char(cp);
   else{
     if(cp>=2048){text+=char(224|(cp>>12));text+=char(128|((cp>>6)&63));}
     else text+=char(192|(cp>>6));
     text+=char(128|(cp&63));
   }
   return u8g2_GetGlyphWidth(&state,cp);
 }
 void updateDisplayArea(int x,int y,int w,int h){areas.push_back({x,y,w,h});}
 int getStrWidth(const char *s){return charWidth*strlen(s);}
 void drawBox(int,int,int,int){}
 void drawRBox(int,int,int,int,int){}
 void drawRFrame(int,int,int,int,int){}
 void drawLine(int,int,int,int){}
 void drawCircle(int,int,int){}
 void drawDisc(int,int,int){}
 void drawFrame(int,int,int,int){}
 void drawStr(int,int,const char *s){text+=s;}
 void drawUTF8(int,int,const char *s){text+=s;}
 void drawHLine(int,int,int){}
 void setClipWindow(int,int,int,int){}
 void setMaxClipWindow(){}
 void setDrawColor(int){}
 unsigned frames=0;
 void sendBuffer(){++frames;}
};
