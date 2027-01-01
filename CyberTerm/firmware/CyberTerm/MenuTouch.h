#pragma once
#include "src/config/Board.h"
#if CT_RLCD_42C
#include <stdint.h>
#include "src/services/SharedWire.h"

namespace CT::MenuTouch {
struct Sample {int count,x,y,id=0;};
inline Sample decode(const uint8_t *data){
  int count=data[2]&15;
  if(count!=1)return {count,0,0};
  int id=data[5]>>4;
  if(id>1)return {-1,0,0};
  if(data[3]&0x40)return {0,0,0,id}; // release events 1 and 3
  int x=((data[3]&15)<<8)|data[4], y=((data[5]&15)<<8)|data[6];
  if(x>=400 || y>=300)return {-1,0,0};
  // Waveshare bsp_touch_process_coordinates, board revision da661b2.
  if(x<140 && y>200)y+=(140-x)*(y-200)*60/(140*95);
  return {1,x,y>299?299:y,id};
}

#ifdef ARDUINO_ARCH_ESP32
inline bool read(Sample &sample){
  CT::SharedWire::Guard bus;
  if(!bus || !bus.begin())return false;
  constexpr uint8_t address=0x15;
  uint8_t data[10];
  auto timeout=Wire.getTimeOut();
  Wire.setTimeOut(8);
  // First two five-byte blocks contain the count and first contact.
  bool ok=true;
  for(uint8_t offset=0;offset<sizeof data;offset+=5){
    Wire.beginTransmission(address);
    Wire.write(offset);
    if(Wire.endTransmission()!=0 || Wire.requestFrom(address,size_t(5))!=5){
      ok=false;break;
    }
    for(int i=0;i<5;i++)data[offset+i]=uint8_t(Wire.read());
    if(offset==0 && (data[2]&15)!=1)break;
  }
  Wire.setTimeOut(timeout);
  if(ok)sample=decode(data);
  return ok;
}
#endif

enum class Action {None,Tap,Back};
struct Gesture {
  enum State {Blocked,Ready,Tracking} state=Blocked;
  uint32_t start=0,last=0;
  int x=0,y=0,endX=0,endY=0,id=0;
  bool tap=false;
  void cancel(){state=Blocked;}
  Action feed(Sample s,uint32_t now){
    if(state==Tracking && (now-last>100 || now-start>700))cancel();
    last=now;
    if(s.count==0){
      bool tracked=state==Tracking;
      state=Ready;
      if(!tracked)return Action::None;
      if(endX-x>=72)return Action::Back;
      if(tap && now-start<=400)return Action::Tap;
      return Action::None;
    }
    if(s.count!=1 || s.x<0 || s.x>=400 || s.y<0 || s.y>=300)cancel();
    if(state==Blocked)return Action::None;
    if(state==Ready){
      state=Tracking;start=now;x=s.x;y=s.y;id=s.id;tap=true;
    }
    if(s.id!=id)cancel();
    endX=s.x;endY=s.y;
    int dx=endX-x,dy=endY-y;
    if(dx<-12 || dy<-32 || dy>32)cancel();
    if(dx>12 || dy<-12 || dy>12)tap=false;
    return Action::None;
  }
};

// Register only visible menu rows. Never retain a reference to a local cursor.
struct Menu {
  struct Row {int16_t top,height,index;};
  Row rows[12];
  int count=0;
  int *cursor=nullptr;
  bool home=false;
  void clear(){count=0;cursor=nullptr;home=false;}
  void add(int &selection,int index,int top,bool tile=false){
    if(count>=12 || (cursor && cursor!=&selection))return;
    cursor=&selection;home=tile;
    rows[count++]={int16_t(top),int16_t(tile?38:21),int16_t(index)};
  }
  int hit(int x,int y)const{
    int margin=home?12:8;
    if(x<margin || x>=400-margin)return -1;
    for(int i=0;i<count;i++)
      if(y>=rows[i].top && y<rows[i].top+rows[i].height)return i;
    return -1;
  }
};
}
#endif
