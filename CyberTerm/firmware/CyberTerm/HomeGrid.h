#pragma once
#include "Display.h"
#include "TextRenderer.h"
#include "src/modules/Applications.h"

namespace CT::HomeGrid {
// Shortcuts reuse existing menu actions. They do not allocate buffer IDs.
enum class Icon {Tty,Ssh,Shell,Settings,Sessions,Wifi,Bluetooth,Info,
                 Power,Language,Saved,Key,Tutor,Help,Intro,Version};
struct Tile {Icon icon;I18n::TextId title;const char *command;};
using Id=I18n::TextId;
inline constexpr Tile tiles[]={
  {Icon::Tty,Id::HomeTty,Apps::item(0)->menuCommand},
  {Icon::Ssh,Id::HomeSsh,Apps::item(1)->menuCommand},
  {Icon::Shell,Id::HomeShell,Apps::item(2)->menuCommand},
  {Icon::Settings,Id::HomeSettings,nullptr},
  {Icon::Sessions,Id::GridSessions,"b"},
  {Icon::Wifi,Id::GridWifi,"wifi"},
  {Icon::Bluetooth,Id::GridBluetooth,"bt"},
  {Icon::Info,Id::GridInfo,"info"},
  {Icon::Power,Id::GridPower,nullptr},
  {Icon::Language,Id::GridLanguage,nullptr},
  {Icon::Saved,Id::GridSaved,"wifi"},
  {Icon::Key,Id::GridKey,"key"},
  {Icon::Tutor,Id::GridTutor,"tutor"},
  {Icon::Help,Id::GridHelp,"help"},
  {Icon::Intro,Id::GridIntro,"intro"},
  {Icon::Version,Id::VersionTitle,"version"}
};
inline constexpr int columns=4,perPage=8,count=sizeof tiles/sizeof *tiles;
inline constexpr int pages=(count+perPage-1)/perPage;
constexpr int first(int index){return index/perPage*perPage;}
constexpr int cx(int index){return 50+100*(index%columns);}
constexpr int top(int index){return 44+120*((index%perPage)/columns);}
inline int hit(int selected,int x,int y){
  if(x<0 || x>=400)return -1;
  int i=first(selected)+x/100+(y>=top(columns)-8?columns:0);
  if(i>=count || x<cx(i)-46 || x>=cx(i)+46 || y<top(i)-8 || y>=top(i)+96)return -1;
  return i;
}
inline int turn(int index,int delta){
  int next=index+delta*perPage;
  if(next<0 || first(index)+delta*perPage>=count)return index;
  return next<count?next:count-1;
}

// White strokes on a 64 px ink tile. A white rim keeps each accent
// legible even on the monochrome display.
inline void symbol(U8G2 *g,int x,int y,Icon type){
  g->setDrawColor(1);g->drawRBox(x,y,64,64,13);
  g->setDrawColor(0);
  auto box=[&](int a,int b,int w,int h){g->drawBox(x+a,y+b,w,h);};
  auto dot=[&](int a,int b,int r){g->drawDisc(x+a,y+b,r);};
  auto ring=[&](int a,int b,int r){
    dot(a,b,r);g->setDrawColor(1);dot(a,b,r-3);g->setDrawColor(0);
  };
  auto pin=[&](int a,int b){
    dot(a,b,6);g->setDrawColor(1);dot(a,b,4);
    Display::accent(x+a-4,y+b-4,9,9);g->setDrawColor(0);
  };
  auto stroke=[&](int a,int b,int c,int d){
    for(int n=-1;n<=1;n++){
      g->drawLine(x+a+n,y+b,x+c+n,y+d);
      g->drawLine(x+a,y+b+n,x+c,y+d+n);
    }
  };
  auto frame=[&](int a,int b,int w,int h){
    for(int n=0;n<3;n++)g->drawRFrame(x+a+n,y+b+n,w-2*n,h-2*n,5-n);
  };
  auto prompt=[&](){stroke(19,24,27,32);stroke(27,32,19,40);box(31,38,13,3);};
  switch(type){
    case Icon::Tty:
      frame(10,12,44,36);box(29,48,6,4);box(21,52,22,3);prompt();break;
    case Icon::Ssh:
      frame(10,11,33,25);g->setDrawColor(1);box(19,25,37,29);g->setDrawColor(0);
      frame(21,27,33,25);pin(38,39);break;
    case Icon::Shell:
      frame(9,12,46,40);box(11,20,42,2);dot(16,17,1);dot(21,17,1);
      stroke(19,28,26,35);stroke(26,35,19,42);box(31,40,12,3);break;
    case Icon::Settings:
      for(int i=0;i<3;i++){box(12,17+i*14,40,3);pin(i==1?41:23,18+i*14);}break;
    case Icon::Sessions:
      frame(11,12,42,28);box(15,44,34,3);box(20,51,24,3);pin(32,26);break;
    case Icon::Wifi:
      g->setClipWindow(x+6,y+10,x+58,y+48);
      for(int r=13;r<=33;r+=10){
        for(int n=0;n<4;n++)g->drawCircle(x+32,y+48,r-n);
      }
      g->setDrawColor(1);
      for(int j=0;j<64;j++){
        int half=j<48?48-j:0;
        if(half<32){box(0,j,32-half,1);box(32+half,j,32-half,1);}
      }
      g->setMaxClipWindow();g->setDrawColor(0);pin(32,48);break;
    case Icon::Bluetooth:
      stroke(30,10,30,54);stroke(30,10,45,23);stroke(45,23,17,43);
      stroke(30,54,45,41);stroke(45,41,17,21);break;
    case Icon::Info:
      ring(32,32,22);box(30,29,4,16);box(26,29,6,3);box(25,44,14,3);pin(32,20);break;
    case Icon::Power:
      ring(32,34,20);g->setDrawColor(1);box(25,10,15,14);g->setDrawColor(0);
      box(30,10,5,24);break;
    case Icon::Language:
      ring(32,32,22);box(12,30,41,3);
      for(int d=-1;d<=1;d+=2){
        stroke(32,11,32+d*9,23);stroke(32+d*9,23,32+d*9,41);stroke(32+d*9,41,32,53);
      }break;
    case Icon::Saved:
      frame(14,11,36,42);box(22,20,20,3);box(22,28,20,3);
      stroke(23,39,29,44);stroke(29,44,41,35);break;
    case Icon::Key:
      ring(23,24,12);stroke(31,32,50,51);stroke(40,41,47,34);stroke(46,47,53,40);break;
    case Icon::Tutor:
      frame(10,15,44,35);box(31,16,3,33);
      for(int j=0;j<3;j++){box(16,23+7*j,11,2);box(38,23+7*j,10,2);}break;
    case Icon::Help:
      ring(32,32,22);ring(32,25,8);g->setDrawColor(1);box(23,25,9,10);
      g->setDrawColor(0);box(30,31,4,6);pin(32,44);break;
    case Icon::Intro:
      frame(11,11,42,42);prompt();pin(49,15);break;
    case Icon::Version:
      stroke(12,16,34,16);stroke(34,16,54,36);stroke(54,36,36,54);
      stroke(36,54,12,30);stroke(12,30,12,16);pin(23,25);break;
  }
  g->setDrawColor(1);
}
inline void draw(U8G2 *g,int selected){
  for(int i=first(selected);i<count && i<first(selected)+perPage;i++){
    int x=cx(i),y=top(i);
    symbol(g,x-32,y,tiles[i].icon);
    bool active=i==selected;
    g->setFont(active?u8g2_font_8x13B_tf:u8g2_font_8x13_tf);
    const char *title=I18n::tr(tiles[i].title);
    int width=Text::width(g,title);
    if(active){
      for(int n=0;n<2;n++)g->drawRFrame(x-37+n,y-5+n,74-2*n,74-2*n,17-n);
      Display::accent(x-37,y-5,74,5);
      g->drawRBox(x-46,y+73,92,23,5);g->setDrawColor(0);
    }
    Text::draw(g,x-width/2,y+89,title,88);g->setDrawColor(1);
  }
  for(int p=0;p<pages;p++){
    int x=200+16*p-8*(pages-1);
    if(p==selected/perPage){
      g->drawRBox(x-5,271,11,6,3);Display::accent(x-5,271,11,6);
    }else g->drawCircle(x,274,2);
  }
}
}
