#pragma once
#include "../config/FeaturesConfig.h"
#include "../command/Engine.h"
#include "TunnelAuth.h"
#include <stddef.h>
#include <stdint.h>

namespace CT::Tunnel {

enum class State : uint8_t {
  Off,
  Starting,
  WaitingNetwork,
  WaitingResource,
  Connecting,
  Authenticating,
  Registering,
  Online,
  Backoff,
  Blocked,
  Stopping
};

enum class ErrorKind : uint8_t {
  None,
  Transient,
  HostKeyMismatch,
  AuthDenied,
  PortConflict,
  PolicyDenied,
  ProtocolError,
  LowResource
};

struct Snapshot {
  State state = State::Off;
  ErrorKind lastErrorKind = ErrorKind::None;
  const char *lastError = nullptr;
  char host[97]{};
  uint16_t gatewayPort = 0;
  uint16_t remotePort = 0;
  char proxyName[33]{};
  uint16_t loopbackPort = 0;
  bool registered = false;
  bool activeUser = false;
  bool keepOnLock = false;
  bool autoConnect = false;
  uint32_t generation = 0;
  uint32_t consecutiveFailures = 0;
  uint32_t nextRetryInSec = 0;
  uint32_t operationId = 0;
};

// Pure deterministic backoff calculator (STEP 09: 2,4,8,16,32,60s + <=20% jitter,
// cap 60s; 10 consecutive failures -> 300s cooldown; 120s online resets count).
struct BackoffTracker {
  static constexpr uint32_t LadderMs[6] = {2000, 4000, 8000, 16000, 32000, 60000};
  static constexpr uint32_t MaxBackoffMs = 60000;
  static constexpr uint32_t CooldownMs = 300000;
  static constexpr uint32_t StableResetMs = 120000;
  static constexpr uint32_t CooldownThreshold = 10;

  uint32_t failures = 0;
  uint32_t onlineSinceMs = 0;
  uint32_t waitStartMs = 0;
  uint32_t waitDurationMs = 0;
  bool waiting = false;

  void reset() {
    failures = 0;
    onlineSinceMs = 0;
    waitStartMs = 0;
    waitDurationMs = 0;
    waiting = false;
  }

  // jitterPct in [0..20] adds up to 20% jitter, capped at 60s (or 300s cooldown).
  uint32_t onTransientFailure(uint32_t nowMs, uint32_t jitterPct);
  void onOnline(uint32_t nowMs);
  void tickOnline(uint32_t nowMs);
  bool retryDue(uint32_t nowMs) const;
  uint32_t remainingSec(uint32_t nowMs) const;
};

#if CT_FEATURE_TUNNEL

void begin();
void poll(bool wifiOnline, const char *ssid, uint32_t nowMs);
Snapshot snapshot();
bool isRunning();
bool isOnline();
bool hasActiveClient();
uint32_t currentGeneration();

Result start(bool wifiOnline, const char *ssid, bool locked, uint32_t nowMs);
Result stop(bool disableAutoConnect = false, const char *reason = nullptr);

void onLockOrStandby();
void onUnlock();
void onWifiState(bool online, const char *ssid, uint32_t nowMs);
void onAuthRevoked();

// Cold-boot unattended start check (requires autoConnect + keepOnLock + PIN + keys + approved Wi-Fi).
void maybeAutoStart(bool wifiOnline, const char *ssid, bool locked, uint32_t nowMs);

const char *stateName(State s);
void waitStopped();

// L2 deterministic simulation helpers (non-ESP32, non-CT_REAL_LIBSSH).
#if !defined(ARDUINO_ARCH_ESP32) && !defined(CT_REAL_LIBSSH)
bool simDeliverEvent(uint32_t gen, ErrorKind err, const char *msg, uint32_t nowMs, uint32_t jitterPct = 0);
bool simMarkOnline(uint32_t gen, uint32_t nowMs);
#endif

#else

inline void begin() {}
inline void poll(bool, const char *, uint32_t) {}
inline Snapshot snapshot() { return Snapshot{}; }
inline bool isRunning() { return false; }
inline bool isOnline() { return false; }
inline bool hasActiveClient() { return false; }
inline uint32_t currentGeneration() { return 0; }
inline Result start(bool, const char *, bool, uint32_t) { return {Status::Denied, CT_TEXT(FeatureNotBuilt)}; }
inline Result stop(bool = false, const char * = nullptr) { return {Status::Ok}; }
inline void onLockOrStandby() {}
inline void onUnlock() {}
inline void onWifiState(bool, const char *, uint32_t) {}
inline void onAuthRevoked() {}
inline void maybeAutoStart(bool, const char *, bool, uint32_t) {}
inline const char *stateName(State) { return "Off"; }
inline void waitStopped() {}

#endif // CT_FEATURE_TUNNEL

} // namespace CT::Tunnel
