#include "Ping.h"
#if CT_FEATURE_PING

#include "../../Fields.h"
#include <atomic>
#include <mutex>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#include <WiFi.h>
#include <lwip/inet.h>
#include <lwip/ip_addr.h>
#include <ping/ping_sock.h>
#endif

namespace CT::Ping {
static constexpr size_t QueueCap = 16;

struct Session {
  std::atomic<State> state{State::Idle};
  std::mutex mu;
  Event queue[QueueCap]{};
  size_t qHead = 0, qTail = 0, qCount = 0;
  Summary summary{};
  uint32_t plannedCount = 0;
#ifdef ARDUINO_ARCH_ESP32
  esp_ping_handle_t handle = nullptr;
#else
  uint32_t simSeq = 0;
  bool simHandleOpen = false;
#endif
};

static Session s;

static void pushEvent(const Event &ev) {
  std::lock_guard<std::mutex> lk(s.mu);
  if (s.qCount == QueueCap) {
    // Preserve Done if queue is full by dropping the oldest non-Done entry.
    s.qHead = (s.qHead + 1) % QueueCap;
    --s.qCount;
  }
  s.queue[s.qTail] = ev;
  s.qTail = (s.qTail + 1) % QueueCap;
  ++s.qCount;
}

static bool isIpv6Literal(const char *host) {
  return host && strchr(host, ':') != nullptr;
}

Result parseArgs(const char *args, Request &out) {
  out = Request{};
  if (!args) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
  const char *p = args;
  while (*p == ' ') ++p;
  if (!*p) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};

  bool seenCount = false;
  while (*p == '-') {
    if (p[1] == 'c' && (p[2] == ' ' || p[2] == 0)) {
      if (seenCount) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
      seenCount = true;
      p += 2;
      while (*p == ' ') ++p;
      if (!*p) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
      const char *start = p;
      while (*p && *p != ' ') {
        if (*p < '0' || *p > '9') return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
        ++p;
      }
      size_t len = size_t(p - start);
      if (!len || len > 4) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
      char num[5]{};
      memcpy(num, start, len);
      unsigned long val = strtoul(num, nullptr, 10);
      if (val < MinCount || val > MaxCount) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
      out.count = uint32_t(val);
      while (*p == ' ') ++p;
    } else {
      return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
    }
  }

  if (!*p) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
  const char *hostStart = p;
  while (*p && *p != ' ') ++p;
  size_t hostLen = size_t(p - hostStart);
  while (*p == ' ') ++p;
  if (*p) return {Status::Invalid, CT_TEXT(PingInvalidArgs)}; // reject trailing args
  if (!hostLen || hostLen >= sizeof(out.host)) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};

  memcpy(out.host, hostStart, hostLen);
  out.host[hostLen] = 0;

  if (isIpv6Literal(out.host)) return {Status::Invalid, CT_TEXT(PingIpv6Unsupported)};
  if (!validHost(out.host)) return {Status::Invalid, CT_TEXT(PingInvalidArgs)};
  return {Status::Ok};
}

State state() { return s.state.load(); }
bool active() {
  State st = s.state.load();
  return st == State::Running || st == State::Cancelling;
}
const char *targetIp() { return s.summary.ip; }

bool popEvent(Event &out) {
  std::lock_guard<std::mutex> lk(s.mu);
  if (!s.qCount) return false;
  out = s.queue[s.qHead];
  s.qHead = (s.qHead + 1) % QueueCap;
  --s.qCount;
  return true;
}

#ifdef ARDUINO_ARCH_ESP32
static void onPingSuccess(esp_ping_handle_t hdl, void *) {
  uint16_t seqno = 0;
  uint8_t ttl = 0;
  uint32_t recvLen = 0, elapsed = 0;
  esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO, &seqno, sizeof seqno);
  esp_ping_get_profile(hdl, ESP_PING_PROF_TTL, &ttl, sizeof ttl);
  esp_ping_get_profile(hdl, ESP_PING_PROF_SIZE, &recvLen, sizeof recvLen);
  esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &elapsed, sizeof elapsed);
  {
    std::lock_guard<std::mutex> lk(s.mu);
    ++s.summary.sent;
    ++s.summary.received;
    if (s.summary.received == 1 || elapsed < s.summary.minRtt) s.summary.minRtt = elapsed;
    if (elapsed > s.summary.maxRtt) s.summary.maxRtt = elapsed;
    s.summary.sumRtt += elapsed;
  }
  pushEvent({Event::Type::Reply, seqno, uint16_t(ttl), recvLen, elapsed});
}

static void onPingTimeout(esp_ping_handle_t hdl, void *) {
  uint16_t seqno = 0;
  esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO, &seqno, sizeof seqno);
  {
    std::lock_guard<std::mutex> lk(s.mu);
    ++s.summary.sent;
  }
  pushEvent({Event::Type::Timeout, seqno, 0, 0, 0});
}

static void onPingEnd(esp_ping_handle_t, void *) {
  s.state.store(State::Finished);
  pushEvent({Event::Type::Done, 0, 0, 0, 0});
}

Result start(const Request &req, bool wifiOnline) {
  if (!wifiOnline) return {Status::Denied, CT_TEXT(OfflineConnectWiFiFirst)};
  if (s.state.load() != State::Idle) return {Status::Busy, CT_TEXT(PingBusy)};

  IPAddress addr;
  if (!addr.fromString(req.host)) {
    if (!WiFi.hostByName(req.host, addr)) {
      return {Status::Failed, CT_TEXT(PingDnsFailed)};
    }
  }

  {
    std::lock_guard<std::mutex> lk(s.mu);
    s.qHead = s.qTail = s.qCount = 0;
    s.summary = Summary{};
    strlcpy(s.summary.host, req.host, sizeof s.summary.host);
    snprintf(s.summary.ip, sizeof s.summary.ip, "%u.%u.%u.%u",
             addr[0], addr[1], addr[2], addr[3]);
    s.plannedCount = req.count;
  }

  ip_addr_t target{};
  IP_ADDR4(&target, addr[0], addr[1], addr[2], addr[3]);

  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  cfg.target_addr = target;
  cfg.count = req.count;
  cfg.interval_ms = IntervalMs;
  cfg.timeout_ms = TimeoutMs;
  cfg.data_size = 56;
  cfg.task_stack_size = 3072;
  cfg.task_prio = 2;

  esp_ping_callbacks_t cbs{};
  cbs.on_ping_success = onPingSuccess;
  cbs.on_ping_timeout = onPingTimeout;
  cbs.on_ping_end = onPingEnd;

  esp_ping_handle_t hdl = nullptr;
  if (esp_ping_new_session(&cfg, &cbs, &hdl) != ESP_OK || !hdl) {
    return {Status::Failed, CT_TEXT(PingFailed)};
  }
  s.handle = hdl;
  s.state.store(State::Running);
  if (esp_ping_start(hdl) != ESP_OK) {
    esp_ping_delete_session(hdl);
    s.handle = nullptr;
    s.state.store(State::Idle);
    return {Status::Failed, CT_TEXT(PingFailed)};
  }
  return {Status::Pending};
}

void cancel() {
  State expected = State::Running;
  if (s.state.compare_exchange_strong(expected, State::Cancelling)) {
    {
      std::lock_guard<std::mutex> lk(s.mu);
      s.summary.cancelled = true;
    }
    if (s.handle) esp_ping_stop(s.handle);
  }
}

void finish(Summary &out) {
  if (s.handle) {
    esp_ping_delete_session(s.handle);
    s.handle = nullptr;
  }
  {
    std::lock_guard<std::mutex> lk(s.mu);
    out = s.summary;
    s.qHead = s.qTail = s.qCount = 0;
  }
  s.state.store(State::Idle);
}
#else
static SimConfig gSim;

SimConfig &sim() { return gSim; }

void simReset() {
  if (s.simHandleOpen) {
    s.simHandleOpen = false;
    if (gSim.activeHandles > 0) --gSim.activeHandles;
  }
  gSim = SimConfig{};
  std::lock_guard<std::mutex> lk(s.mu);
  s.qHead = s.qTail = s.qCount = 0;
  s.summary = Summary{};
  s.plannedCount = 0;
  s.simSeq = 0;
  s.state.store(State::Idle);
}

static bool parseIpv4(const char *host) {
  unsigned a = 0, b = 0, c = 0, d = 0;
  char tail = 0;
  return sscanf(host, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) == 4 &&
         a <= 255 && b <= 255 && c <= 255 && d <= 255;
}

Result start(const Request &req, bool wifiOnline) {
  if (!wifiOnline) return {Status::Denied, CT_TEXT(OfflineConnectWiFiFirst)};
  if (s.state.load() != State::Idle) return {Status::Busy, CT_TEXT(PingBusy)};
  const bool literal = parseIpv4(req.host);
  if (!literal && gSim.dnsFail) return {Status::Failed, CT_TEXT(PingDnsFailed)};
  if (gSim.startFail) return {Status::Failed, CT_TEXT(PingFailed)};

  {
    std::lock_guard<std::mutex> lk(s.mu);
    s.qHead = s.qTail = s.qCount = 0;
    s.summary = Summary{};
    snprintf(s.summary.host, sizeof s.summary.host, "%s", req.host);
    snprintf(s.summary.ip, sizeof s.summary.ip, "%s", literal ? req.host : gSim.resolvedIp);
    s.plannedCount = req.count;
    s.simSeq = 0;
  }
  s.simHandleOpen = true;
  ++gSim.activeHandles;
  ++gSim.totalSessions;
  s.state.store(State::Running);
  return {Status::Pending};
}

void cancel() {
  State expected = State::Running;
  if (s.state.compare_exchange_strong(expected, State::Cancelling)) {
    {
      std::lock_guard<std::mutex> lk(s.mu);
      s.summary.cancelled = true;
    }
    s.state.store(State::Finished);
    pushEvent({Event::Type::Done, 0, 0, 0, 0});
  }
}

void simStep() {
  if (s.state.load() != State::Running) return;
  uint32_t seq = ++s.simSeq;
  bool dropped = (seq <= 32) && ((gSim.dropMask & (1u << (seq - 1))) != 0);
  if (dropped) {
    {
      std::lock_guard<std::mutex> lk(s.mu);
      ++s.summary.sent;
    }
    pushEvent({Event::Type::Timeout, uint16_t(seq), 0, 0, 0});
  } else {
    uint32_t rtt = gSim.replyRttMs + (seq % 3);
    {
      std::lock_guard<std::mutex> lk(s.mu);
      ++s.summary.sent;
      ++s.summary.received;
      if (s.summary.received == 1 || rtt < s.summary.minRtt) s.summary.minRtt = rtt;
      if (rtt > s.summary.maxRtt) s.summary.maxRtt = rtt;
      s.summary.sumRtt += rtt;
    }
    pushEvent({Event::Type::Reply, uint16_t(seq), gSim.replyTtl, 64, rtt});
  }
  if (seq >= s.plannedCount) {
    s.state.store(State::Finished);
    pushEvent({Event::Type::Done, 0, 0, 0, 0});
  }
}

void finish(Summary &out) {
  if (s.simHandleOpen) {
    s.simHandleOpen = false;
    if (gSim.activeHandles > 0) --gSim.activeHandles;
  }
  {
    std::lock_guard<std::mutex> lk(s.mu);
    out = s.summary;
    s.qHead = s.qTail = s.qCount = 0;
  }
  s.state.store(State::Idle);
}
#endif
} // namespace CT::Ping

#endif // CT_FEATURE_PING
