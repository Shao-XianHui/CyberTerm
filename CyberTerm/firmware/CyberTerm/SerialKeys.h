#pragma once
#include <stdint.h>

// PuTTY Serial, ESC [n~ or Xterm R6. Convert to the same usage/modifier
// convention as the HID keyboard. No line buffer or local echo.
class SerialKeys {
  using Sink=bool (*)(uint8_t,uint8_t,char);
  enum State { Plain, Esc, CSI, SS3, Ignore } state=Plain;
  uint32_t last=0;
  unsigned arg=0;
  bool cr=false;
  static uint8_t usage(char c){
    if(c>='a' && c<='z')return 4+c-'a';
    if(c>='A' && c<='Z')return 4+c-'A';
    if(c>='1' && c<='9')return 30+c-'1';
    return c=='0'?39:0;
  }
  uint8_t special(uint8_t c) const {
    if(c=='~' && state==CSI){
      static const uint8_t keys[]={
        0,74,73,76,77,75,78,74,77,0,0,58,59,60,61,62,0,63,64,65,66,67,0,68,69
      };
      return arg<sizeof keys?keys[arg]:0;
    }
    if(arg)return 0;
    switch(c){
      case 'A':return 82;
      case 'B':return 81;
      case 'C':return 79;
      case 'D':return 80;
      case 'H':return 74;
      case 'F':return 77;
      case 'Z':return 43; // Shift+Tab
      case 'P':case 'Q':case 'R':case 'S':return 58+c-'P';
      default:return 0;
    }
  }
public:
  void reset(){state=Plain;arg=0;cr=false;}
  void tick(uint32_t now,Sink sink){
    if(uint32_t(now-last)<45)return;
    if(state==Esc)sink(41,0,0);
    reset(); // discard incomplete CSI / SS3
  }
  void feed(uint8_t c,uint32_t now,Sink sink){
    tick(now,sink);last=now;
    bool pair=cr && c=='\n';
    cr=false;
    if(pair)return;
    if(state==Esc){
      if(c=='[' || c=='O'){state=c=='['?CSI:SS3;return;}
      // Preserve fast Esc followed by a command (e.g. vi Esc :).
      sink(41,0,0);state=Plain;
    }
    if(c==27){state=Esc;arg=0;return;}
    if(state!=Plain){
      if(c>=0x40 && c<=0x7e){
        uint8_t k=state==Ignore?0:special(c);
        reset();
        if(k)sink(k,c=='Z'?2:0,0);
      }else if(state==CSI && c>='0' && c<='9' && arg<100) arg=arg*10+c-'0';
      else state=Ignore; // consume unknown parameters through final byte
      return;
    }
    if(c==13 || c==10){cr=c==13;sink(40,0,0);}
    else if(c==8 || c==127)sink(42,0,0);
    else if(c==9)sink(43,0,0);
    else if(c<32)sink(c && c<=26?3+c:0,1,char('@'+c));
    else if(c<127)sink(usage(c),0,char(c));
  }
};
