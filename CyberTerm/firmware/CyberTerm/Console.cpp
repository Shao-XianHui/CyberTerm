#include "TextRenderer.h"
#include "src/config/Board.h"
#include "src/services/I18n.h"
#if CT_RLCD_42C
#include "ST7306.h"
#else
#include "ST7305_U8g2.h"
static ST7305_U8g2 lcd(CT::Board::sck,CT::Board::mosi,CT::Board::dc,CT::Board::cs,CT::Board::rst);
#endif
#include "Keyboard.h"
#include "Terminal.h"
#include "Launcher.h"
#include "SerialKeys.h"

static U8G2 *g;
static Terminal term;
using DisplayRow = uint32_t[Terminal::cols];
static DisplayRow *shown;
static bool haveHost,dirty,barDirty,started;
static uint32_t lastFrame;
static uint8_t tx[128];
static size_t sent,used;
static constexpr uint8_t userKey=CT::Board::key; // active low
static SerialKeys pcKeys;

static void *allocate(size_t size,void*){return ps_calloc(1,size);}
static void release(void *ptr,void*){free(ptr);}
static VTermAllocatorFunctions allocator={allocate,release};

static void drawCell(int row,int col,uint32_t cell){
  if(!cell)return; // second half of a double-width glyph
  int x=8*col,y=12+row*16,w=(cell&Terminal::Wide)?16:8;
  bool inv=bool(cell&Terminal::Reverse)^bool(cell&Terminal::Cursor);
#if CT_RLCD_42C
  // White on red for a red background. Reverse and cursor still toggle contrast.
  inv^=bool(cell&Terminal::RedBg);
  CT::ST7306::ink->mark(x,y,w,16,cell&(Terminal::RedFg|Terminal::RedBg|Terminal::Cursor));
#endif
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
  static Launcher::View last=Launcher::Local;
  static Terminal *lastTerm=nullptr;
  auto view=Launcher::view();
  if(view==Launcher::Local){
    Launcher::draw(g);
    last=view;lastTerm=nullptr;dirty=barDirty=false;lastFrame=millis();return;
  }
  static int previousCursor=-1;
  Terminal &active=view==Launcher::Usb?term:Launcher::shell();
  bool full=(view!=last) || (&active!=lastTerm);
  if(full){
#if CT_RLCD_42C
    CT::ST7306::ink->clear();
#endif
    memset(shown,0xff,Terminal::rows*sizeof(DisplayRow));g->clearBuffer();
    barDirty=true;last=view;lastTerm=&active;
  }
  bool scrolling=active.inScrollMode();
  int cursor=scrolling?-1:active.cursor();
  // Physical X is reversed relative to logical Y with U8G2_R1.
  int left[Terminal::rows],right[Terminal::rows],span=0;
  for(int r=0;r<Terminal::rows;r++){
    auto range=active.takeSpan(r);
    if(full)range.include(0,Terminal::cols);
    else if(previousCursor!=cursor){
      // Cursor-only moves and visibility changes need no libvterm damage.
      for(int pos:{previousCursor,cursor}){
        int col=pos-r*Terminal::cols;
        if(col>=0 && col<Terminal::cols)range.include(col,col+1);
      }
    }
    left[r]=Terminal::cols;right[r]=0;
    for(int c=range.first;c<range.end;c++){
      uint32_t cell=scrolling?active.viewCell(r,c):active.cell(r,c);
      if(cell && cursor==r*Terminal::cols+c)cell|=Terminal::Cursor;
      if(shown[r][c]==cell)continue;
      shown[r][c]=cell;
      drawCell(r,c,cell);
      if(c<left[r])left[r]=c;
      right[r]=c+1;
    }
    if(right[r])span+=right[r]-left[r];
  }
  previousCursor=cursor;
  if(barDirty){
#if CT_RLCD_42C
    CT::ST7306::ink->mark(320,1,32,10,!scrolling && Launcher::batteryLow());
#endif
    g->setDrawColor(1);g->drawBox(0,0,400,12);
    g->setDrawColor(0);g->setFont(u8g2_font_6x10_tf);
    char sbuf[68];
    if(scrolling && Launcher::scrollBarText(sbuf,sizeof sbuf)){
      CT::Text::small(g,3,10,sbuf,355);
    }else{
      CT::Text::small(g,3,10,view==Launcher::Ssh?Launcher::sshBarLabel():
                (view==Launcher::LocalShell?"SH  50x18 F12":
                (haveHost?"TTY 50x18 F12":CT_TEXT(WaitTty))),86);
      CT::Text::small(g,92,10,Launcher::inputStatus(),141);
      CT::Text::small(g,236,10,Launcher::wifiStatus(),82);
      const char *bat=Launcher::batteryText();
      if(*bat){
        if(Launcher::batteryLow()){
          g->setDrawColor(0);g->drawBox(320,1,32,10);
          g->setDrawColor(1);g->drawStr(322,10,bat);
          g->setDrawColor(0);
        }else g->drawStr(322,10,bat);
      }
    }
    g->drawStr(364,10,Launcher::clockText());
    g->setDrawColor(1);
  }
#if CT_RLCD_42C
  if(span || barDirty)g->sendBuffer();
#else
  if(span>250)g->sendBuffer();
  else {
    for(int r=0;r<Terminal::rows;r++)if(right[r]){
      int first=(288-16*(r+1))/8;
      g->updateDisplayArea(first,left[r],2,right[r]-left[r]);
    }
    if(barDirty)g->updateDisplayArea(36,0,2,50);
  }
#endif
  dirty=barDirty=false;
  Launcher::frameSent();
  lastFrame=millis();
}
static void input(unsigned id,const uint8_t *bytes,unsigned n){
  if(Launcher::pcMode())return;
  if(!bytes)Launcher::keyboardLost();
  term.report(id,bytes,n,Launcher::key);
}
static void switchInput(bool pc,Launcher::PcOutput output=Launcher::PcOutput::Human){
  if(!Launcher::setPcMode(pc,output))return;
  pcKeys.reset();term.clearKeys();term.clearScrollback();
  // Neither old host output nor unconsumed keys may cross the mode boundary.
  int remaining=Serial.available();
  uint8_t junk[128];
  while(remaining>0){
    int n=Serial.read(junk,remaining>128?128:remaining);
    if(n<=0)break;
    remaining-=n;
  }
  while(term.pending())term.read((char*)junk,sizeof junk);
  memset(tx,0,sizeof tx);sent=used=0;
  barDirty=true;
}
static bool usbAttached(){
#if defined(ARDUINO_USB_MODE) && !ARDUINO_USB_MODE
  return bool(Serial);
#else
  return Serial.isPlugged();
#endif
}
static void pollUserKey(){
  static uint32_t pressedAt,unpluggedAt;
  static bool down,handled,offline,entering,manualTty,manualPc,prevBle;
  uint32_t now=millis();
  bool plugged=usbAttached();
  bool ble=keyboardReady();
  if(!plugged){
    if(Launcher::pcMode()){
      if(!offline){offline=true;unpluggedAt=now;}
      if(now-unpluggedAt>=250){switchInput(false);manualTty=manualPc=false;}
    }else{
      offline=false;
      manualTty=manualPc=false;
    }
  }else offline=false;
  if(ble && !prevBle){manualTty=false;manualPc=false;}
  prevBle=ble;
  if(digitalRead(userKey)==LOW){
    if(!down){down=true;handled=false;pressedAt=now;entering=!Launcher::pcMode() && plugged;}
    // Select the format before entering PC mode, including the first PIN prompt.
    // Never turn an exit gesture into a new entry after unplug/replug.
    if(!plugged)entering=false;
    if(!handled && Launcher::pcMode() && now-pressedAt>=1000){
      handled=true;
      manualTty=true;manualPc=false;
      switchInput(false);
    }else if(!handled && entering && now-pressedAt>=3000){
      handled=true;
      manualTty=false;manualPc=true;
      switchInput(true,Launcher::PcOutput::Protocol);
    }
  }else if(down){
    down=false;
    if(!handled && entering && plugged && now-pressedAt>=1000){
      bool proto=now-pressedAt>=3000;
      manualTty=false;manualPc=true;
      switchInput(true,proto?Launcher::PcOutput::Protocol:Launcher::PcOutput::Human);
    }else if(!handled && now-pressedAt>=35 && now-pressedAt<1000){
      if(Launcher::inStandby())Launcher::wakeKey();
      else if(Launcher::pcMode())Launcher::key(69,0,0);
    }
  }
  // Auto-adapt between PC human keyboard and BLE keyboard when idle.
  // Defer switching away from an active SSH session, ed editor, or Local TTY.
  if(!down && Launcher::canAutoSwitchInput()){
    if(!ble && plugged && !manualTty && !Launcher::pcMode()){
      manualPc=false;
      switchInput(true,Launcher::PcOutput::Human);
    }else if(ble && Launcher::pcMode() && !manualPc){
      switchInput(false);
    }
  }
}
static void transmit(){
  if(Launcher::pcMode()){
    int avail=Serial.availableForWrite();
    if(avail<=0)return;
    char fb[128];
    size_t want=size_t(avail)<sizeof fb?size_t(avail):sizeof fb;
    size_t n=Launcher::readPcFeedback(fb,want);
    if(n)Serial.write(reinterpret_cast<uint8_t*>(fb),n);
    return;
  }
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
  pinMode(userKey,INPUT_PULLUP);
  Serial.setRxBufferSize(4096);
#if !defined(ARDUINO_USB_MODE) || ARDUINO_USB_MODE
  Serial.setTxBufferSize(2048);
#endif
  Serial.begin(115200);
  Serial.setDebugOutput(false);
  Serial.setTxTimeoutMs(0);
#if CT_RLCD_42C
  g=CT::ST7306::begin();
  if(!g)return;
#else
  if(!lcd.begin(0,U8G2_R1))return;
  g=lcd.getU8g2();
#endif
  g->clearBuffer();g->setFontMode(1);
  if(psramFound() && ESP.getFreePsram()>=256*1024)
    shown=static_cast<DisplayRow*>(ps_calloc(Terminal::rows,sizeof(DisplayRow)));
  if(!shown){
    g->setFont(u8g2_font_10x20_tf);
    CT::Text::draw(g,12,140,CT_TEXT(CheckPsram));
    g->sendBuffer();return;
  }
  term.begin(&allocator);
  Launcher::attachLocalTerminal(&term);
  Launcher::begin(&allocator);
  startKeyboard();
  started=barDirty=true;
  render();
}
void pollConsole(){
  if(!started){delay(200);return;}
  pollUserKey();
  if(pollKeyboard(input))barDirty=true;
  if(!Launcher::pcMode())term.tickRepeat(millis(),Launcher::key);
  if(Launcher::pcMode()){
    // Drain only a short burst each loop so SSH can apply backpressure.
    for(int i=0;i<32 && Serial.available()>0;i++){
      if(Launcher::view()==Launcher::Ssh && Launcher::shell().pending()>128)break;
      int b=Serial.read();
      if(b<0)break;
      pcKeys.feed(uint8_t(b),millis(),Launcher::key);
    }
    if(!Serial.available())pcKeys.tick(millis(),Launcher::key);
  }
  Launcher::poll();
  transmit();
  uint8_t chunk[256];
  for(unsigned i=0;!Launcher::pcMode() && i<12 && Serial.available()>0;i++){
    size_t n=Serial.read(chunk,sizeof chunk);
    if(!n || n>sizeof chunk)break;
    if(!haveHost)haveHost=barDirty=true;
    term.receive((char*)chunk,n);
    if(Launcher::view()==Launcher::Usb)dirty=true;
    transmit();
  }
  if(Launcher::statusChanged())barDirty=true;
  if(Launcher::needsDraw())dirty=true;
  if((dirty||barDirty) && millis()-lastFrame>=(Launcher::inputActive()?2:12))render();
  delay(Launcher::inStandby()?25:1);
}
