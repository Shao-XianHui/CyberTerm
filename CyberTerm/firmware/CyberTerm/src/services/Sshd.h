#pragma once
#include "../config/FeaturesConfig.h"
#include "../command/Engine.h"
#include <stddef.h>
#include <stdint.h>

namespace CT::Sshd {

enum class State : uint8_t {
  Off,
  Starting,
  Listening,
  Handshake,
  AwaitPTY,
  Active,
  Closing
};

struct Snapshot {
  State state = State::Off;
  char bindIp[20]{};
  uint16_t port = 22;
  bool activeUser = false;
  uint32_t sessionStartMs = 0;
  bool shareEnabled = false;
  const char *lastError = nullptr;
  uint32_t operationId = 0;
  uint32_t authFailures = 0;
};

#if CT_FEATURE_SSHD

void begin();
void poll();
Snapshot snapshot();
bool isRunning();
bool hasActiveClient();

// Start LAN SSHD bound strictly to staIpv4:port (default 22).
// Validates PIN, Host Key, User Key, Wi-Fi IP, and resource admission.
Result startLan(const char *staIpv4, uint16_t port = 22);

// Stop LAN SSHD and disconnect any active remote session.
Result stop(const char *reason = nullptr);

// Event hooks invoked by Launcher on system state transitions.
void onLockOrStandby();
void onWifiState(bool connected, const char *staIpv4);
void onAuthRevoked();
void onShareChanged();

// Status string helper (non-localized short state label).
const char *stateName(State s);

// Wait for worker thread shutdown (used by host L3 loopback tests).
void waitStopped();

#else

inline void begin() {}
inline void poll() {}
inline Snapshot snapshot() { return Snapshot{}; }
inline bool isRunning() { return false; }
inline bool hasActiveClient() { return false; }
inline Result startLan(const char *, uint16_t = 22) { return {Status::Denied, CT_TEXT(FeatureNotBuilt)}; }
inline Result stop(const char * = nullptr) { return {Status::Ok}; }
inline void onLockOrStandby() {}
inline void onWifiState(bool, const char *) {}
inline void onAuthRevoked() {}
inline void onShareChanged() {}
inline const char *stateName(State) { return "off"; }
inline void waitStopped() {}

#endif // CT_FEATURE_SSHD

} // namespace CT::Sshd
