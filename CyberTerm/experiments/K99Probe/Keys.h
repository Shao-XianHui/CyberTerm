#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// US HID keyboard usages. A repeated notification is not a second key press.
struct Keys {
  uint8_t previous[8]{};
  bool caps=false;
  unsigned count=0;
  char last[48]="Press a key";
  char text[39]{};

  static const char *label(uint8_t k) {
    switch(k) {
      case 40:return "Enter"; case 41:return "Esc"; case 42:return "Backspace";
      case 43:return "Tab"; case 44:return "Space"; case 57:return "Caps Lock";
      case 70:return "Print Screen"; case 71:return "Scroll Lock"; case 72:return "Pause";
      case 73:return "Insert"; case 74:return "Home"; case 75:return "Page Up";
      case 76:return "Delete"; case 77:return "End"; case 78:return "Page Down";
      case 79:return "Right"; case 80:return "Left"; case 81:return "Down";
      case 82:return "Up"; case 83:return "Num Lock"; case 88:return "Keypad Enter";
      case 101:return "Menu"; default:return nullptr;
    }
  }
  static char ascii(uint8_t k,bool shift,bool capsOn) {
    if(k>=4 && k<=29) return (shift!=capsOn?'A':'a')+k-4;
    if(k>=30 && k<=39) return (shift?"!@#$%^&*()":"1234567890")[k-30];
    if(k>=44 && k<=56) return (shift?" _+{}|~:\"~<>?":" -=[]\\#;'`,./")[k-44];
    if(k>=84 && k<=87) return "/*-+"[k-84];
    if(k>=89 && k<=99) return "1234567890."[k-89];
    return 0;
  }
  static void prefix(char *out,uint8_t m) {
    snprintf(out,32,"%s%s%s%s",m&0x11?"Ctrl+":"",m&0x22?"Shift+":"",
             m&0x44?"Alt+":"",m&0x88?"Win+":"");
  }
  void press(uint8_t k,uint8_t mod) {
    count++;
    if(k==57) caps=!caps;
    char pre[32],name[20];
    prefix(pre,mod);
    char c=ascii(k,mod&0x22,caps);
    const char *known=label(k);
    if(known) snprintf(name,sizeof name,"%s",known);
    else if(k>=58 && k<=69) snprintf(name,sizeof name,"F%d",k-57);
    else if(c) snprintf(name,sizeof name,"%c",c);
    else snprintf(name,sizeof name,"HID 0x%02X",k);
    snprintf(last,sizeof last,"%s%s",pre,name);
    size_t n=strlen(text);
    if(k==42 && n) text[n-1]=0;
    else if(k==41 || k==40 || k==88) text[0]=0;
    else if(c && !(mod&0xdd)) {
      if(n==38) {memmove(text,text+1,37);n--;}
      text[n]=c;text[n+1]=0;
    }
  }
  bool feed(const uint8_t *p,size_t len) {
    if(len==9) {p++;len--;}
    if(len!=8 || p[1]!=0) return false;
    for(int i=2;i<8;i++) if(p[i] && p[i]<4) return false;
    if(p[0] && p[0]!=previous[0]) {
      prefix(last,p[0]);last[strlen(last)-1]=0;
    }
    for(int i=2;i<8;i++)
      if(p[i] && !memchr(previous+2,p[i],6) && !memchr(p+2,p[i],i-2))
        press(p[i],p[0]);
    memcpy(previous,p,8);
    return true;
  }
};
