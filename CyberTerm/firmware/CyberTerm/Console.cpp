#include "ST7305_U8g2.h"
#include "Keyboard.h"
#include "Terminal.h"

static ST7305_U8g2 lcd(11,12,5,40,41);
static U8G2 *g;
static Terminal term;
static uint32_t shown[Terminal::rows][Terminal::cols];
static bool haveHost,dirty,barDirty,started;
static uint32_t lastFrame;
static uint8_t tx[128];
static size_t sent,used;

static void *allocate(size_t size,void*){return ps_calloc(1,size);}
static void release(void *ptr,void*){free(ptr);}
static VTermAllocatorFunctions allocator={allocate,release};

static void drawCell(int row,int col,uint32_t cell){
  if(!cell)return; // second half of a double-width glyph
  int x=8*col,y=row*16,w=(cell&Terminal::Wide)?16:8;
  bool inv=bool(cell&Terminal::Reverse)^bool(cell&Terminal::Cursor);
  uint32_t cp=cell&Terminal::Glyph;
  g->setDrawColor(inv);
  g->drawBox(x,y,w,16);
  g->setDrawColor(!inv);
  if(cp!=32){
    g->setClipWindow(x,y,x+w,y+16);
    g->setFont(w==16?u8g2_font_wqy16_t_gb2312:
              (cell&Terminal::Bold?u8g2_font_8x13B_tf:u8g2_font_8x13_tf));
    if(cp>65535 || !g->drawGlyph(x,y+(w==16?14:12),cp))
      g->drawFrame(x+1,y+2,w-2,12);
    g->setMaxClipWindow();
  }
  if(cell&Terminal::Underline)g->drawHLine(x,y+15,w);
}
static void render(){
  int cursor=term.cursor();
  // Physical X is reversed relative to logical Y with U8G2_R1.
  int left[18],right[18],span=0;
  for(int r=0;r<18;r++){
    left[r]=50;right[r]=0;
    for(int c=0;c<50;c++){
      uint32_t cell=term.cell(r,c);
      if(cell && cursor==r*50+c)cell|=Terminal::Cursor;
      if(shown[r][c]==cell)continue;
      shown[r][c]=cell;
      drawCell(r,c,cell);
      if(c<left[r])left[r]=c;
      right[r]=c+1;
    }
    if(right[r])span+=right[r]-left[r];
  }
  if(barDirty){
    g->setDrawColor(1);g->drawBox(0,288,400,12);
    g->setDrawColor(0);g->setFont(u8g2_font_6x10_tf);
    g->drawStr(3,298,haveHost?"CyberTerm  50x18":"CyberTerm  waiting for X5");
    g->drawStr(164,298,keyboardStatus());
    g->setDrawColor(1);
  }
  if(span>250)g->sendBuffer();
  else {
    for(int r=0;r<18;r++)if(right[r]){
      int first=(300-16*(r+1))/8;
      int end=(300-16*r+7)/8;
      g->updateDisplayArea(first,left[r],end-first,right[r]-left[r]);
    }
    if(barDirty)g->updateDisplayArea(0,0,2,50);
  }
  dirty=barDirty=false;
  lastFrame=millis();
}
static void input(unsigned id,const uint8_t *bytes,unsigned n){
  term.report(id,bytes,n);
}
static void transmit(){
  // Only terminal responses and HID keystrokes use CDC. Never send debug text.
  if(sent==used){
    if(!term.pending())return;
    used=term.read((char*)tx,sizeof tx);sent=0;
  }
  if(Serial.availableForWrite()>=int(used-sent)){
    sent+=Serial.write(tx+sent,used-sent);
    if(sent==used)memset(tx,0,sizeof tx);
  }
}
void startConsole(){
  Serial.setRxBufferSize(32768);
  Serial.setTxBufferSize(2048);
  Serial.begin(115200);
  Serial.setDebugOutput(false);
  Serial.setTxTimeoutMs(0);
  lcd.begin(0,U8G2_R1);
  g=lcd.getU8g2();g->clearBuffer();g->setFontMode(1);
  if(!psramFound() || ESP.getFreePsram()<256*1024){
    g->setFont(u8g2_font_10x20_tf);
    g->drawStr(12,140,"CyberTerm - check OPI PSRAM");
    g->sendBuffer();return;
  }
  term.begin(&allocator);
  startKeyboard();
  started=barDirty=true;
  render();
}
void pollConsole(){
  if(!started){delay(200);return;}
  if(pollKeyboard(input))barDirty=true;
  transmit();
  uint8_t chunk[256];
  for(unsigned i=0;i<12 && Serial.available()>0;i++){
    size_t n=Serial.read(chunk,sizeof chunk);
    if(!n || n>sizeof chunk)break;
    if(!haveHost)haveHost=barDirty=true;
    term.receive((char*)chunk,n);
    dirty=true;
    transmit();
  }
  if((dirty||barDirty) && millis()-lastFrame>=12)render();
  delay(1);
}
