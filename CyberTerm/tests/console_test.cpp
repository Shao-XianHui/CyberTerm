#include "../firmware/CyberTerm/Terminal.h"
#include "../firmware/CyberTerm/KeyboardEvent.h"
#include "../firmware/CyberTerm/Fields.h"
#include "../firmware/CyberTerm/SerialKeys.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <fstream>
#include <iterator>
static Terminal t;
static Field field;
static bool local(uint8_t k,uint8_t m,char c){
  field.edit(k,m,c);return true;
}
static void localKey(uint8_t k,uint8_t m=0){
  uint8_t data[8]={m,0,k};
  t.report(2,data,8,local);t.report(2,data,8,local);
  data[2]=0;t.report(2,data,8,local);
}
static void testFields(){
  assert(parsePort("22")==22 && parsePort("65535")==65535);
  assert(!parsePort("0") && !parsePort("65536") && !parsePort("2x") && !parsePort(""));
  assert(validHost("server-1.example") && validHost("192.168.1.1"));
  assert(!validHost("") && !validHost("user@server") && !validHost("bad name"));
  localKey(4);localKey(30,2);localKey(80);localKey(5,2);
  assert(!strcmp(field.text,"aB!") && !t.pending());
  char visible[45]={};
  assert(field.window(visible,true)==2 && !strcmp(visible,"***"));
  localKey(76);localKey(42);assert(!strcmp(field.text,"a"));
  localKey(24,1);
  for(char c:field.text)assert(!c);
  for(int i=0;i<100;i++)localKey(29);
  assert(strlen(field.text)==96 && field.window(visible,true)==42);
  localKey(74);localKey(76);localKey(77);
  assert(field.pos==95 && !t.pending());
  field.clear();
  // V1.2 Readline/Vim editing shortcuts: Ctrl+A, Ctrl+E, Ctrl+W, Ctrl+K, Ctrl+H
  field.set("hello world foo");
  localKey(26,1); // Ctrl+W -> "hello world "
  assert(!strcmp(field.text,"hello world "));
  localKey(11,1); // Ctrl+H -> "hello world"
  assert(!strcmp(field.text,"hello world"));
  localKey(4,1);assert(field.pos==0); // Ctrl+A
  localKey(79);localKey(79);localKey(79);localKey(79);localKey(79); // move to space
  localKey(14,1); // Ctrl+K -> "hello"
  assert(!strcmp(field.text,"hello"));
  localKey(8,1);assert(field.pos==5); // Ctrl+E
  field.clear();
  puts("PASS local HID isolation, password masking, editing, Readline Ctrl combos, size limits, host and port");
}
static void testRepeatAndScrollback(){
  Terminal rt;
  rt.begin();
  // BLE key repeat: initial 400ms delay, then 45ms period; release stops repeat.
  uint8_t down[8]={0,0,4,0,0,0,0,0},up[8]={};
  rt.report(1,down,8);
  char buf[32];
  assert(rt.read(buf,sizeof buf)==1 && buf[0]=='a');
  rt.tickRepeat(1000); // arm at t=1000
  rt.tickRepeat(1350);assert(!rt.pending());
  rt.tickRepeat(1400);assert(rt.read(buf,sizeof buf)==1 && buf[0]=='a');
  rt.tickRepeat(1445);assert(rt.read(buf,sizeof buf)==1 && buf[0]=='a');
  rt.report(1,up,8);
  rt.tickRepeat(2000);assert(!rt.pending());
  // Non-repeatable key (Enter) must not repeat.
  uint8_t enterDown[8]={0,0,40,0,0,0,0,0};
  rt.report(1,enterDown,8);
  assert(rt.read(buf,sizeof buf)==1 && buf[0]=='\r');
  rt.tickRepeat(3000);rt.tickRepeat(4000);assert(!rt.pending());
  rt.report(1,up,8);

  // 1000-line scrollback ring buffer & Vim search.
  for(int i=1;i<=1200;i++){
    std::string line="LINE-"+std::to_string(i)+(i==750?" ERR_TARGET":"")+"\r\n";
    rt.receive(line.data(),line.size());
  }
  assert(rt.scrollTotal()==Terminal::scrollMax);
  assert(rt.enterScroll(10) && rt.inScrollMode() && rt.scrollOffset()==10);
  rt.scrollTop();assert(rt.scrollOffset()==Terminal::scrollMax);
  // Oldest retained line should be > 150 (1200 lines pushed into 1000-line ring + 18 screen rows).
  assert((rt.viewCell(0,0)&Terminal::Glyph)=='L');
  assert(rt.search("err_target",true,true));
  assert(rt.searchCount()==1 && rt.searchPos()==1);
  // Highlighted match must have Reverse bit set on matched cells.
  bool foundRev=false;
  for(int r=0;r<Terminal::rows;r++)for(int c=0;c<Terminal::cols;c++){
    if((rt.viewCell(r,c)&Terminal::Glyph)=='E' && (rt.viewCell(r,c)&Terminal::Reverse))foundRev=true;
  }
  assert(foundRev);
  rt.scrollBottom();assert(rt.scrollOffset()==0);
  rt.exitScroll();assert(!rt.inScrollMode());
  // Alt screen suppresses scrollback entry.
  const char *altOn="\x1b[?1049h";
  rt.receive(altOn,strlen(altOn));
  assert(rt.inAltScreen() && !rt.enterScroll(1));
  const char *altOff="\x1b[?1049l";
  rt.receive(altOff,strlen(altOff));
  assert(!rt.inAltScreen());
  rt.clearScrollback();
  assert(rt.scrollTotal()==0 && rt.scrollOffset()==0);
  puts("PASS BLE key repeat, 1000-line scrollback ring, Vim search highlight, alt-screen guard and wipe");
}
static void send(const std::string &s){
  for(char c:s)t.receive(&c,1); // split every escape sequence and UTF-8 codepoint
}
static void expect(const std::string &s){
  char buf[128];
  auto n=t.read(buf,sizeof buf);
  assert(std::string(buf,n)==s);
  assert(!t.pending());
}
static void key(int usage,int mod=0){
  uint8_t down[]={uint8_t(mod),0,uint8_t(usage),0,0,0,0,0},up[8]={};
  t.report(1,down,8); t.report(1,down,8); t.report(1,up,8);
}
static bool pcToTerm(uint8_t k,uint8_t m,char c){
  t.sendKey(k,m,c);return true;
}
static void testPc(){
  SerialKeys parser;
  uint32_t tick=0xfffffff0;
  auto type=[&](const std::string &s){
    for(uint8_t c:s){parser.feed(c,tick,pcToTerm);tick+=2;}
  };
  type("aA@!09\r\n\t\x7f\b\x03\x04\x15\x1a");
  expect("aA@!09\r\t\x7f\x7f\x03\x04\x15\x1a");
  type("\x1b[A\x1bOB\x1b[C\x1bOD");
  expect("\x1b[A\x1b[B\x1b[C\x1b[D");
  send("\x1b[?1h");type("\x1b[A\x1b[D");expect("\x1bOA\x1bOD");send("\x1b[?1l");
  type("\x1b[1~\x1b[4~\x1b[2~\x1b[3~\x1b[5~\x1b[6~");
  expect("\x1b[H\x1b[F\x1b[2~\x1b[3~\x1b[5~\x1b[6~");
  type("\x1b[11~\x1bOQ\x1b[24~\x1b[Z");
  expect("\x1bOP\x1bOQ\x1b[24~\x1b[Z");
  type("\x1b");parser.tick(tick+30,pcToTerm);expect("");
  parser.tick(tick+50,pcToTerm);expect("\x1b");
  type("\x1b:q\r");expect("\x1b:q\r");
  type("\x1b[1;5A\x1b[99999~\x1b[2");parser.tick(tick+80,pcToTerm);expect("");
  puts("PASS PC keyboard CSI/SS3, controls, split input, CRLF, Esc and application cursor");
}
int main(){
  auto pin=K99::Event::status(K99::PIN,999999);
  assert(!pin.length && pin.value==999999);
  for(unsigned length:{8u,9u}){
    auto e=K99::Event::report(39,length,0xffffffffu);
    memset(e.bytes,0xaa,length);
    auto copy=e;
    assert(copy.source==39 && copy.at==0xffffffffu && copy.length==length && copy.state==K99::READY);
  }
  t.begin();
  testPc();
  testFields();
  testRepeatAndScrollback();
  send("x5 login: ");
  assert(t.cursor()==10);
  key(4);key(40);expect("a\r");
  send("\r\nPassword: ");
  int pos=t.cursor();
  key(4,2);key(30,2);key(42);expect("A!\x7f");
  assert(t.cursor()==pos && t.cell(1,10)==32);
  send("\r\n$ ");
  key(23);key(18);key(19);key(40);expect("top\r");
  send("top\r\n\x1b[?1049h\x1b[?25l\x1b[2J\x1b[Htop - 10:25");
  send("\x1b[7;1H\x1b[7m PID USER\x1b[0m\x1b[8;1H 123 demo");
  assert(t.cursor()==-1 && (t.cell(6,1)&Terminal::Reverse));
  assert((t.cell(7,2)&Terminal::Glyph)=='2');
  send("\x1b[8;2H456\x1b[K");
  assert(t.cell(7,1)=='4' && t.cell(7,6)==32);
  key(20);expect("q");
  send("\x1b[?1049l\x1b[?25h");
  assert(t.cell(0,0)=='x' && t.cursor()>=0);
  key(6,1);key(7,1);key(43);key(82);expect("\x03\x04\t\x1b[A");
  send("\x1b[?1h");key(82);expect("\x1bOA");
  send("\x1b[1;1H\xe5\xbe\xae\xe9\x9b\xaa");
  assert(t.cell(0,0)==(0x5fae|Terminal::Wide) && !t.cell(0,1));
  assert(t.cell(0,2)==(0x96ea|Terminal::Wide));
  send("\x1b[6n");expect("\x1b[1;5R");
  send("\x1b[2J\x1b[H");
  for(int i=1;i<=25;i++)send(std::to_string(i)+"\r\n");
  assert(t.cell(16,0)=='2' && t.cell(16,1)=='5' && t.cursor()==850);
  puts("PASS login/no-local-echo, HID, top-style updates, alternate screen, Ctrl, arrows, UTF-8, DSR, scrolling");
  std::ifstream file("live-top.bin",std::ios::binary);
  if(file){
    std::string data((std::istreambuf_iterator<char>(file)),{});
    Terminal live;
    live.begin();
    for(size_t i=0;i<data.size();i+=37)
      live.receive(data.data()+i,data.size()-i<37?data.size()-i:37);
    bool header=false,reverse=false;
    for(int r=0;r<18;r++){
      std::string line;
      for(int col=0;col<50;col++){
        auto c=live.cell(r,col);
        line+=char(c&127);
        if(c&Terminal::Reverse)reverse=true;
      }
      if(r==0)assert(line.find("top -")!=std::string::npos);
      if(line.find("PID")!=std::string::npos)header=true;
      puts(line.c_str());
    }
    assert(header && reverse);
    puts("PASS real top replay, 50x18, PID header and inverse video");
  }
}
