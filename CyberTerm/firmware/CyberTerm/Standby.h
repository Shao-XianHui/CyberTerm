#pragma once
#include <U8g2lib.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "Clock.h"
#include "Battery.h"

// Reflective LCD low-power Standby / Desk Clock renderer.
// Draws crisp geometric 7-segment digits using U8G2::drawBox (zero extra font Flash).
namespace Standby {
enum Style : uint8_t { DeskClock = 0, Blank = 1 };

static void drawDigit(U8G2 *g,int x,int y,int w,int h,int t,char ch){
  // Segments: 0=top, 1=top-right, 2=bot-right, 3=bot, 4=bot-left, 5=top-left, 6=mid
  static constexpr uint8_t mask[11]={
    0x3F, // 0
    0x06, // 1
    0x5B, // 2
    0x4F, // 3
    0x66, // 4
    0x6D, // 5
    0x7D, // 6
    0x07, // 7
    0x7F, // 8
    0x6F, // 9
    0x40  // '-'
  };
  uint8_t m=0;
  if(ch>='0' && ch<='9')m=mask[ch-'0'];
  else if(ch=='-')m=mask[10];
  int hh=h/2;
  int gap=2;
  if(m&0x01)g->drawBox(x+gap,y,w-2*gap,t);                          // top
  if(m&0x02)g->drawBox(x+w-t,y+gap,t,hh-gap);                       // top-right
  if(m&0x04)g->drawBox(x+w-t,y+hh+gap/2,t,h-hh-gap);                // bot-right
  if(m&0x08)g->drawBox(x+gap,y+h-t,w-2*gap,t);                      // bot
  if(m&0x10)g->drawBox(x,y+hh+gap/2,t,h-hh-gap);                    // bot-left
  if(m&0x20)g->drawBox(x,y+gap,t,hh-gap);                           // top-left
  if(m&0x40)g->drawBox(x+gap,y+hh-t/2,w-2*gap,t);                   // mid
}

static void drawBatteryIcon(U8G2 *g,int x,int y,int pct){
  g->drawFrame(x,y,24,11);
  g->drawBox(x+24,y+3,2,5);
  int fill=(pct<0?0:pct>100?100:pct)*20/100;
  if(fill>0)g->drawBox(x+2,y+2,fill,7);
}

inline void draw(U8G2 *g,uint8_t style,bool locked,bool sshActive,
                 const char *wifiText,const char *inputText,const char *ver){
  g->clearBuffer();
  g->setDrawColor(1);
  const char *clk=Clock::text();
  if(style==Blank){
    // Minimalist low-distraction standby screen.
    g->setFont(u8g2_font_8x13_tf);
    const char *msg=locked?"CyberTerm  [LOCKED]":"CyberTerm  Standby";
    g->drawStr((400-g->getStrWidth(msg))/2,138,msg);
    char sub[48];
    if(Battery::available())
      snprintf(sub,sizeof sub,"%s   Bat %d%%%s",clk,Battery::percent(),sshActive?"   SSH live":"");
    else
      snprintf(sub,sizeof sub,"%s%s",clk,sshActive?"   SSH live":"");
    g->setFont(u8g2_font_6x10_tf);
    g->drawStr((400-g->getStrWidth(sub))/2,162,sub);
    g->sendBuffer();
    return;
  }

  // Desk Clock mode: outer frame + subtle top status + big geometric HH:MM + date + bottom bar.
  g->drawFrame(8,8,384,284);
  g->setFont(u8g2_font_6x10_tf);
  char topL[40];
  snprintf(topL,sizeof topL,"CyberTerm %s%s",ver,sshActive?"  [SSH LIVE]":"");
  g->drawStr(20,26,topL);
  if(locked){
    g->drawBox(242,15,54,14);
    g->setDrawColor(0);
    g->drawStr(248,25,"LOCKED");
    g->setDrawColor(1);
  }
  if(Battery::available()){
    drawBatteryIcon(g,312,16,Battery::percent());
    char bp[8];snprintf(bp,sizeof bp,"%d%%",Battery::percent());
    g->drawStr(344,25,bp);
  }
  g->drawHLine(16,36,368);

  // Big geometric HH:MM centered at y=74..176 (height 102, digit width 56, thickness 11).
  int dw=56,dh=102,dt=11,sp=16,colW=20;
  int totalW=dw*4+sp*2+colW+sp*2;
  int sx=(400-totalW)/2;
  int sy=72;
  drawDigit(g,sx,sy,dw,dh,dt,clk[0]);
  drawDigit(g,sx+dw+sp,sy,dw,dh,dt,clk[1]);
  int cx=sx+dw*2+sp*2+colW/2-5;
  g->drawBox(cx,sy+26,10,12);
  g->drawBox(cx,sy+64,10,12);
  int rx=sx+dw*2+sp*3+colW;
  drawDigit(g,rx,sy,dw,dh,dt,clk[3]);
  drawDigit(g,rx+dw+sp,sy,dw,dh,dt,clk[4]);

  // Date & weekday line (if NTP synced).
  struct tm t{};
  char dateLine[48];
  if(Clock::currentLocal(t)){
    static const char *const wday[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    snprintf(dateLine,sizeof dateLine,"%04d-%02d-%02d   %s",
             t.tm_year+1900,t.tm_mon+1,t.tm_mday,
             (t.tm_wday>=0 && t.tm_wday<7)?wday[t.tm_wday]:"");
  }else{
    snprintf(dateLine,sizeof dateLine,"Waiting for NTP sync...");
  }
  g->setFont(u8g2_font_8x13B_tf);
  g->drawStr((400-g->getStrWidth(dateLine))/2,208,dateLine);

  // Connection summary + wake hint.
  g->drawHLine(16,246,368);
  g->setFont(u8g2_font_6x10_tf);
  g->drawStr(20,264,inputText);
  g->drawStr(380-g->getStrWidth(wifiText),264,wifiText);
  const char *wake=locked?"Any key to unlock":"Any key to wake";
  g->drawStr((400-g->getStrWidth(wake))/2,282,wake);
  g->sendBuffer();
}
}
