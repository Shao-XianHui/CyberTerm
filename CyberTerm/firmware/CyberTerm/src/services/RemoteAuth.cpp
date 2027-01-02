#include "RemoteAuth.h"
#include "UsbExchange.h"
#include "Vfs.h"
#include "../../Profiles.h"
#include "../../Remote.h"
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/gcm.h>
#include <stdio.h>
#include <string.h>

namespace CT::RemoteAuth {

static Preferences sDb;
static bool sReady = false;
static bool sDamaged = false;
static bool sHasHost = false;
static bool sHasUser = false;
static char sHostFinger[56]{};
static char sUserFinger[56]{};
static uint32_t sHostGen = 0;
static uint32_t sUserGen = 0;

HostKey::~HostKey() { Profiles::wipe(pem, sizeof pem); }
UserKey::~UserKey() { Profiles::wipe(pubB64, sizeof pubB64); }

bool HostKey::valid() const {
  return version == RecordVersion && generation > 0 &&
         *pem && !pem[sizeof(pem) - 1] &&
         *pub && !pub[sizeof(pub) - 1] && !strncmp(pub, "ssh-ed25519 ", 12) &&
         !finger[sizeof(finger) - 1] && strlen(finger) == 50 && !strncmp(finger, "SHA256:", 7);
}

bool UserKey::valid() const {
  return version == RecordVersion && generation > 0 && active == 1 &&
         !strcmp(user, RemoteUser) &&
         *pubB64 && !pubB64[sizeof(pubB64) - 1] &&
         !finger[sizeof(finger) - 1] && strlen(finger) == 50 && !strncmp(finger, "SHA256:", 7);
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
    const char *keyName = "skey1";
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

// Strict Base64 decode & encode for Ed25519 SSH wire blobs (51 bytes -> 68 b64 chars).
static int b64Val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static bool b64Decode(const char *src, size_t srcLen, uint8_t *dst, size_t dstCap, size_t &outLen) {
  outLen = 0;
  if (!src || !srcLen || (srcLen % 4) != 0) return false;
  for (size_t i = 0; i < srcLen; i += 4) {
    int v0 = b64Val(src[i]);
    int v1 = b64Val(src[i + 1]);
    int v2 = (src[i + 2] == '=') ? -2 : b64Val(src[i + 2]);
    int v3 = (src[i + 3] == '=') ? -2 : b64Val(src[i + 3]);
    if (v0 < 0 || v1 < 0 || v2 == -1 || v3 == -1) return false;
    if (v2 == -2 && v3 != -2) return false;
    if ((v2 == -2 || v3 == -2) && i + 4 != srcLen) return false;
    if (outLen >= dstCap) return false;
    dst[outLen++] = uint8_t((v0 << 2) | (v1 >> 4));
    if (v2 >= 0) {
      if (outLen >= dstCap) return false;
      dst[outLen++] = uint8_t(((v1 & 0x0f) << 4) | (v2 >> 2));
      if (v3 >= 0) {
        if (outLen >= dstCap) return false;
        dst[outLen++] = uint8_t(((v2 & 0x03) << 6) | v3);
      }
    }
  }
  return true;
}

static size_t b64Encode(const uint8_t *src, size_t len, char *dst, size_t cap, bool pad) {
  static constexpr char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t out = 0;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = uint32_t(src[i]) << 16;
    if (i + 1 < len) v |= uint32_t(src[i + 1]) << 8;
    if (i + 2 < len) v |= uint32_t(src[i + 2]);
    if (out + 4 >= cap) return 0;
    dst[out++] = T[(v >> 18) & 63];
    dst[out++] = T[(v >> 12) & 63];
    if (i + 1 < len) dst[out++] = T[(v >> 6) & 63];
    else if (pad) dst[out++] = '=';
    if (i + 2 < len) dst[out++] = T[v & 63];
    else if (pad) dst[out++] = '=';
  }
  dst[out] = 0;
  return out;
}

bool parseOwnerPubKey(const char *raw, size_t len, UserKeyPreview &out) {
  out = UserKeyPreview{};
  if (!raw || !len || len > MaxPubKeyFileBytes) return false;
  for (size_t i = 0; i < len; ++i) {
    if (raw[i] == 0) return false; // Reject NUL bytes
  }
  // Reject private key markers.
  if (len >= 10 && !strncmp(raw, "-----BEGIN", 10)) return false;

  // Locate first line end and ensure no second non-empty line exists.
  size_t lineEnd = 0;
  while (lineEnd < len && raw[lineEnd] != '\n' && raw[lineEnd] != '\r') ++lineEnd;
  for (size_t j = lineEnd; j < len; ++j) {
    if (raw[j] != '\r' && raw[j] != '\n' && raw[j] != ' ' && raw[j] != '\t')
      return false; // Multi-line file rejected
  }
  if (lineEnd < 12 || strncmp(raw, "ssh-ed25519 ", 12) != 0) return false;

  // Skip spaces between algorithm and base64 blob.
  size_t pos = 12;
  while (pos < lineEnd && (raw[pos] == ' ' || raw[pos] == '\t')) ++pos;
  size_t b64Start = pos;
  while (pos < lineEnd && raw[pos] != ' ' && raw[pos] != '\t') ++pos;
  size_t b64Len = pos - b64Start;
  if (b64Len < 64 || b64Len >= sizeof(out.pubB64)) return false;

  uint8_t blob[96]{};
  size_t blobLen = 0;
  if (!b64Decode(raw + b64Start, b64Len, blob, sizeof blob, blobLen)) return false;

  // Strict RFC 8709 Ed25519 public key wire format:
  // uint32(11) || "ssh-ed25519" || uint32(32) || <32-byte key> = 51 bytes
  static constexpr uint8_t Prefix[19] = {
    0, 0, 0, 11, 's', 's', 'h', '-', 'e', 'd', '2', '5', '5', '1', '9', 0, 0, 0, 32
  };
  if (blobLen != 51 || memcmp(blob, Prefix, sizeof Prefix) != 0) return false;

  // Canonical re-encode
  if (!b64Encode(blob, blobLen, out.pubB64, sizeof out.pubB64, true)) return false;

  // OpenSSH SHA256 fingerprint (43-char unpadded base64)
  uint8_t digest[32]{};
  Profiles::sha256(blob, blobLen, digest);
  char fpB64[48]{};
  if (b64Encode(digest, sizeof digest, fpB64, sizeof fpB64, false) != 43) return false;
  snprintf(out.finger, sizeof out.finger, "SHA256:%s", fpB64);
  strlcpy(out.algo, "ssh-ed25519", sizeof out.algo);
  out.valid = true;
  return true;
}

void begin() {
  if (!sReady) {
    sReady = sDb.begin("ctsshd", false);
  }
  sDamaged = !sReady;
  sHasHost = false;
  sHasUser = false;
  sHostFinger[0] = 0;
  sUserFinger[0] = 0;
  if (!sReady) return;

  if (sDb.isKey("hkey1")) {
    HostKey hk{};
    if (readHostKey(hk)) {
      sHasHost = true;
      sHostGen = hk.generation;
      strlcpy(sHostFinger, hk.finger, sizeof sHostFinger);
    } else {
      sDamaged = true; // Never auto-rebuild on read error
    }
  }
  if (sDb.isKey("ukey1")) {
    UserKey uk{};
    if (readUserKey(uk)) {
      sHasUser = true;
      sUserGen = uk.generation;
      strlcpy(sUserFinger, uk.finger, sizeof sUserFinger);
    } else {
      sDamaged = true;
    }
  }
}

bool ready() { return sReady; }
bool damaged() { return sDamaged; }
bool hasHostKey() { return sReady && !sDamaged && sHasHost; }
bool hasUserKey() { return sReady && !sDamaged && sHasUser; }
uint32_t authGeneration() { return sUserGen; }

bool hostKeyFingerprint(char *out, size_t cap) {
  if (!hasHostKey() || !out || cap < 51) return false;
  strlcpy(out, sHostFinger, cap);
  return true;
}

bool userKeyFingerprint(char *out, size_t cap) {
  if (!hasUserKey() || !out || cap < 51) return false;
  strlcpy(out, sUserFinger, cap);
  return true;
}

bool readHostKey(HostKey &out) {
  if (!sReady || !sDb.isKey("hkey1")) return false;
  SealedRecord<HostKey> blob{};
  return sDb.getBytes("hkey1", &blob, sizeof blob) == sizeof blob &&
         blob.crypt("hkey1", out, false) && out.valid();
}

bool saveHostKey(const char *pem, const char *pub, const char *finger) {
  if (!sReady || !pem || !pub || !finger) return false;
  HostKey hk{};
  hk.version = RecordVersion;
  hk.generation = sHostGen + 1;
  strlcpy(hk.pem, pem, sizeof hk.pem);
  strlcpy(hk.pub, pub, sizeof hk.pub);
  strlcpy(hk.finger, finger, sizeof hk.finger);
  if (!hk.valid()) return false;

  SealedRecord<HostKey> blob{};
  if (!blob.crypt("hkey1", hk, true) || sDb.putBytes("hkey1", &blob, sizeof blob) != sizeof blob)
    return false;

  HostKey verify{};
  if (!readHostKey(verify) || verify.generation != hk.generation || strcmp(verify.finger, hk.finger) != 0)
    return false;

  sHasHost = true;
  sHostGen = hk.generation;
  strlcpy(sHostFinger, hk.finger, sizeof sHostFinger);
  sDamaged = false;
  return true;
}

bool generateHostKey() {
  if (!sReady) return false;
  char pem[512]{}, pub[128]{}, finger[56]{};
  bool ok = Remote::generateKey(pem, sizeof pem, pub, sizeof pub, finger, sizeof finger);
  if (ok) ok = saveHostKey(pem, pub, finger);
  Profiles::wipe(pem, sizeof pem);
  return ok;
}

bool eraseHostKey() {
  if (!sReady) return false;
  if (sDb.isKey("hkey1") && !sDb.remove("hkey1")) return false;
  if (sDb.isKey("hkey1")) return false;
  sHasHost = false;
  sHostFinger[0] = 0;
  ++sHostGen;
  return true;
}

bool readUserKey(UserKey &out) {
  if (!sReady || !sDb.isKey("ukey1")) return false;
  SealedRecord<UserKey> blob{};
  return sDb.getBytes("ukey1", &blob, sizeof blob) == sizeof blob &&
         blob.crypt("ukey1", out, false) && out.valid();
}

Storage::Error previewUserKeyFromPath(const char *vfsPath, UserKeyPreview &out) {
  out = UserKeyPreview{};
  if (!vfsPath || !*vfsPath) return Storage::Error::InvalidPath;
  Vfs::Target target{};
  bool isUsb = false;
  char rel[Storage::MaxPath]{};
  if (vfsPath[0] == '/' || vfsPath[0] == '~') {
    if (!target.resolve("/", vfsPath) || !*target.relative()) return Storage::Error::InvalidPath;
    if (target.kind == Vfs::Kind::Sd) {
      isUsb = false;
      strlcpy(rel, target.relative(), sizeof rel);
    } else if (target.kind == Vfs::Kind::Usb) {
      isUsb = true;
      strlcpy(rel, target.relative(), sizeof rel);
    } else {
      return Storage::Error::InvalidPath;
    }
  } else {
    if (!Storage::normalizePath(vfsPath, rel, sizeof rel) || !*rel) return Storage::Error::InvalidPath;
  }

  uint8_t raw[MaxPubKeyFileBytes + 1]{};
  size_t readLen = 0;
  Storage::Error err = Storage::Error::Ok;
  if (isUsb) {
    err = UsbExchange::readBytes(rel, raw, MaxPubKeyFileBytes + 1, readLen);
  } else {
    err = Storage::ensureMounted();
    if (err == Storage::Error::Ok) {
      err = Storage::readBytes(rel, raw, MaxPubKeyFileBytes + 1, readLen);
    }
  }
  if (err != Storage::Error::Ok) return err;
  if (readLen == 0 || readLen > MaxPubKeyFileBytes) return Storage::Error::TooLarge;
  if (!parseOwnerPubKey(reinterpret_cast<const char *>(raw), readLen, out))
    return Storage::Error::InvalidPath;
  out.fromUsb = isUsb;
  strlcpy(out.sourcePath, rel, sizeof out.sourcePath);
  if (!isUsb) {
    out.mountGen = Storage::generation;
    out.cardSerial = Storage::cardSerial();
  }
  Profiles::sha256(raw, readLen, out.fileSha256);
  return Storage::Error::Ok;
}

Storage::Error previewUserKeyFromSd(UserKeyPreview &out) {
  return previewUserKeyFromPath("/mnt/sd/ct-owner.pub", out);
}

bool saveUserKey(const char *pubB64, const char *finger) {
  if (!sReady || !pubB64 || !finger) return false;
  UserKey uk{};
  uk.version = RecordVersion;
  uk.generation = sUserGen + 1;
  strlcpy(uk.user, RemoteUser, sizeof uk.user);
  strlcpy(uk.pubB64, pubB64, sizeof uk.pubB64);
  strlcpy(uk.finger, finger, sizeof uk.finger);
  uk.active = 1;
  if (!uk.valid()) return false;

  SealedRecord<UserKey> blob{};
  if (!blob.crypt("ukey1", uk, true) || sDb.putBytes("ukey1", &blob, sizeof blob) != sizeof blob)
    return false;

  UserKey verify{};
  if (!readUserKey(verify) || verify.generation != uk.generation || strcmp(verify.finger, uk.finger) != 0)
    return false;

  sHasUser = true;
  sUserGen = uk.generation;
  strlcpy(sUserFinger, uk.finger, sizeof sUserFinger);
  sDamaged = false;
  return true;
}

bool commitUserKey(const UserKeyPreview &preview) {
  if (!sReady || !preview.valid || !preview.sourcePath[0]) return false;
  uint8_t raw[MaxPubKeyFileBytes + 1]{};
  size_t readLen = 0;
  if (preview.fromUsb) {
    if (UsbExchange::readBytes(preview.sourcePath, raw, MaxPubKeyFileBytes + 1, readLen) != Storage::Error::Ok ||
        readLen == 0 || readLen > MaxPubKeyFileBytes) {
      return false;
    }
  } else {
    if (!Storage::sameMedium(preview.mountGen, preview.cardSerial)) return false;
    if (Storage::readBytes(preview.sourcePath, raw, MaxPubKeyFileBytes + 1, readLen) != Storage::Error::Ok ||
        readLen == 0 || readLen > MaxPubKeyFileBytes) {
      return false;
    }
  }
  uint8_t checkSha[32]{};
  Profiles::sha256(raw, readLen, checkSha);
  if (memcmp(checkSha, preview.fileSha256, sizeof checkSha) != 0) return false;
  return saveUserKey(preview.pubB64, preview.finger);
}

bool revokeUserKey() {
  // Bump generation immediately to invalidate any active session even if NVS write fails.
  ++sUserGen;
  sHasUser = false;
  sUserFinger[0] = 0;
  if (!sReady) return false;
  if (sDb.isKey("ukey1") && !sDb.remove("ukey1")) return false;
  return !sDb.isKey("ukey1");
}

bool verifyUserKey(const char *user, const char *pubB64, uint32_t expectedGen) {
  if (!hasUserKey() || !user || !pubB64 || expectedGen != sUserGen) return false;
  if (strcmp(user, RemoteUser) != 0) return false;
  UserKey uk{};
  if (!readUserKey(uk)) return false;
  return uk.generation == expectedGen && strcmp(uk.pubB64, pubB64) == 0;
}

bool clearAll() {
  ++sUserGen;
  ++sHostGen;
  sHasHost = false;
  sHasUser = false;
  sHostFinger[0] = 0;
  sUserFinger[0] = 0;
  if (!sReady) sReady = sDb.begin("ctsshd", false);
  if (!sReady) return false;
  bool ok = sDb.clear();
  sDamaged = !ok;
  return ok;
}

} // namespace CT::RemoteAuth
