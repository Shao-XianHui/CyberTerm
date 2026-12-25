#include "ST7305_U8g2.h"
#include "esp_rom_crc.h"

static ST7305_U8g2 lcd(11,12,5,40,41);
static U8G2 *g;
static uint8_t payload[15000];
static char cells[18][51]; // 50 printable cells plus a NUL per row
static int row, col, escapeState, arg1, arg2;
static bool second;

static void resetGrid() {
  for (auto &line:cells) memset(line,' ',50);
  row=col=escapeState=0;
}

static void nextLine() {
  if (++row == 18) {
    memmove(cells[0],cells[1],17*51);
    memset(cells[17],' ',50);
    row=17;
  }
}

// Deliberately small VT subset. Keep incomplete escape sequences between packets.
static void consume(uint8_t b) {
  if (b==27) { escapeState=1; return; }
  if (escapeState==1) {
    escapeState=b=='[' ? 2:0;
    arg1=arg2=0; second=false;
    return;
  }
  if (escapeState==2) {
    if (b>='0' && b<='9') {
      int &v=second?arg2:arg1;
      v=min(999,v*10+b-'0');
      return;
    }
    if (b==';') {second=true;return;}
    escapeState=0;
    if (b=='H') {row=constrain(arg1-1,0,17);col=constrain(arg2-1,0,49);}
    if (b=='J' && arg1==2) for (auto &line:cells) memset(line,' ',50);
    if (b=='K' && !arg1) memset(cells[row]+col,' ',50-col);
    return;
  }
  if (b=='\r') col=0;
  else if (b=='\n') nextLine();
  else if (b==8 && col) col--;
  else if (b>=32 && b<127) {
    if (col==50) {col=0; nextLine();}
    cells[row][col++]=b;
  }
}

static uint32_t renderText(size_t n) {
  for(size_t i=0;i<n;i++) consume(payload[i]);
  g->clearBuffer();
  for(int r=0;r<18;r++) g->drawStr(0,16*r+13,cells[r]);
  g->drawHLine(8*min(col,49),row*16+15,8);
  return esp_rom_crc32_le(0,(uint8_t*)cells,sizeof(cells));
}

static uint32_t renderBitmap() {
  // X5 sends packed, row-major, LSB first. R1 maps (x,y) to (299-y,x).
  uint8_t *buf=g->getBufferPtr();
  for(int y=0;y<300;y++)
    for(int x=0;x<50;x++)
      buf[x*304+299-y]=payload[y*50+x];
  return esp_rom_crc32_le(0,buf,15200);
}

static bool receiveBytes(uint8_t *dst,size_t n) {
  uint32_t last=millis();
  while(n) {
    size_t got=Serial.read(dst,n);
    if(got) {dst+=got;n-=got;last=millis();}
    else if(millis()-last>450) return false;
    else yield();
  }
  return true;
}

void setup() {
  Serial.setRxBufferSize(32768);
  Serial.begin(115200);
  lcd.begin(0,U8G2_R1);
  g=lcd.getU8g2();
  g->setFont(u8g2_font_8x13_tf);
  resetGrid();
  g->clearBuffer();
  g->drawStr(8,32,"X5Bench 2.0  /  USB ready");
  g->sendBuffer();
}

void loop() {
  if(!Serial.available()) {delay(1);return;}
  if(Serial.read()!='X') return;
  uint32_t start=micros();
  uint8_t h[13];
  if(!receiveBytes(h,sizeof h) || h[0]!='5' || h[1]!='B') return;
  char mode=h[2];
  uint32_t seq,crc;
  memcpy(&seq,h+3,4);
  size_t n=h[7]+256*h[8];
  memcpy(&crc,h+9,4);
  if(n>sizeof(payload) || (mode=='B' && n!=15000) ||
     !mode || !strchr("PTRBN",mode)) {Serial.println("ERR SIZE");return;}
  if(!receiveBytes(payload,n)) {Serial.println("ERR TIMEOUT");return;}
  uint32_t check=esp_rom_crc32_le(0,payload,n);
  if(check!=crc) {Serial.println("ERR CRC");return;}
  uint32_t received=micros();
  uint32_t state=check;
  if(mode=='R') resetGrid();
  if(mode=='R'||mode=='T') state=renderText(n);
  if(mode=='B') state=renderBitmap();
  uint32_t drawn=micros();
  if(mode=='B'||mode=='T'||mode=='R') g->sendBuffer();
  uint32_t done=micros();
  Serial.printf("X5B2 %lu %lu %lu %lu %lu %lu\n",(unsigned long)seq,
    (unsigned long)check,(unsigned long)state,(unsigned long)(received-start),
    (unsigned long)(drawn-received),(unsigned long)(done-drawn));
}
