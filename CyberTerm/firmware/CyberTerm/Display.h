#pragma once
#include "src/config/Board.h"
#include "Terminal.h"
#include <U8g2lib.h>
#if CT_RLCD_42C
#include "ST7306.h"
#else
#include "ST7305_U8g2.h"
#endif

namespace CT::Display {
inline U8G2 *begin(){
#if CT_RLCD_42C
  return ST7306::begin();
#else
  static ST7305_U8g2 lcd(Board::sck,Board::mosi,Board::dc,Board::cs,Board::rst);
  return lcd.begin(0,U8G2_R1)?lcd.getU8g2():nullptr;
#endif
}

// Full-page transitions clear both planes. Incremental redraws must also
// explicitly remove any accent left by the previous contents of a cell.
inline void clear(U8G2 *g){
  g->clearBuffer();
#if CT_RLCD_42C
  ST7306::ink->clear();
#endif
}
#if CT_RLCD_42C
inline void accent(int x,int y,int w,int h,bool on=true){
  ST7306::ink->mark(x,y,w,h,on);
}
#else
inline void accent(int,int,int,int,bool=true){}
#endif
inline void splashPrompt(U8G2 *g){
#if CT_RLCD_42C
  // The icon is already solid ink. Tint only the strokes of >_ so the
  // surrounding box stays black and no white glyph cuts through the ink.
  for(int row=0;row<13;++row){
    int dx=row<=6 ? row : 12-row;
    accent(186+dx,87+row,3,1);
  }
  accent(195,102,10,2);
#else
  g->setDrawColor(0);
  g->setFont(u8g2_font_10x20_tf);
  g->drawStr(185,100,">_");
  g->setDrawColor(1);
#endif
}
inline void splashRule(U8G2 *g){
  g->drawHLine(141,192,118);
  accent(141,192,118,1);
}
inline void listFocus(int y){accent(8,y-15,6,21);}
inline void homeFocus(int y){accent(12,y,8,38);}
inline void confirmation(){accent(0,0,400,26);}
inline void lowBattery(int x,int width){accent(x,5,width,16);}
inline void terminalBattery(bool low){accent(320,1,32,10,low);}

inline bool cellInverse(int x,int y,int w,uint32_t cell){
  bool inv=bool(cell&Terminal::Reverse)^bool(cell&Terminal::Cursor);
#if CT_RLCD_42C
  inv^=bool(cell&Terminal::RedBg);
  accent(x,y,w,16,cell&(Terminal::RedFg|Terminal::RedBg|Terminal::Cursor));
#endif
  return inv;
}

// Console supplies logical half-open column spans. Only ST7305 needs
// their coordinates after the current row has been rendered.
struct Damage {
#if CT_RLCD_42C
  bool changed=false;
  void row(int,int first,int end){changed|=end>first;}
  void submit(U8G2 *g,bool bar) const {
    if(changed || bar)g->sendBuffer();
  }
#else
  struct Range {uint8_t first,end;};
  Range rows[Terminal::rows]{};
  unsigned span=0;
  void row(int r,int first,int end){
    if(end<=first)return;
    rows[r]={uint8_t(first),uint8_t(end)};
    span+=end-first;
  }
  void submit(U8G2 *g,bool bar) const {
    if(span>250){g->sendBuffer();return;}
    // R1 reverses logical Y along physical X. Each text row is two tiles.
    for(int r=0;r<Terminal::rows;++r){
      auto range=rows[r];
      if(range.end)g->updateDisplayArea(2*(Terminal::rows-1-r),range.first,2,range.end-range.first);
    }
    if(bar)g->updateDisplayArea(2*Terminal::rows,0,2,Terminal::cols);
  }
#endif
};
}
