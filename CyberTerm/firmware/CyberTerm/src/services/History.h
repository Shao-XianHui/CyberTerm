#pragma once
#include "../command/Engine.h"

namespace CT::History {
constexpr size_t Capacity=100, MaxLine=128, MaxFile=8+Capacity*(MaxLine+1);
constexpr uint32_t SaveDelay=5000, RetryDelay=15000, ProbeDelay=3000;
void begin(uint32_t now);
int count();
const char *at(int newestFirst);
void record(const char *line,Result result,uint32_t now);
// Only called from idle, unlocked local UI pages.
void poll(uint32_t now);
struct Target { uint32_t serial,generation; };
Target target();
Result clear(Target confirmed);
#ifndef ARDUINO_ARCH_ESP32
size_t bufferBytes();
#endif
}
