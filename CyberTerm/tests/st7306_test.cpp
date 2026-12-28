#include "../firmware/CyberTerm/ST7306.h"
#include "../firmware/CyberTerm/Terminal.h"
#include "../firmware/CyberTerm/Version.h"
#include <cassert>
#include <cstdio>

using namespace CT::ST7306;
static_assert(sizeof(CT_VERSION)<=16,"backup version field");
static uint8_t pixels[bufferBytes],frame[30000];
static Ink colors;

static void encode(){
  static_assert(width/8*stripeBytes==sizeof frame);
  for(int i=0;i<width/8;i++)
    packStripe(frame+i*stripeBytes,pixels+i*stride,colors.bits+i*stride);
}

static void solid(uint8_t value){
  encode();
  for(auto byte:frame)assert(byte==value);
}

static void displayTest(){
  solid(0x33);
  memset(pixels,0xff,sizeof pixels);
  solid(0xff);
  colors.mark(0,0,width,height);
  solid(0xcc);
  colors.clear();

  // Compare all pixels against the BSP's independent 2x2 mask table,
  // including the native Y mirror, both edges and unaligned rectangles.
  colors.mark(5,7,390,291);
  colors.mark(8,12,16,16,false);
  colors.mark(-1,0,4,4);
  colors.mark(399,0,2,1);
  colors.mark(0,299,1,2);
  for(int i=0;i<bufferBytes;i++)pixels[i]=uint8_t(i*37+(i/stride)*17);
  encode();
  const uint8_t mask[2][2]={{0xa0,0x50},{0x0a,0x05}};
  for(int x=0;x<400;x++)for(int y=0;y<300;y++){
    int row=299-y;
    bool black=pixels[x/8*304+row]&(1<<(x%8));
    bool red=x>=5 && x<395 && y>=7 && y<298 && !(x>=8 && x<24 && y>=12 && y<28);
    unsigned expected=black?(red?0xcc:0xff):0x33;
    unsigned bits=mask[row%2][x%2];
    assert((frame[x/2*150+row/2]&bits)==(expected&bits));
  }
  // Spot-check U8g2 R1 corners without using the reference calculation.
  memset(pixels,0,sizeof pixels);colors.clear();
  pixels[299]=1;pixels[49*304]=128;
  colors.mark(399,299,1,1);
  encode();
  assert(frame[149]==0x3b && frame[199*150]==0x63);
}

static void terminalTest(){
  Terminal t;t.begin();
  auto send=[&](const char *s){t.receive(s,strlen(s));};
  send("\x1b[31mR\x1b[91mB\x1b[0;41mA\x1b[0;38;5;196mC\x1b[38;2;250;30;30mD\x1b[32mG\x1b[0mW");
  assert(t.cell(0,0)==('R'|Terminal::RedFg));
  assert(t.cell(0,1)==('B'|Terminal::RedFg));
  assert(t.cell(0,2)==('A'|Terminal::RedBg));
  assert(t.cell(0,3)==('C'|Terminal::RedFg));
  assert(t.cell(0,4)==('D'|Terminal::RedFg));
  assert(t.cell(0,5)=='G' && t.cell(0,6)=='W');
  send("\x1b[31;7m\xe5\xbe\xae\x1b[0m");
  assert(t.cell(0,7)==(0x5fae|Terminal::Wide|Terminal::RedFg|Terminal::Reverse));
  assert(t.cell(0,8)==0);
  for(int i=0;i<Terminal::rows;i++)send("\r\n");
  assert(t.enterScroll(1) && t.viewCell(0,0)==('R'|Terminal::RedFg));
  assert(t.viewCell(0,2)==('A'|Terminal::RedBg));
}
int main(){
  displayTest();terminalTest();
  puts("PASS ST7306 full frame, Y mirror, ink, ANSI colors, wide text and scrollback");
}
