#include "TunnelAuth.h"
#include "../../Profiles.h"
#include "../../Remote.h"
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/gcm.h>
#include <stdio.h>
#include <string.h>

namespace CT::TunnelAuth {

static Preferences sDb;
static bool sReady = false;
static bool sDamaged = false;
static bool sHasConfig = false;
static bool sHasKey = false;
static uint32_t sCfgGen = 0;
static uint32_t sKeyGen = 0;
static char sKeyFinger[56]{};
static char sKeyPub[128]{};

ClientKey::~ClientKey() { Profiles::wipe(pem, sizeof pem); }

bool validHost(const char *host) {
  if (!host || !*host) return false;
  size_t len = strlen(host);
  if (len == 0 || len > 96) return false;
  if (host[0] == '.' || host[len - 1] == '.' || host[0] == '-' || host[len - 1] == '-')
    return false;
  for (size_t i = 0; i < len; ++i) {
    char c = host[i];
    bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '-';
    if (!ok) return false;
    if (c == '.' && i > 0 && host[i - 1] == '.') return false;
  }
  return true;
}

bool validProxyName(const char *name) {
  if (!name || !*name) return false;
  size_t len = strlen(name);
  if (len == 0 || len > 32) return false;
  char c0 = name[0];
  bool startOk = (c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z') || (c0 >= '0' && c0 <= '9');
  if (!startOk) return false;
  for (size_t i = 1; i < len; ++i) {
    char c = name[i];
    bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_';
    if (!ok) return false;
  }
  return true;
}

bool validPorts(uint16_t gatewayPort, uint16_t remotePort) {
  return gatewayPort >= 1 && remotePort >= 1 && gatewayPort != remotePort;
}

bool validFinger(const char *finger) {
  if (!finger || strlen(finger) != 50 || strncmp(finger, "SHA256:", 7) != 0) return false;
  for (size_t i = 7; i < 50; ++i) {
    char c = finger[i];
    bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '+' || c == '/';
    if (!ok) return false;
  }
  return true;
}

bool Config::valid() const {
  return version == RecordVersion && generation > 0 &&
         !host[sizeof(host) - 1] && validHost(host) &&
         validPorts(gatewayPort, remotePort) &&
         !proxyName[sizeof(proxyName) - 1] && validProxyName(proxyName) &&
         !hostFinger[sizeof(hostFinger) - 1] && validFinger(hostFinger) &&
         !approvedSsid[sizeof(approvedSsid) - 1] &&
         keepOnLock <= 1 && autoConnect <= 1 &&
         (!autoConnect || keepOnLock);
}

bool ClientKey::valid() const {
  return version == RecordVersion && generation > 0 &&
         *pem && !pem[sizeof(pem) - 1] &&
         *pub && !pub[sizeof(pub) - 1] && !strncmp(pub, "ssh-ed25519 ", 12) &&
         !finger[sizeof(finger) - 1] && validFinger(finger);
}

template <class T>
struct SealedRecord {
  uint8_t iv[12]{};
  uint8_t tag[16]{};
  uint8_t data[sizeof(T)]{};

  bool crypt(const char *id, T &rec, bool encrypt) {
    if (!sReady) return false;
    uint8_t key[32]{};
    bool ok = false;
    const char *keyName = "tkey1";
    if (encrypt && !sDb.isKey(keyName)) {
      esp_fill_random(key, sizeof key);
      if (sDb.putBytes(keyName, key, sizeof key) != sizeof key) {
        Profiles::wipe(key, sizeof key);
        return false;
      }
    }
    if (sDb.getBytes(keyName, key, sizeof key) == sizeof key) {
      mbedtls_gcm_context ctx;
      mbedtls_gcm_init(&ctx);
      if (!mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256)) {
        const auto *aad = reinterpret_cast<const uint8_t *>(id);
        auto *p = reinterpret_cast<uint8_t *>(&rec);
        if (encrypt) {
          esp_fill_random(iv, sizeof iv);
          ok = !mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, sizeof data,
                                          iv, sizeof iv, aad, strlen(id), p, data, sizeof tag, tag);
        } else {
          ok = !mbedtls_gcm_auth_decrypt(&ctx, sizeof data, iv, sizeof iv,
                                         aad, strlen(id), tag, sizeof tag, data, p);
        }
      }
      mbedtls_gcm_free(&ctx);
    }
    Profiles::wipe(key, sizeof key);
    if (!encrypt && !ok) Profiles::wipe(&rec, sizeof rec);
    return ok;
  }
};

void begin() {
  if (!sReady) sReady = sDb.begin("cttunnel", false);
  sDamaged = !sReady;
  sHasConfig = false;
  sHasKey = false;
  sKeyFinger[0] = 0;
  sKeyPub[0] = 0;
  if (!sReady) return;

  if (sDb.isKey("tcfg1")) {
    Config cfg{};
    if (readConfig(cfg)) {
      sHasConfig = true;
      sCfgGen = cfg.generation;
    } else {
      sDamaged = true;
    }
  }
  if (sDb.isKey("tck1")) {
    ClientKey ck{};
    if (readClientKey(ck)) {
      sHasKey = true;
      sKeyGen = ck.generation;
      strlcpy(sKeyFinger, ck.finger, sizeof sKeyFinger);
      strlcpy(sKeyPub, ck.pub, sizeof sKeyPub);
    } else {
      sDamaged = true;
    }
  }
}

bool ready() { return sReady; }
bool damaged() { return sDamaged; }
bool hasConfig() { return sReady && !sDamaged && sHasConfig; }
bool hasClientKey() { return sReady && !sDamaged && sHasKey; }

bool readConfig(Config &out) {
  if (!sReady || !sDb.isKey("tcfg1")) return false;
  SealedRecord<Config> blob{};
  return sDb.getBytes("tcfg1", &blob, sizeof blob) == sizeof blob &&
         blob.crypt("tcfg1", out, false) && out.valid();
}

bool saveConfig(Config &cfg) {
  if (!sReady) return false;
  cfg.version = RecordVersion;
  cfg.generation = sCfgGen + 1;
  if (!cfg.valid()) return false;
  SealedRecord<Config> blob{};
  if (!blob.crypt("tcfg1", cfg, true) || sDb.putBytes("tcfg1", &blob, sizeof blob) != sizeof blob)
    return false;
  Config verify{};
  if (!readConfig(verify) || verify.generation != cfg.generation ||
      strcmp(verify.host, cfg.host) != 0 || verify.remotePort != cfg.remotePort ||
      verify.autoConnect != cfg.autoConnect || verify.keepOnLock != cfg.keepOnLock) {
    return false;
  }
  sHasConfig = true;
  sCfgGen = cfg.generation;
  sDamaged = false;
  return true;
}

bool clearConfig() {
  if (!sReady) return false;
  if (sDb.isKey("tcfg1") && !sDb.remove("tcfg1")) return false;
  if (sDb.isKey("tcfg1")) return false;
  sHasConfig = false;
  ++sCfgGen;
  return true;
}

bool disableAutoConnect() {
  Config cfg{};
  if (!readConfig(cfg)) return true;
  if (!cfg.autoConnect) return true;
  cfg.autoConnect = 0;
  return saveConfig(cfg);
}

bool clientKeyFingerprint(char *out, size_t cap) {
  if (!hasClientKey() || !out || cap < 51) return false;
  strlcpy(out, sKeyFinger, cap);
  return true;
}

bool clientPublicKey(char *out, size_t cap) {
  if (!hasClientKey() || !out || cap < 32) return false;
  strlcpy(out, sKeyPub, cap);
  return true;
}

bool readClientKey(ClientKey &out) {
  if (!sReady || !sDb.isKey("tck1")) return false;
  SealedRecord<ClientKey> blob{};
  return sDb.getBytes("tck1", &blob, sizeof blob) == sizeof blob &&
         blob.crypt("tck1", out, false) && out.valid();
}

bool saveClientKey(const char *pem, const char *pub, const char *finger) {
  if (!sReady || !pem || !pub || !finger) return false;
  ClientKey ck{};
  ck.version = RecordVersion;
  ck.generation = sKeyGen + 1;
  strlcpy(ck.pem, pem, sizeof ck.pem);
  strlcpy(ck.pub, pub, sizeof ck.pub);
  strlcpy(ck.finger, finger, sizeof ck.finger);
  if (!ck.valid()) return false;
  SealedRecord<ClientKey> blob{};
  if (!blob.crypt("tck1", ck, true) || sDb.putBytes("tck1", &blob, sizeof blob) != sizeof blob)
    return false;
  ClientKey verify{};
  if (!readClientKey(verify) || verify.generation != ck.generation || strcmp(verify.finger, ck.finger) != 0)
    return false;
  sHasKey = true;
  sKeyGen = ck.generation;
  strlcpy(sKeyFinger, ck.finger, sizeof sKeyFinger);
  strlcpy(sKeyPub, ck.pub, sizeof sKeyPub);
  sDamaged = false;
  return true;
}

bool generateClientKey() {
  if (!sReady) return false;
  char pem[512]{}, pub[128]{}, finger[56]{};
  bool ok = Remote::generateKey(pem, sizeof pem, pub, sizeof pub, finger, sizeof finger);
  if (ok) ok = saveClientKey(pem, pub, finger);
  Profiles::wipe(pem, sizeof pem);
  return ok;
}

bool eraseClientKey() {
  if (!sReady) return false;
  if (sDb.isKey("tck1") && !sDb.remove("tck1")) return false;
  if (sDb.isKey("tck1")) return false;
  sHasKey = false;
  sKeyFinger[0] = 0;
  sKeyPub[0] = 0;
  ++sKeyGen;
  return true;
}

bool clearAll() {
  ++sCfgGen;
  ++sKeyGen;
  sHasConfig = false;
  sHasKey = false;
  sKeyFinger[0] = 0;
  sKeyPub[0] = 0;
  if (!sReady) sReady = sDb.begin("cttunnel", false);
  if (!sReady) return false;
  bool ok = sDb.clear();
  sDamaged = !ok;
  return ok;
}

#ifndef ARDUINO_ARCH_ESP32
void simSetFailWrite(bool fail) { sDb.failWrite = fail; }
#endif

} // namespace CT::TunnelAuth
