#pragma once
#include <fstream>
#include <iterator>
// Drive the actual console loop with an in-memory COM port and physical KEY.
constexpr int INPUT_PULLUP=1,LOW=0;
static int level=1;
static bool fakeBleReady=true;
static int digitalRead(int pin){assert(pin==18);return level;}
static void pinMode(int,int){}
static void delay(int){}
static bool psramFound(){return true;}
static bool failPanel,failAllocation;
static size_t allocations,firstBytes;
static void *ps_calloc(size_t n,size_t len){
  if(!allocations++)firstBytes=n*len;
  return failAllocation?nullptr:calloc(n,len);
}
static struct Port {
  std::string in,out;
  bool attached=true;
  void setRxBufferSize(int){}
  void setTxBufferSize(int){}
  void setDebugOutput(bool){}
  void setTxTimeoutMs(int){}
  void begin(int speed){assert(speed==115200);}
  bool isPlugged(){return attached;}
  int available(){return int(in.size());}
  int availableForWrite(){return 2048;}
  int read(){int c=in.at(0);in.erase(0,1);return c;}
  int read(uint8_t *dst,int count){
    int n=available()<count?available():count;
    memcpy(dst,in.data(),n);in.erase(0,n);return n;
  }
  int write(uint8_t *p,int n){out.append((char*)p,n);return n;}
} Serial;
#include "Console.cpp"
#if CT_RLCD_42C
U8G2 *CT::ST7306::begin(){
  if(failPanel)return nullptr;
  static U8G2 panel;
  static Ink mask;
  ink=&mask;
  return &panel;
}
#else
ST7305_U8g2::ST7305_U8g2(int,int,int,int,int){}
ST7305_U8g2::~ST7305_U8g2(){}
bool ST7305_U8g2::begin(uint8_t,const u8g2_cb_t*){return !failPanel;}
#endif
void startKeyboard(){}
bool pollKeyboard(KeySink){return false;}
static void testRefresh(){
  Launcher::page=Launcher::Cable;
  render();
  U8G2 probe;
  for(int n:{250,251}){
    CT::Display::Damage damage;
    for(int r=0;r<5;++r)damage.row(r,0,50);
    damage.row(5,0,n-250);
    probe.areas.clear();probe.frames=0;
    damage.submit(&probe,false);
#if CT_RLCD_42C
    assert(probe.frames==1 && probe.areas.empty());
#else
    assert(probe.frames==unsigned(n>250) && probe.areas.size()==(n>250?0:5));
#endif
  }
#if CT_RLCD_42C
  auto marked=[](int x,int y){
    return CT::ST7306::ink->bits[x/8*304+299-y] & (1u<<(x%8));
  };
  CT::Display::clear(&probe);
  CT::Display::homeFocus(54);
  assert(marked(12,54) && !marked(20,54));
  CT::Display::terminalBattery(true);assert(marked(320,1));
  CT::Display::terminalBattery(false);assert(!marked(320,1));
  CT::Display::clear(&probe);assert(!marked(12,54));
  assert(CT::Display::cellInverse(0,12,16,Terminal::RedBg));
  assert(marked(15,12));
  assert(!CT::Display::cellInverse(0,12,16,Terminal::RedBg|Terminal::Reverse));
  CT::Display::cellInverse(0,12,16,0);assert(!marked(15,12));
  // Repaint after the independent mask test.
  Launcher::page=Launcher::Home;render();
  Launcher::page=Launcher::Cable;render();
#endif
  auto frame=[](const std::string &s){
    if(!s.empty())term.receive(s.data(),s.size());
    cellReads=0;
    render();
    unsigned reads=cellReads;
    int cursor=term.cursor();
    // Independent full scan, including the previous and new cursor locations.
    for(int r=0;r<Terminal::rows;r++)for(int c=0;c<Terminal::cols;c++){
      auto cell=term.cell(r,c);
      if(cell && cursor==r*Terminal::cols+c)cell|=Terminal::Cursor;
      assert(shown[r][c]==cell);
    }
    return reads;
  };
  frame("\x1b[2J\x1b[H");
  g->areas.clear();
  g->frames=0;
  frame("");
  assert(!g->frames && g->areas.empty());
  unsigned single=frame("a");
#if CT_RLCD_42C
  assert(g->areas.empty() && g->frames==1);
#else
  assert(g->areas.size()==1 && g->areas[0].x==34 && g->areas[0].w==2);
#endif
  g->areas.clear();
  unsigned jump=frame("\x1b[18;1H");
#if CT_RLCD_42C
  assert(g->areas.empty() && g->frames==2);
#else
  assert(g->areas.size()==2 && g->areas[0].x==34 && g->areas[1].x==0 && g->areas[1].w==2);
#endif
  g->areas.clear();
  barDirty=true;
  unsigned bar=frame("");
#if CT_RLCD_42C
  assert(g->areas.empty() && g->frames==3);
#else
  assert(g->areas.size()==1 && g->areas[0].x==36 && g->areas[0].w==2 && g->areas[0].h==50);
  assert(!g->frames);
#endif
  frame("\x1b[?25l");frame("\x1b[?25h");
  frame("\x1b[?1049h\x1b[H\x1b[7mwide \xe5");
  frame("\xbe\xae\xe9\x9b\xaa\x1b[0m");
  frame("\x1b[?5h");frame("\x1b[?5l");frame("\x1b[?1049l");
  for(int i=0;i<32;i++)frame(std::to_string(i)+"\r\n");
  frame("\x1b[4;1H\x1b[3L");frame("\x1b[2M");frame("\x1b[J");
  frame("\x1b[2J\x1b[H");
  unsigned typing=0;
  for(int i=0;i<1000;i++)typing+=frame(i%40==39?"\r":"a");
  assert(single<=3 && jump==2 && bar==0 && typing<5000);
  printf("Cell reads: single=%u jump=%u status=%u typing=%u\n",single,jump,bar,typing);
  std::ifstream top("../CyberTerm-host/live-top.bin",std::ios::binary);
  if(top){
    std::string data((std::istreambuf_iterator<char>(top)),{});
    for(unsigned chunk:{37u,256u}){
      frame("\x1b" "c");
      unsigned reads=0,frames=0;
      for(size_t i=0;i<data.size();i+=chunk){
        reads+=frame(data.substr(i,chunk));++frames;
      }
      printf("PASS top %u-byte chunks: %u reads vs %u full scan\n",
             chunk,reads,frames*Terminal::rows*Terminal::cols);
    }
  }
  Launcher::page=Launcher::Home;render();
}
static void testConsoleRouting(){
  failPanel=true;
  startConsole();pollConsole();
  assert(!started && !g && !shown && !allocations);
  failPanel=false;
  failAllocation=true;
  startConsole();pollConsole();
  assert(!started && g && !shown && allocations==1 && firstBytes==3600);
  failAllocation=false;
  allocations=0;
  startConsole();assert(started && shown && firstBytes==3600 && allocations>=1);
  // The bytes for F12, menu item 2 and Enter must not take over the UI.
  Serial.in="\x1b[24~2\r\x1b[5;1H\x1b[6n";
  pollConsole();
  assert(Serial.out=="\x1b[5;1R" && !Launcher::pcMode());
  Serial.out.clear();
  Launcher::since-=3000;pollConsole();
#if !CT_RLCD_42C
  assert(Launcher::page==Launcher::TutorPage);
  Launcher::key(20,0,'q');
#endif
  assert(Launcher::page==Launcher::Home);
  level=LOW;pollConsole();Sleep(1010);pollConsole();level=1;pollConsole();
  assert(Launcher::pcMode() && !Launcher::pcFeedback.protocol());
  Serial.in=":sound off\r";pollConsole();
  assert(Serial.out.find("OK")==std::string::npos && !Sound::isEnabled());
  Serial.out.clear();
  Serial.in="1\x1b[6n\x1b[24~4";
  pollConsole();
  assert(Serial.out.empty() && Launcher::page==Launcher::Info);
  Serial.attached=false;pollConsole();Sleep(270);pollConsole();
  assert(!Launcher::pcMode() && Launcher::page==Launcher::Home);
  Serial.attached=true;
  level=LOW;pollConsole();Sleep(1010);pollConsole();
  assert(!Launcher::pcMode());
  Sleep(2000);pollConsole();level=1;pollConsole();
  assert(Launcher::pcMode() && Launcher::pcFeedback.protocol());
  Serial.in=":sound on\r";pollConsole();
  assert(Serial.out.find("OK\r\n")!=std::string::npos && Sound::isEnabled());
  Serial.out.clear();
  level=LOW;pollConsole();Sleep(1010);pollConsole();level=1;pollConsole();
  assert(!Launcher::pcMode() && !Launcher::pcFeedback.protocol());
  Serial.attached=true;Serial.in="\x1b[5;1H\x1b[6n";pollConsole();
  assert(Serial.out=="\x1b[5;1R");
  Serial.out.clear();
  // Auto-adaptation: no BLE + USB -> auto PC human mode; BLE connects -> auto BLE mode.
  fakeBleReady=false;
  Serial.attached=false;pollConsole();Sleep(270);pollConsole();
  Serial.attached=true;pollConsole();
  assert(Launcher::pcMode() && !Launcher::pcFeedback.protocol());
  // Active ed/SSH defers auto-switching to BLE until back to idle local UI.
  Launcher::execCommand("shell");
  CT::Storage::simReset();CT::Storage::sim().inserted=true;
  Launcher::execShellLine("cd /mnt/sd");
  Launcher::execShellLine("touch auto_ed");
  Launcher::execShellLine("ed auto_ed");
  fakeBleReady=true;pollConsole();
  assert(Launcher::pcMode()); // deferred while editing
  for(char c:"Q\r")if(c)Launcher::key(c=='\r'?40:0,0,c=='\r'?0:c);
  pollConsole();
  // Leaving ed returns to the Shell. Only an idle Home can change sources.
  assert(Launcher::pcMode() && Launcher::page==Launcher::LocalShellPage);
  Serial.in="exit\r";pollConsole();
  assert(Launcher::page==Launcher::Home);
  pollConsole();
  assert(!Launcher::pcMode());
  CT::Storage::simReset();
  // BLE disconnects while USB plugged -> auto back to PC human mode; KEY 1s overrides to TTY.
  fakeBleReady=false;pollConsole();
  assert(Launcher::pcMode() && !Launcher::pcFeedback.protocol());
  level=LOW;pollConsole();Sleep(1010);pollConsole();level=1;pollConsole();
  assert(!Launcher::pcMode());
  pollConsole();assert(!Launcher::pcMode()); // manual TTY override holds while no BLE
  fakeBleReady=true;pollConsole();
  puts("PASS Local TTY / PC exclusivity, auto-adapt BLE/PC, physical KEY, unplug and restored USB DSR");
}
