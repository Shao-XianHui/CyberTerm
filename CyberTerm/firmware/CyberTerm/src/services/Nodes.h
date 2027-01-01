#pragma once
#include "Vfs.h"
#include "SharedWire.h"
#include "../config/Board.h"
#include "../../Version.h"
#ifdef ARDUINO_ARCH_ESP32
#include <Wire.h>
#include <esp_timer.h>
#endif

namespace CT::Vfs {
// SHTC3, temperature first, normal power without clock stretching.
// Reject a partial frame even when the requested word happened to arrive.
inline bool validWord(const uint8_t *p){
  uint8_t crc=0xff;
  for(int j=0;j<2;++j){
    crc^=p[j];
    for(int i=0;i<8;++i)crc=(crc<<1)^((crc&128)?0x31:0);
  }
  return crc==p[2];
}
#ifndef ARDUINO_ARCH_ESP32
inline uint8_t sample[6]{};
inline Status sensorStatus=Status::Failed;
#endif
inline Status measure(bool temp,int &tenths){
  SharedWire::Guard guard;
  if(!guard)return Status::Busy;
#ifdef ARDUINO_ARCH_ESP32
  if(!guard.begin())return Status::Failed;
  auto send=[](uint16_t op){
    Wire.beginTransmission(0x70);
    Wire.write(uint8_t(op>>8));Wire.write(uint8_t(op));
    return Wire.endTransmission();
  };
  if(send(0x3517))return Status::Failed;
  delayMicroseconds(250);
  bool ready=send(0x7866)==0;
  uint8_t sample[6]{};
  if(ready){
    delay(15);
    ready=Wire.requestFrom(uint8_t(0x70),size_t(6))==6;
    if(ready)for(auto &v:sample)v=uint8_t(Wire.read());
  }
  send(0xb098);
  if(!ready)return Status::Timeout;
#else
  if(sensorStatus!=Status::Ok)return sensorStatus;
#endif
  if(!validWord(sample) || !validWord(sample+3))return Status::Failed;
  const uint8_t *p=sample+(temp?0:3);
  int raw=p[0]*256+p[1];
  tenths=((raw*(temp?1750:1000)+32768)>>16)-(temp?450:0);
  return Status::Ok;
}
inline uint64_t uptimeSeconds(){
#ifdef ARDUINO_ARCH_ESP32
  return uint64_t(esp_timer_get_time()/1000000ULL);
#else
  static uint32_t lastMs=0;
  static uint64_t highMs=0;
  uint32_t cur=millis();
  if(cur<lastMs)highMs+=0x100000000ULL;
  lastMs=cur;
  return (highMs+cur)/1000ULL;
#endif
}
inline Result snapshot(const Target &node){
  const char *file=node.relative();
  static char buf[156];
  if(node.kind==Kind::Dev && (!strcmp(file,"temperature") || !strcmp(file,"humidity"))){
    int value=0;
    auto status=measure(*file=='t',value);
    if(status!=Status::Ok)return {status,CT_TEXT(SensorUnavailable)};
    snprintf(buf,sizeof buf,"%s%d.%d",value<0?"-":"",abs(value)/10,abs(value)%10);
  }else if(node.kind!=Kind::Proc)return {Status::Failed,CT_TEXT(FileOrFolderNotFound)};
  else if(!strcmp(file,"version"))return {Status::Ok,buildVersion()};
  else if(!strcmp(file,"cpuinfo"))return {Status::Ok,"ESP32-S3 Xtensa LX7 x2"};
  else if(!strcmp(file,"uptime")){
    snprintf(buf,sizeof buf,"%llu",(unsigned long long)uptimeSeconds());
  }else if(!strcmp(file,"meminfo")){
#ifdef ARDUINO_ARCH_ESP32
    unsigned heap=ESP.getHeapSize(),block=ESP.getMaxAllocPsram();
#else
    unsigned heap=327680,block=ESP.getFreePsram();
#endif
    snprintf(buf,sizeof buf,"Bytes: total free largest\nInternal %u %u %u\nPSRAM %u %u %u",
             heap,unsigned(ESP.getFreeHeap()),unsigned(ESP.getMaxAllocHeap()),
             unsigned(ESP.getPsramSize()),unsigned(ESP.getFreePsram()),block);
  }else return {Status::Failed,CT_TEXT(FileOrFolderNotFound)};
  return {Status::Ok,buf};
}
}
