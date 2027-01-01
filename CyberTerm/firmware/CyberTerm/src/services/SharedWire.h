#pragma once
#include <atomic>
#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#include <Wire.h>
#include "../config/Board.h"
#endif

namespace CT::SharedWire {
// Sound runs on another task. Own an entire transaction, never the bus lifetime.
inline std::atomic_flag occupied=ATOMIC_FLAG_INIT;
class Guard {
  bool held;
 public:
  explicit Guard(unsigned retries=0):held(!occupied.test_and_set(std::memory_order_acquire)){
#ifdef ARDUINO_ARCH_ESP32
    while(!held && retries--){
      delay(1);
      held=!occupied.test_and_set(std::memory_order_acquire);
    }
#else
    (void)retries;
#endif
  }
  Guard(const Guard&)=delete;
  Guard& operator=(const Guard&)=delete;
  explicit operator bool() const {return held;}
  ~Guard(){if(held)occupied.clear(std::memory_order_release);}
#ifdef ARDUINO_ARCH_ESP32
  bool begin() const {
    static bool initialized=false;
    if(!held)return false;
    if(!initialized)initialized=Wire.begin(Board::sda,Board::scl,Board::wireHz);
    return initialized;
  }
#endif
};
}
