#pragma once
#include "../command/Engine.h"

namespace CT::History {
enum class Mode : uint8_t { Vi = 0, Shell = 1 };
constexpr size_t Capacity=100, MaxLine=128, MaxFile=8+Capacity*(MaxLine+2);
constexpr uint32_t SaveDelay=5000, RetryDelay=15000, ProbeDelay=3000;
void begin(uint32_t now);
int count();
int count(Mode mode);
const char *at(int newestFirst);
const char *at(Mode mode,int newestFirst);
void record(Mode mode,const char *line,Result result,uint32_t now);
void clearVolatile();
// Only called from idle, unlocked local UI pages.
void poll(uint32_t now);
struct Target { uint32_t serial,generation; };
Target target();
Result clear(Mode mode,Target confirmed);
#ifndef ARDUINO_ARCH_ESP32
size_t bufferBytes();
#endif
}
