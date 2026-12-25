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
  puts("PASS local HID isolation, password masking, editing, size limits, host and port");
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
