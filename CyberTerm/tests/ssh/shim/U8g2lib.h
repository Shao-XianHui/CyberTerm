#pragma once
#include <vector>
struct u8g2_cb_t {};
struct u8x8_t {};
constexpr auto U8G2_R0=nullptr,U8G2_R1=nullptr;
enum {u8g2_font_8x13B_tf,u8g2_font_8x13_tf,u8g2_font_wqy16_t_gb2312,u8g2_font_6x10_tf,u8g2_font_10x20_tf,u8g2_font_logisoso32_tf};
class U8G2{
public:
 struct Area { int x,y,w,h; };
 std::string text;
 std::vector<Area> areas;
 void clearBuffer(){text.clear();areas.clear();}
 void setFont(int){}
 void setFontMode(int){}
 int drawGlyph(int,int,int){return 1;}
 void updateDisplayArea(int x,int y,int w,int h){areas.push_back({x,y,w,h});}
 int getStrWidth(const char *s){return 8*strlen(s);}
 void drawBox(int,int,int,int){}
 void drawFrame(int,int,int,int){}
 void drawStr(int,int,const char *s){text+=s;}
 void drawUTF8(int,int,const char *s){text+=s;}
 void drawHLine(int,int,int){}
 void setClipWindow(int,int,int,int){}
 void setMaxClipWindow(){}
 void setDrawColor(int){}
 void sendBuffer(){}
};
