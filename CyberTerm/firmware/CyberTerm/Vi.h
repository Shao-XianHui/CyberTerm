#pragma once
#include <stdint.h>

// Only local Normal-mode owners call this decoder. A cancelled sequence
// consumes its second key, so an invalid operator cannot trigger an action.
namespace Vi {
enum class Action { Other, Consumed, First, Last, Delete };
struct Prefix {
  char pending=0;
  unsigned count=0;
  bool discardD=false;
  void reset(){pending=0;count=0;discardD=false;}
  enum class Motion {None, Waiting, Cancel, Overflow, Invalid, Move, Line, Percent};
  Motion number(uint8_t k,uint8_t m,char c,int &value){
    if(pending)return Motion::None;
    if(m&0x55)c=0;
    if(discardD){
      discardD=false;
      if(c=='d')return Motion::Cancel;
    }
    if(c>='0' && c<='9' && (count || c!='0')){
      count=count*10+c-'0';
      if(count>9999){reset();return Motion::Overflow;}
      return Motion::Waiting;
    }
    if(!count)return Motion::None;
    value=int(count);reset();
    if(k==41)return Motion::Cancel;
    if(c=='j' || c=='k'){if(c=='k')value=-value;return Motion::Move;}
    if(c=='G')return Motion::Line;
    if(c=='%' && value<=100)return Motion::Percent;
    discardD=c=='d';
    return Motion::Invalid;
  }
  Action feed(uint8_t k,uint8_t m,char c,bool canJump,bool canDelete){
    if(m&0x55)c=0;
    if(pending){
      char first=pending;
      reset();
      if(c==first && k!=41){
        if(c=='g' && canJump)return Action::First;
        if(c=='d' && canDelete)return Action::Delete;
      }
      return Action::Consumed;
    }
    if(canJump && k==74)return Action::First;
    if(canJump && (k==77 || c=='G'))return Action::Last;
    if((canJump && c=='g') || (canDelete && c=='d')){
      pending=c;
      return Action::Consumed;
    }
    return Action::Other;
  }
};
inline int viPageStep(uint8_t k,uint8_t m,int rows){
  if(!(m&0x11) || (m&0x44))return 0;
  int half=rows>1?rows/2:1;
  switch(k){
    case 5:return -rows; // Ctrl+B
    case 9:return rows;  // Ctrl+F
    case 24:return -half;
    case 7:return half;
    default:return 0;
  }
}
inline int pageStep(uint8_t k,uint8_t m,int rows){
  if(k==75)return -rows;
  if(k==78)return rows;
  return viPageStep(k,m,rows);
}
inline int clamp(int index,int count){
  if(count<=0 || index<0)return 0;
  return index<count?index:count-1;
}
template<class Match>
int find(int count,int start,bool reverse,Match matches){
  if(count<=0)return -1;
  for(int step=1;step<=count;step++){
    int index=(start+(reverse?-step:step)+count)%count;
    if(matches(index))return index;
  }
  return -1;
}
}
