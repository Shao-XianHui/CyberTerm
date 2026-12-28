#include "src/config/Board.h"
#if CT_RLCD_42C
#include <Arduino.h>
#include <SPI.h>
#include <U8g2lib.h>
#include "ST7306.h"

namespace CT::ST7306 {
namespace {
using Board::sck;
using Board::mosi;
using Board::dc;
using Board::cs;
using Board::rst;
constexpr uint32_t clockHz=40000000;
SPIClass bus(HSPI);
U8G2 display;

// Waveshare ESP32-S3-Touch-RLCD-4.2C @ da661b2, esp_lcd_st7306.c
// and board_config. HPM, MADCTL 0x48, inversion off.
struct Register { uint8_t cmd, count, data[10]; };
constexpr Register init[]={
  {0xd6,2,{0x17,0x02}}, {0xd1,1,{0x01}}, {0xc0,2,{0x12,0x0a}},
  {0xc1,4,{0x73,0x3e,0x3c,0x3c}}, {0xc2,4,{0x00,0x21,0x23,0x23}},
  {0xc4,4,{0x32,0x5c,0x5a,0x5a}}, {0xc5,4,{0x32,0x35,0x37,0x37}},
  {0xd8,2,{0xa6,0xe9}}, {0xb2,1,{0x12}},
  {0xb3,10,{0xe5,0xf6,0x17,0x77,0x77,0x77,0x77,0x77,0x77,0x71}},
  {0xb4,8,{0x05,0x46,0x77,0x77,0x77,0x77,0x76,0x45}},
  {0x62,3,{0x32,0x03,0x1f}}, {0xb7,1,{0x13}}, {0xb0,1,{0x64}},
  {0x11,0,{}}, {0xc9,1,{0}}, {0x36,1,{0x48}}, {0x3a,1,{0x11}},
  {0xb9,1,{0x20}}, {0xb8,1,{0x29}},
  {0x2a,2,{0x05,0x36}}, {0x2b,2,{0,0xc7}},
  {0x35,1,{0}}, {0xd0,1,{0xff}}, {0x38,0,{}}, {0x29,0,{}},
  {0x20,0,{}}, {0xbb,1,{0x4f}}, {0x29,0,{}}, {0x20,0,{}}
};

void command(const Register &reg){
  digitalWrite(dc,LOW);
  digitalWrite(cs,LOW);
  bus.transfer(reg.cmd);
  digitalWrite(dc,HIGH);
  for(unsigned i=0;i<reg.count;i++)bus.transfer(reg.data[i]);
  digitalWrite(cs,HIGH);
}

void refresh(){
  // One full window and one continuous RAMWR. No 30 kB internal allocation.
  alignas(4) static uint8_t stripe[stripeBytes];
  bus.beginTransaction(SPISettings(clockHz,MSBFIRST,SPI_MODE0));
  command({0x2a,2,{0x05,0x36}});
  command({0x2b,2,{0,0xc7}});
  digitalWrite(dc,LOW);
  digitalWrite(cs,LOW);
  bus.transfer(0x2c);
  digitalWrite(dc,HIGH);
  for(int pos=0;pos<bufferBytes;pos+=stride){
    packStripe(stripe,display.getBufferPtr()+pos,ink->bits+pos);
    bus.writeBytes(stripe,sizeof stripe);
  }
  digitalWrite(cs,HIGH);
  bus.endTransaction();
}

uint8_t callback(u8x8_t *u,uint8_t msg,uint8_t,void *){
  switch(msg){
    case U8X8_MSG_DISPLAY_SETUP_MEMORY:{
      static u8x8_display_info_t info{};
      info.chip_disable_level=1;
      info.sck_clock_hz=clockHz;
      info.tile_width=stride/8;info.tile_height=width/8;
      info.pixel_width=height;info.pixel_height=width;
      u8x8_d_helper_display_setup_memory(u,&info);
      break;
    }
    case U8X8_MSG_DISPLAY_INIT:
      digitalWrite(rst,HIGH);delay(10);
      digitalWrite(rst,LOW);delay(10);
      digitalWrite(rst,HIGH);delay(10);
      bus.beginTransaction(SPISettings(clockHz,MSBFIRST,SPI_MODE0));
      for(const auto &reg:init){
        command(reg);
        if(reg.cmd==0x11)delay(120);
      }
      bus.endTransaction();
      break;
    case U8X8_MSG_DISPLAY_DRAW_TILE:break; // sendBuffer ends with REFRESH
    case U8X8_MSG_DISPLAY_REFRESH:refresh();break;
    default:return 0;
  }
  return 1;
}
} // namespace

U8G2 *begin(){
  // Keep the console's PSRAM diagnostic visible even on a misconfigured board.
  ink=static_cast<Ink*>(psramFound()?ps_calloc(1,sizeof(Ink)):calloc(1,sizeof(Ink)));
  if(!ink)return nullptr;
  auto *pixels=static_cast<uint8_t*>(calloc(bufferBytes,1));
  if(!pixels){free(ink);ink=nullptr;return nullptr;}
  pinMode(dc,OUTPUT);pinMode(cs,OUTPUT);pinMode(rst,OUTPUT);
  digitalWrite(cs,HIGH);
  if(!bus.begin(sck,-1,mosi,-1)){
    free(pixels);free(ink);ink=nullptr;
    return nullptr;
  }
  auto *u=display.getU8g2();
  u8x8_Setup(u8g2_GetU8x8(u),callback,u8x8_dummy_cb,u8x8_dummy_cb,u8x8_dummy_cb);
  u8g2_SetupBuffer(u,pixels,width/8,u8g2_ll_hvline_vertical_top_lsb,U8G2_R1);
  u8g2_InitDisplay(u);
  return &display;
}
} // namespace CT::ST7306
#endif
