#pragma once
#include "../command/Engine.h"

namespace CT {
// One per mutually exclusive resource. All state changes run on the main task.
struct Operation {
  inline static uint32_t sequence=0;
  uint32_t serial=0,started=0;
  Result result{};
  bool active() const {return result.status==Status::Pending || result.status==Status::Confirm;}
  Result begin(uint32_t now){
    if(active())return {Status::Busy,"Operation pending"};
    if(!++sequence)++sequence;
    serial=sequence;
    started=now;
    return result={Status::Pending,nullptr,serial};
  }
  bool expired(uint32_t now,uint32_t limit) const {
    return active() && result.status==Status::Pending && uint32_t(now-started)>=limit;
  }
  bool update(uint32_t id,Status status,const char *message=nullptr){
    if(id!=serial || !active())return false;
    result={status,message,id};
    return true;
  }
};
}
