#include "../firmware/CyberTerm/Terminal.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <fstream>
#include <iterator>
static Terminal t;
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
int main(){
  t.begin();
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
