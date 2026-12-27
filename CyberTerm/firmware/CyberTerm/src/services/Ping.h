#pragma once
#include "../config/FeaturesConfig.h"
#include "../command/Engine.h"
#include <stddef.h>
#include <stdint.h>

#if CT_FEATURE_PING

namespace CT::Ping {
static constexpr uint32_t DefaultCount = 4;
static constexpr uint32_t MinCount = 1;
static constexpr uint32_t MaxCount = 100;
static constexpr uint32_t IntervalMs = 1000;
static constexpr uint32_t TimeoutMs = 1000;

enum class State : uint8_t { Idle, Running, Cancelling, Finished };

struct Request {
  char host[97]{};
  uint32_t count = DefaultCount;
};

struct Event {
  enum class Type : uint8_t { Reply, Timeout, Done };
  Type type = Type::Reply;
  uint16_t seq = 0;
  uint16_t ttl = 0;
  uint32_t bytes = 0;
  uint32_t rttMs = 0;
};

struct Summary {
  char host[97]{};
  char ip[20]{};
  uint32_t sent = 0;
  uint32_t received = 0;
  uint32_t minRtt = 0;
  uint32_t maxRtt = 0;
  uint64_t sumRtt = 0;
  bool cancelled = false;
  bool failed = false;
};

Result parseArgs(const char *args, Request &out);
State state();
bool active();
Result start(const Request &req, bool wifiOnline);
void cancel();
bool popEvent(Event &out);
void finish(Summary &out);
const char *targetIp();

#ifndef ARDUINO_ARCH_ESP32
struct SimConfig {
  bool dnsFail = false;
  bool startFail = false;
  char resolvedIp[20] = "93.184.216.34";
  uint32_t replyRttMs = 12;
  uint16_t replyTtl = 56;
  uint32_t dropMask = 0; // bit i (0-based) drops seq i+1
  unsigned activeHandles = 0;
  unsigned totalSessions = 0;
};
SimConfig &sim();
void simReset();
void simStep();
#endif
} // namespace CT::Ping

#endif // CT_FEATURE_PING
