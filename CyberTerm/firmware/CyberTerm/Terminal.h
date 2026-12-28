#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "src/vterm/vterm.h"

// All calls are made from the console task. No local echo or debug channel.
class Terminal {
public:
  static constexpr int rows=18, cols=50, scrollMax=1000;
  enum : uint32_t { Wide=1UL<<21, Reverse=1UL<<22, Underline=1UL<<23,
                    Cursor=1UL<<24, Bold=1UL<<25, RedFg=1UL<<26, RedBg=1UL<<27, Glyph=Wide-1 };
  void begin(VTermAllocatorFunctions *allocator=nullptr){
    allocFn=allocator;
    vt=vterm_new_with_allocator(rows,cols,allocator,nullptr);
    vterm_set_utf8(vt,1);
    screen=vterm_obtain_screen(vt);
    callbacks.settermprop=property;
    callbacks.damage=damage;
    callbacks.sb_pushline=pushLine;
    vterm_screen_set_damage_merge(screen,VTERM_DAMAGE_ROW);
    vterm_screen_set_callbacks(screen,&callbacks,this);
    vterm_screen_enable_altscreen(screen,1);
    vterm_screen_reset(screen,1);
    size_t bytes=size_t(scrollMax)*cols*sizeof(uint32_t);
    scrollBuf=static_cast<uint32_t*>(allocator?allocator->malloc(bytes,nullptr):calloc(1,bytes));
    clearScrollback();
  }
  ~Terminal(){
    clearScrollback();
    if(scrollBuf){
      if(allocFn)allocFn->free(scrollBuf,nullptr);
      else free(scrollBuf);
      scrollBuf=nullptr;
    }
    if(vt)vterm_free(vt);
  }
  void clearScrollback(){
    if(scrollBuf)memset(scrollBuf,0,size_t(scrollMax)*cols*sizeof(uint32_t));
    sbHead=sbCount=scrollOff=0;
    scrollMode=false;
    clearSearch();
  }
  bool inAltScreen() const{return altScreen;}
  bool inScrollMode() const{return scrollMode;}
  int scrollTotal() const{return sbCount;}
  int scrollOffset() const{return scrollOff;}
  int searchCount() const{return searchMatches;}
  int searchPos() const{return searchIndex;}
  const char *searchQuery() const{return searchTerm;}
  void markAllDirty(){
    for(int r=0;r<rows;r++)changed[r].include(0,cols);
  }
  bool enterScroll(int initialLines=0){
    if(altScreen || !scrollBuf)return false;
    scrollMode=true;
    if(initialLines>0)scrollBy(initialLines);
    else markAllDirty();
    return true;
  }
  void exitScroll(){
    if(!scrollMode)return;
    scrollMode=false;
    scrollOff=0;
    clearSearch();
    markAllDirty();
  }
  void scrollBy(int delta){
    if(!scrollMode)return;
    int next=scrollOff+delta;
    if(next<0)next=0;
    if(next>sbCount)next=sbCount;
    if(next!=scrollOff){scrollOff=next;markAllDirty();}
  }
  void scrollTop(){scrollBy(sbCount);}
  void scrollBottom(){scrollBy(-scrollOff);}
  void clearSearch(){
    searchTerm[0]=0;searchLine=-1;searchCol=-1;searchLen=0;
    searchMatches=0;searchIndex=0;
  }
  bool searchOlder=false;
  bool search(const char *query,bool older=true,bool restart=true){
    if(!scrollMode || !query || !query[0]){clearSearch();markAllDirty();return false;}
    size_t qlen=strlen(query);
    if(qlen>=sizeof searchTerm)qlen=sizeof searchTerm-1;
    if(restart)searchOlder=older;
    memmove(searchTerm,query,qlen);searchTerm[qlen]=0;
    searchLen=int(qlen);
    int total=sbCount+rows;
    searchMatches=0;
    int anchor=restart?(sbCount-scrollOff+(older?rows-1:-1)):searchLine;
    int bestLine=-1,bestCol=-1,bestIdx=0;
    int wrapLine=-1,wrapCol=-1,wrapIdx=0;
    for(int v=0;v<total;v++){
      int col=findInVirtualLine(v,searchTerm,searchLen);
      if(col<0)continue;
      ++searchMatches;
      if(older){
        if(v<anchor || (restart && v==anchor)){bestLine=v;bestCol=col;bestIdx=searchMatches;}
        wrapLine=v;wrapCol=col;wrapIdx=searchMatches;
      }else{
        if(bestLine<0 && v>anchor){bestLine=v;bestCol=col;bestIdx=searchMatches;}
        if(wrapLine<0){wrapLine=v;wrapCol=col;wrapIdx=searchMatches;}
      }
    }
    if(bestLine<0){bestLine=wrapLine;bestCol=wrapCol;bestIdx=wrapIdx;}
    if(bestLine<0){
      searchLine=-1;searchCol=-1;searchIndex=0;markAllDirty();return false;
    }
    searchLine=bestLine;searchCol=bestCol;searchIndex=bestIdx;
    int targetTop=bestLine-rows/2;
    if(targetTop<0)targetTop=0;
    if(targetTop>sbCount)targetTop=sbCount;
    scrollOff=sbCount-targetTop;
    markAllDirty();
    return true;
  }
  uint32_t viewCell(int r,int col) const{
    if(!scrollMode)return cell(r,col);
    int v=sbCount-scrollOff+r;
    uint32_t val=virtualCell(v,col);
    if(val && searchLen>0 && v==searchLine && col>=searchCol && col<searchCol+searchLen)
      val^=Reverse;
    return val;
  }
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
    return packCell(c);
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
  void clearKeys(){memset(held,0,sizeof held);caps=false;stopRepeat();}
  void stopRepeat(){repKey=0;repMods=0;repArmed=false;repRepeating=false;repAt=0;}
  // Route each new key exactly once, before it can enter either terminal.
  using LocalKey=bool (*)(uint8_t usage,uint8_t mods,char printable);
  void report(unsigned id,const uint8_t *p,unsigned n,LocalKey local=nullptr){
    if(!p){clearKeys();return;}
    if(id>=40)return;
    if(n==9){p++;n--;}
    if(n!=8 || p[1])return;
    for(int i=2;i<8;i++)if(p[i] && p[i]<4)return;
    if(repArmed && id==repSource && !memchr(p+2,repKey,6))stopRepeat();
    for(int i=2;i<8;i++)
      if(p[i] && !memchr(held[id],p[i],6) && !memchr(p+2,p[i],i-2)){
        repeatEpoch=inputEpoch;
        press(p[i],p[0],local);
        if(repeatEpoch==inputEpoch && repeatable(p[i])){
          repKey=p[i];repMods=p[0];repSource=uint8_t(id);
          repArmed=true;repRepeating=false;repAt=0;
        }else stopRepeat();
      }
    memcpy(held[id],p+2,6);
  }
  // Input ownership may change while a key is down (e.g. o opens a form).
  // Never let held keys flow into the next field or remote session.
  inline static bool dispatchingRepeat=false;
  static void inputChanged(){++inputEpoch;}
  void tickRepeat(uint32_t nowMs,LocalKey local=nullptr){
    if(!repArmed || !repKey)return;
    if(repeatEpoch!=inputEpoch){stopRepeat();return;}
    if(!repAt){repAt=nowMs?nowMs:1;return;}
    uint32_t delay=repRepeating?45u:400u;
    if(uint32_t(nowMs-repAt)>=delay){
      repAt=nowMs?nowMs:1;
      repRepeating=true;
      dispatchingRepeat=true;
      press(repKey,repMods,local);
      dispatchingRepeat=false;
    }
  }
private:
  static bool repeatable(uint8_t k){
    return (k>=4 && k<=39) || k==42 || (k>=44 && k<=56) ||
           (k>=74 && k<=82) || (k>=84 && k<=99);
  }
  inline static uint32_t inputEpoch=0;
  uint32_t repeatEpoch=0;
  uint8_t repKey=0,repMods=0,repSource=0;
  bool repArmed=false,repRepeating=false;
  uint32_t repAt=0;
  VTermAllocatorFunctions *allocFn=nullptr;
  uint32_t *scrollBuf=nullptr;
  int sbHead=0,sbCount=0,scrollOff=0;
  bool scrollMode=false,altScreen=false;
  char searchTerm[33]{};
  int searchLine=-1,searchCol=-1,searchLen=0,searchMatches=0,searchIndex=0;
#if CT_RLCD_42C
  static bool red(const VTermColor &c){
    if(VTERM_COLOR_IS_DEFAULT_FG(&c) || VTERM_COLOR_IS_DEFAULT_BG(&c))return false;
    if(VTERM_COLOR_IS_INDEXED(&c)){
      unsigned index=c.indexed.idx;
      return index==1 || index==9 || (index>=52 && index<=196 && (index-16)%36==0);
    }
    return c.rgb.red>=128 && c.rgb.red>2*c.rgb.green && c.rgb.red>2*c.rgb.blue;
  }
#endif
  static uint32_t packCell(const VTermScreenCell &c){
    if(c.chars[0]==UINT32_MAX)return 0;
    return (c.chars[0]?c.chars[0]:32) | (c.width==2?Wide:0) |
#if CT_RLCD_42C
      (red(c.fg)?RedFg:0) | (red(c.bg)?RedBg:0) |
#endif
      (c.attrs.reverse?Reverse:0) | (c.attrs.underline?Underline:0) |
      (c.attrs.bold?Bold:0);
  }
  static int pushLine(int ncols,const VTermScreenCell *cells,void *ctx){
    auto &t=*static_cast<Terminal*>(ctx);
    if(!t.scrollBuf || t.altScreen)return 0;
    uint32_t *dst=t.scrollBuf+size_t(t.sbHead)*cols;
    int lim=ncols<cols?ncols:cols;
    for(int c=0;c<lim;c++)dst[c]=packCell(cells[c]);
    for(int c=lim;c<cols;c++)dst[c]=32;
    t.sbHead=(t.sbHead+1)%scrollMax;
    if(t.sbCount<scrollMax)++t.sbCount;
    if(t.scrollMode && t.scrollOff>0 && t.scrollOff<t.sbCount)++t.scrollOff;
    return 1;
  }
  uint32_t virtualCell(int v,int col) const{
    if(v<0 || col<0 || col>=cols)return 32;
    if(v<sbCount){
      int idx=(sbHead-sbCount+v+scrollMax)%scrollMax;
      return scrollBuf[size_t(idx)*cols+col];
    }
    int r=v-sbCount;
    if(r>=rows)return 32;
    return cell(r,col);
  }
  static char lowerAscii(uint32_t cp){
    if(cp>='A' && cp<='Z')return char(cp+32);
    return cp<128?char(cp):0;
  }
  int findInVirtualLine(int v,const char *q,int qlen) const{
    for(int c=0;c<=cols-qlen;c++){
      bool ok=true;
      for(int j=0;j<qlen;j++){
        uint32_t val=virtualCell(v,c+j);
        if(!val){ok=false;break;}
        char a=lowerAscii(val&Glyph);
        char b=lowerAscii(uint8_t(q[j]));
        if(!a || a!=b){ok=false;break;}
      }
      if(ok)return c;
    }
    return -1;
  }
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
    auto &t=*static_cast<Terminal*>(ctx);
    if(prop==VTERM_PROP_CURSORVISIBLE)t.visible=value->boolean;
    else if(prop==VTERM_PROP_ALTSCREEN){
      t.altScreen=value->boolean;
      if(t.altScreen && t.scrollMode)t.exitScroll();
    }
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
