#pragma once
#include <stddef.h>
#include <stdint.h>

namespace CT::TunnelAuth {

static constexpr uint32_t RecordVersion = 1;
static constexpr const char *GatewayUser = "v0";
static constexpr uint16_t ForwardPlaceholderPort = 80;

struct Config {
  uint32_t version = RecordVersion;
  uint32_t generation = 0;
  char host[97]{};
  uint16_t gatewayPort = 0;
  uint16_t remotePort = 0;
  char proxyName[33]{};
  char hostFinger[56]{};
  char approvedSsid[33]{};
  uint8_t keepOnLock = 0;
  uint8_t autoConnect = 0;
  bool valid() const;
};

struct ClientKey {
  uint32_t version = RecordVersion;
  uint32_t generation = 0;
  char pem[512]{};
  char pub[128]{};
  char finger[56]{};
  bool valid() const;
  ~ClientKey();
};

// Strict field validators per STEP 07 Section 6.
bool validHost(const char *host);
bool validProxyName(const char *name);
bool validPorts(uint16_t gatewayPort, uint16_t remotePort);
bool validFinger(const char *finger);

void begin();
bool ready();
bool damaged();

bool hasConfig();
bool readConfig(Config &out);
bool saveConfig(Config &cfg);
bool clearConfig();
bool disableAutoConnect();

bool hasClientKey();
bool clientKeyFingerprint(char *out, size_t cap);
bool clientPublicKey(char *out, size_t cap);
bool readClientKey(ClientKey &out);
bool saveClientKey(const char *pem, const char *pub, const char *finger);
bool generateClientKey();
bool eraseClientKey();

bool clearAll();

#ifndef ARDUINO_ARCH_ESP32
// Host-test fault injection for NVS write failure verification.
void simSetFailWrite(bool fail);
#endif

} // namespace CT::TunnelAuth
