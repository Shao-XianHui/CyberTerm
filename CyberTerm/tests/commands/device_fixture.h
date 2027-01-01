#pragma once
#include <string.h>
#include <stdint.h>

// Logical resources only. No pin, peripheral number or real module binding.
namespace CT::Devices {
using Board::Port;
enum Resource : uint8_t { Sense=1, Drive=2, SerialPort=4, Signals=8, Bus=16 };
struct Endpoint {
  const char *name;
  Port direction;
  uint8_t group;
  unsigned limit;
};
inline constexpr Endpoint catalog[]={
  {"gpio-in0",Port::Input,Sense,1},
  {"gpio-out0",Port::Output,Drive,3},
  {"uart0-tx",Port::Transmit,SerialPort|Signals,256},
  {"uart0-rx",Port::Receive,SerialPort|Signals,256},
  {"i2c-ext0",Port::Snapshot,Bus,4}
};
constexpr bool equal(const char *a,const char *b){
  while(*a && *a==*b){++a;++b;}
  return *a==*b;
}
constexpr bool valid(){
  for(auto &e:catalog){
    if(!e.group || !e.limit || e.limit>256 || !*e.name ||
       equal(e.name,"humidity") || equal(e.name,"temperature"))return false;
    for(auto &other:catalog){
      if(&e==&other)continue;
      if(equal(e.name,other.name) || e.direction==other.direction)return false;
      if((e.group&other.group) && (e.group!=(SerialPort|Signals) || e.group!=other.group))return false;
    }
  }
  return true;
}
static_assert(valid());
inline const Endpoint *lookup(const char *name){
  for(auto &e:catalog)if(!strcmp(e.name,name))return &e;
  return nullptr;
}
struct Fixture {
  uint32_t generation=1;
  uint8_t unavailable=0;
  bool failBegin=false,failRestore=false,failWrite=false,failRead=false;
  int starts=0,releases=0,samples=0,writes=0,transactions=0;
  int input=1,level=-1;
  // Synthetic identity, no physical address approval.
  uint8_t address=0x52;
  uint8_t bytes[16]={0,0x1b,0x80,0xff};
  unsigned returned=4,elapsedMs=1;
  bool nack=false,uncertain=false,overflow=false;
  uint8_t rx[256]{},tx[256]{};
  unsigned available=0,consumed=0,accepted=0,drained=0,quota=32;
  bool stalled=false;
  int sampleInput(){++samples;return failRead?-1:input;}
  bool writeValue(int value){
    if(failWrite)return false;
    level=value;++writes;return true;
  }
  unsigned requested=4;
  bool approved(unsigned count) const {
    return address==0x52 && count==4 && requested==count;
  }
  Status snapshot(uint8_t *dest,unsigned count,unsigned timeout){
    ++transactions;
    if(elapsedMs>timeout)return Status::Timeout;
    if(nack || returned!=count)return Status::Failed;
    memcpy(dest,bytes,count);
    return Status::Ok;
  }
  bool start(Port port){
    ++starts;
    if(port==Port::Transmit)accepted=drained=0;
    if(port==Port::Receive)available=consumed=0;
    return !failBegin;
  }
  bool restore(Port port){
    ++releases;
    if(port==Port::Output && !failRestore)level=-1;
    if(port==Port::Receive)available=0;
    return !failRestore;
  }
  unsigned send(const uint8_t *p,unsigned count){
    if(failWrite)return 0;
    if(count>quota)count=quota;
    memcpy(tx+accepted,p,count);accepted+=count;
    if(!stalled)drained=accepted;
    return count;
  }
  unsigned receive(uint8_t *p,unsigned room){
    unsigned n=available-consumed;
    if(n>room)n=room;
    memcpy(p,rx+consumed,n);consumed+=n;
    return n;
  }
};
inline Fixture adapter;
}
