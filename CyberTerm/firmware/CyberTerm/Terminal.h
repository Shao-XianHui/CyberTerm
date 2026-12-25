#pragma once
#include <stdint.h>
#include <string.h>
#include "src/vterm/vterm.h"

// All calls are made from the console task. No local echo or debug channel.
class Terminal {
public:
  static constexpr int rows=18, cols=50;
  enum : uint32_t { Wide=1UL<<21, Reverse=1UL<<22, Underline=1UL<<23,
                    Cursor=1UL<<24, Bold=1UL<<25, Glyph=Wide-1 };
  void begin(VTermAllocatorFunctions *allocator=nullptr){
    vt=vterm_new_with_allocator(rows,cols,allocator,nullptr);
    vterm_set_utf8(vt,1);
    screen=vterm_obtain_screen(vt);
    callbacks.settermprop=property;
    callbacks.damage=damage;
    vterm_screen_set_damage_merge(screen,VTERM_DAMAGE_ROW);
    vterm_screen_set_callbacks(screen,&callbacks,this);
    vterm_screen_enable_altscreen(screen,1);
    vterm_screen_reset(screen,1);
  }
  ~Terminal(){if(vt)vterm_free(vt);}
  void receive(const char* data,size_t len){
    // Bound libvterm's per-input temporary stack arrays on ESP32.
    while(len){
      size_t n=len>96?96:len;
      vterm_input_write(vt,data,n);
      len-=n;data+=n;
    }
    vterm_screen_flush_damage(screen);
  }
  size_t read(char *out,size_t n){return vterm_output_read(vt,out,n);}
  size_t pending() const{return vterm_output_get_buffer_current(vt);}
  int cursor() const {
    VTermPos p{};
    vterm_state_get_cursorpos(vterm_obtain_state(vt),&p);
    return visible?p.row*cols+p.col:-1;
  }
  uint32_t cell(int r,int col) const{
    VTermScreenCell c{};
    vterm_screen_get_cell(screen,VTermPos{r,col},&c);
    if(c.chars[0]==UINT32_MAX)return 0;
    return (c.chars[0]?c.chars[0]:32) | (c.width==2?Wide:0) |
      (c.attrs.reverse?Reverse:0) | (c.attrs.underline?Underline:0) |
      (c.attrs.bold?Bold:0);
  }
  // Consume row extents once per rendered frame, not per receive chunk.
  struct Span {
    uint8_t first=cols,end=0;
    void include(int left,int right){
      if(left<first)first=left;
      if(right>end)end=right;
    }
  };
  Span takeSpan(int row){
    Span span=changed[row];
    changed[row]=Span{};
    return span;
  }
  void clearKeys(){memset(held,0,sizeof held);caps=false;}
  // Route each new key exactly once, before it can enter either terminal.
  using LocalKey=bool (*)(uint8_t usage,uint8_t mods,char printable);
  void report(unsigned id,const uint8_t *p,unsigned n,LocalKey local=nullptr){
    if(!p){clearKeys();return;}
    if(id>=40)return;
    if(n==9){p++;n--;}
    if(n!=8 || p[1])return;
    for(int i=2;i<8;i++)if(p[i] && p[i]<4)return;
    for(int i=2;i<8;i++)
      if(p[i] && !memchr(held[id],p[i],6) && !memchr(p+2,p[i],i-2))
        press(p[i],p[0],local);
    memcpy(held[id],p+2,6);
  }
private:
  Span changed[rows];
  static int damage(VTermRect rect,void *ctx){
    auto &t=*static_cast<Terminal*>(ctx);
    // A wide glyph's width also depends on the adjacent continuation cell.
    int left=rect.start_col>0?rect.start_col-1:0;
    int right=rect.end_col<cols?rect.end_col+1:cols;
    for(int r=rect.start_row;r<rect.end_row && r<rows;r++)
      if(r>=0)t.changed[r].include(left,right);
    return 1;
  }
  VTerm *vt=nullptr;
  VTermScreen *screen=nullptr;
  VTermScreenCallbacks callbacks{};
  bool visible=true,caps=false;
  uint8_t held[40][6]{};
  static int property(VTermProp prop,VTermValue* value,void *ctx){
    if(prop==VTERM_PROP_CURSORVISIBLE)static_cast<Terminal*>(ctx)->visible=value->boolean;
    return 1;
  }
  void press(uint8_t k,uint8_t m,LocalKey local){
    if(m&0x88)return;
    bool shift=m&0x22;
    if(k==57){caps=!caps;return;}
    char c=0;
    if(k>=4 && k<=29)c=(shift!=caps?'A':'a')+k-4;
    if(k>=30 && k<=39)c=(shift?"!@#$%^&*()":"1234567890")[k-30];
    if(k>=44 && k<=56)c=(shift?" _+{}|~:\"~<>?":" -=[]\\#;'\x60,./")[k-44];
    if(k>=84 && k<=87)c="/*-+"[k-84];
    if(k>=89 && k<=99)c="1234567890."[k-89];
    if(local && local(k,m,c))return;
    sendKey(k,m,c);
  }
public:
  void sendKey(uint8_t k,uint8_t m,char c){
    bool shift=m&0x22,ctrl=m&0x11,alt=m&0x44;
    auto mods=VTermModifier((shift?VTERM_MOD_SHIFT:0)|(ctrl?VTERM_MOD_CTRL:0)|(alt?VTERM_MOD_ALT:0));
    static const VTermKey nav[]={VTERM_KEY_INS,VTERM_KEY_HOME,VTERM_KEY_PAGEUP,
      VTERM_KEY_DEL,VTERM_KEY_END,VTERM_KEY_PAGEDOWN,VTERM_KEY_RIGHT,
      VTERM_KEY_LEFT,VTERM_KEY_DOWN,VTERM_KEY_UP};
    VTermKey key=VTERM_KEY_NONE;
    if(k>=73 && k<=82)key=nav[k-73];
    if(k>=58 && k<=69)key=VTermKey(VTERM_KEY_FUNCTION(k-57));
    if(k==40 || k==88)key=VTERM_KEY_ENTER;
    if(k==41)key=VTERM_KEY_ESCAPE;
    if(k==42)key=VTERM_KEY_BACKSPACE;
    if(k==43)key=VTERM_KEY_TAB;
    if(key!=VTERM_KEY_NONE){vterm_keyboard_key(vt,key,mods);return;}
    if(!c)return;
    // Keep conventional TTY control bytes even when Shift or Caps is active.
    if(ctrl && ((k>=4 && k<=29) || (c>='@' && c<='_') || c==' '))c&=31;
    vterm_keyboard_unichar(vt,c,alt?VTERM_MOD_ALT:VTERM_MOD_NONE);
  }
};
