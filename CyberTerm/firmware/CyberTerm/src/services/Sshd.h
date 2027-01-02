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

enum class EntryMode : uint8_t {
  None,
  Lan,
  Loopback
};

struct Snapshot {
  State state = State::Off;
  EntryMode entryMode = EntryMode::None;
  char bindIp[20]{};
  uint16_t port = 22;
  bool activeUser = false;
  bool lockStatusOnly = false;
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

// Start Loopback SSHD bound strictly to 127.0.0.1:0 (ephemeral port) for Tunnel.
Result startLoopback(bool lockStatusOnly = false);

// Stop LAN or Loopback SSHD and disconnect any active remote session.
Result stop(const char *reason = nullptr);

// Event hooks invoked by Launcher on system state transitions.
void onLockOrStandby(bool keepTunnelOnLock = false);
void onUnlock();
void onWifiState(bool connected, const char *staIpv4);
void onAuthRevoked();
void onShareChanged();

// Status string helpers (non-localized short labels).
const char *stateName(State s);
const char *entryModeName(EntryMode m);

// Wait for worker thread shutdown (used by host L3 loopback tests).
void waitStopped();

#else

inline void begin() {}
inline void poll() {}
inline Snapshot snapshot() { return Snapshot{}; }
inline bool isRunning() { return false; }
inline bool hasActiveClient() { return false; }
inline Result startLan(const char *, uint16_t = 22) { return {Status::Denied, CT_TEXT(FeatureNotBuilt)}; }
inline Result startLoopback(bool = false) { return {Status::Denied, CT_TEXT(FeatureNotBuilt)}; }
inline Result stop(const char * = nullptr) { return {Status::Ok}; }
inline void onLockOrStandby(bool = false) {}
inline void onUnlock() {}
inline void onWifiState(bool, const char *) {}
inline void onAuthRevoked() {}
inline void onShareChanged() {}
inline const char *stateName(State) { return "off"; }
inline const char *entryModeName(EntryMode) { return "None"; }
inline void waitStopped() {}

#endif // CT_FEATURE_SSHD

} // namespace CT::Sshd
