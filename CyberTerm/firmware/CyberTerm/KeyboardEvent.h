#pragma once
#include <stdint.h>

namespace K99 {
enum State : uint8_t {INIT,SCAN,CONNECT,PAIR,PIN,HID,READY,RETRY,ERROR_STATE};

// The queue copies whole records. Only HID reports (length != 0) carry time.
struct Event {
  union { int value; uint32_t at; };
  uint8_t bytes[9];
  uint8_t source,length;
  State state;
  static Event status(State state,int value){
    Event e{};
    e.state=state;e.value=value;
    return e;
  }
  static Event report(uint8_t source,uint8_t length,uint32_t at){
    Event e{};
    e.state=READY;e.at=at;e.source=source;e.length=length;
    return e;
  }
};
static_assert(sizeof(Event)==16,"K99 queue memory budget");
}
