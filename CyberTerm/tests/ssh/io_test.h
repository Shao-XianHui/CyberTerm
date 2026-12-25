#pragma once
// Drive the actual console loop with an in-memory COM port and physical KEY.
constexpr int INPUT_PULLUP=1,LOW=0;
static int level=1;
static int digitalRead(int pin){assert(pin==18);return level;}
static void pinMode(int,int){}
static void delay(int){}
static bool psramFound(){return true;}
static void *ps_calloc(size_t n,size_t len){return calloc(n,len);}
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
ST7305_U8g2::ST7305_U8g2(int,int,int,int,int){}
ST7305_U8g2::~ST7305_U8g2(){}
void ST7305_U8g2::begin(uint8_t,const u8g2_cb_t*){}
void startKeyboard(){}
bool pollKeyboard(KeySink){return false;}
static void testConsoleRouting(){
  startConsole();
  // The bytes for F12, menu item 2 and Enter must not take over the UI.
  Serial.in="\x1b[24~2\r\x1b[5;1H\x1b[6n";
  pollConsole();
  assert(Serial.out=="\x1b[5;1R" && !Launcher::pcMode());
  Serial.out.clear();
  Launcher::since-=3000;pollConsole();
  assert(Launcher::page==Launcher::Home);
  level=LOW;pollConsole();Sleep(1010);pollConsole();level=1;pollConsole();
  assert(Launcher::pcMode());
  Serial.in="1\x1b[6n\x1b[24~4";
  pollConsole();
  assert(Serial.out.empty() && Launcher::page==Launcher::Info);
  Serial.attached=false;pollConsole();Sleep(270);pollConsole();
  assert(!Launcher::pcMode() && Launcher::page==Launcher::Home);
  Serial.attached=true;Serial.in="\x1b[5;1H\x1b[6n";pollConsole();
  assert(Serial.out=="\x1b[5;1R");
  puts("PASS Local TTY / PC exclusivity, physical KEY, unplug and restored USB DSR");
}
