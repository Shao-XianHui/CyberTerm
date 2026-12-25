#include "ST7305_U8g2.h"
#include "esp_rom_crc.h"

// X5M + operation, sequence (LE32), column,row,width,height in 8x16 cells,
// CRC32(header[0:12] + payload), then row-major pixels, LSB on the left.
static ST7305_U8g2 panel(11,12,5,40,41);
static U8G2 *g;
static uint8_t pixels[15000];
static bool synced;
static uint32_t lastSeq;

static bool receive(uint8_t *p,size_t n) {
  uint32_t last=millis();
  while(n) {
    size_t got=Serial.read(p,n);
    if(got) {p+=got; n-=got; last=millis();}
    else if(millis()-last>450) return false;
    else yield();
  }
  return true;
}

void setup() {
  Serial.setRxBufferSize(32768);
  Serial.begin(115200);
  panel.begin(0,U8G2_R1);
  g=panel.getU8g2();
  g->clearBuffer();
  g->setFont(u8g2_font_10x20_tf);
  g->drawStr(32,140,"RDK X5  /  Terminal");
  g->setFont(u8g2_font_8x13_tf);
  g->drawStr(32,170,"Waiting for host...");
  g->sendBuffer();
}

void loop() {
  if(!Serial.available()) {delay(1);return;}
  if(Serial.read()!='X') return;
  uint8_t h[16]={'X'};
  if(!receive(h+1,15) || h[1]!='5' || h[2]!='M') return;
  uint32_t seq,crc;
  memcpy(&seq,h+4,4);
  memcpy(&crc,h+12,4);
  int x=h[8],y=h[9],w=h[10],r=h[11];
  bool full=h[3]=='F',scroll=h[3]=='S';
  if((!full && !scroll && h[3]!='R') || !w || !r || x+w>50 || y+r>18 ||
     (full && (w!=50 || r!=18))) { Serial.println("ERR SIZE");return; }
  size_t n=full?15000:w*r*16;
  if(!receive(pixels,n)) {Serial.println("ERR TIMEOUT");return;}
  if(esp_rom_crc32_le(esp_rom_crc32_le(0,h,12),pixels,n)!=crc) {
    Serial.println("ERR CRC");return;
  }
  if(!full && (!synced || seq!=lastSeq+1)) {Serial.println("ERR SYNC");return;}
  uint8_t *buf=g->getBufferPtr();
  // Physical columns 12..299 are the rotated 288-pixel terminal viewport.
  if(scroll) for(int i=0;i<50;i++) {
    uint8_t *base=buf+i*304+12;
    memmove(base+16,base,272);
    memset(base,0,16);
  }
  int top=16*y,height=full?300:16*r;
  for(int j=0;j<height;j++)
    for(int i=0;i<w;i++) buf[(x+i)*304+299-top-j]=pixels[j*w+i];
  uint32_t t=micros();
  if(full || scroll) g->sendBuffer();
  else {
    // U8g2 partial updates are in native (unrotated) 8x8 tiles.
    int first=(300-top-height)/8,end=(300-top+7)/8;
    g->updateDisplayArea(first,x,end-first,w);
  }
  uint32_t flush=micros()-t;
  lastSeq=seq;
  synced=true;
  Serial.printf("X5M %lu %lu %lu\n",(unsigned long)seq,
    (unsigned long)esp_rom_crc32_le(0,buf,15200),(unsigned long)flush);
}
