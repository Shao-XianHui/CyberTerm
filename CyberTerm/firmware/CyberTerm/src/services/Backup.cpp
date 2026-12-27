#include "Backup.h"
#include "../../Profiles.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <new>

namespace CT::Backup {

static void *allocBuf(size_t n) {
#ifdef ARDUINO_ARCH_ESP32
  void *p = ps_calloc(1, n);
  return p ? p : calloc(1, n);
#else
  return calloc(1, n);
#endif
}

const char *statusMessage(Status s) {
  switch (s) {
    case Status::Ok: return "OK";
    case Status::StorageErr: return CT_TEXT(SdCardError);
    case Status::InvalidName: return CT_TEXT(InvalidBackupName);
    case Status::InvalidFile: return CT_TEXT(InvalidBackupFile);
    case Status::UnsupportedVersion: return CT_TEXT(UnsupportedBackupVersion);
    case Status::AuthFailed: return CT_TEXT(WrongPassphraseOrCorrupted);
    case Status::WeakPassphrase: return CT_TEXT(PassphraseMinChars);
    case Status::OutOfMemory: return CT_TEXT(OutOfMemory);
    case Status::NvsError: return CT_TEXT(FailedToSaveToNvs);
  }
  return CT_TEXT(BackupError);
}

static bool validLabel(const char *s) {
  if (!s || !*s) return false;
  size_t len = 0;
  for (; s[len]; ++len) {
    if (len >= 32) return false;
    char c = s[len];
    bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    if (!ok) return false;
  }
  if (s[0] == '.' || strstr(s, "..")) return false;
  return true;
}

static bool pathExists(const char *relPath) {
  bool isDir = false;
  size_t sz = 0;
  return Storage::statPath(relPath, isDir, sz) == Storage::Error::Ok;
}

Status resolveSavePath(const char *nameArg, uint32_t nowUtc, char *outPath, size_t outLen) {
  if (!outPath || outLen < 32) return Status::InvalidName;
  outPath[0] = 0;
  if (Storage::ensureMounted() != Storage::Error::Ok) return Status::StorageErr;

  if (nameArg && *nameArg) {
    if (!validLabel(nameArg)) return Status::InvalidName;
    size_t nlen = strlen(nameArg);
    bool hasExt = (nlen > 6 && !strcmp(nameArg + nlen - 6, ".ctbak"));
    int n = snprintf(outPath, outLen, hasExt ? "cyberterm/backups/%s" : "cyberterm/backups/%s.ctbak", nameArg);
    if (n <= 0 || size_t(n) >= outLen) return Status::InvalidName;
    return pathExists(outPath)?Status::InvalidName:Status::Ok;
  }

  // Auto-versioned filename: timestamp when NTP synced, otherwise incrementing ct-001.ctbak.
  if (nowUtc >= 1700000000u) {
    time_t local = time_t(nowUtc) + 8 * 3600; // UTC+8
    struct tm tmv {};
#ifdef _WIN32
    gmtime_s(&tmv, &local);
#else
    gmtime_r(&local, &tmv);
#endif
    char base[48];
    snprintf(base, sizeof base, "ct-%04d%02d%02d-%02d%02d",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
    snprintf(outPath, outLen, "cyberterm/backups/%s.ctbak", base);
    if (!pathExists(outPath)) return Status::Ok;
    for (int seq = 2; seq <= 99; ++seq) {
      snprintf(outPath, outLen, "cyberterm/backups/%s-%d.ctbak", base, seq);
      if (!pathExists(outPath)) return Status::Ok;
    }
    return Status::InvalidName;
  }

  for (int seq = 1; seq <= 999; ++seq) {
    snprintf(outPath, outLen, "cyberterm/backups/ct-%03d.ctbak", seq);
    if (!pathExists(outPath)) return Status::Ok;
  }
  return Status::InvalidName;
}

Status resolveLoadPath(const char *arg, char *outPath, size_t outLen) {
  if (!arg || !*arg || !outPath || outLen < 16 || strlen(arg)>=outLen || strlen(arg)>=Storage::MaxPath) return Status::InvalidName;
  outPath[0] = 0;
  if (Storage::ensureMounted() != Storage::Error::Ok) return Status::StorageErr;
  // Bare filename without slash: check cyberterm/backups/<arg>[.ctbak] first.
  if (!strchr(arg, '/') && arg[0] != '~' && strlen(arg)+25<Storage::MaxPath) {
    char cand[Storage::MaxPath]{};
    snprintf(cand, sizeof cand, "cyberterm/backups/%s", arg);
    if (pathExists(cand)) {
      strlcpy(outPath, cand, outLen);
      return Status::Ok;
    }
    snprintf(cand, sizeof cand, "cyberterm/backups/%s.ctbak", arg);
    if (pathExists(cand)) {
      strlcpy(outPath, cand, outLen);
      return Status::Ok;
    }
  }
  if (Storage::resolveReadPath(arg, outPath, outLen) != Storage::Error::Ok)
    return Status::InvalidName;
  return Status::Ok;
}

static void deriveKey(const uint8_t salt[16], const char *passphrase, uint8_t key[32]) {
  uint8_t buf[96]{};
  size_t plen = strlen(passphrase);
  if (plen > 64) plen = 64;
  memcpy(buf, salt, 16);
  memcpy(buf + 16, passphrase, plen);
  Profiles::sha256(buf, 16 + plen, key);
  for (int round = 0; round < 4096; ++round) {
    memcpy(buf, key, 32);
    memcpy(buf + 32, salt, 16);
    Profiles::sha256(buf, 48, key);
  }
  Profiles::wipe(buf, sizeof buf);
}

static Status validateHeader(const Header &hdr, size_t fileSize) {
  if (memcmp(hdr.magic, "CTBK", 4) != 0) return Status::InvalidFile;
  if (hdr.formatVer != 1 && hdr.formatVer != FormatVersion) return Status::UnsupportedVersion;
  if ((hdr.flags & ~(FlagHasKey|FlagHasPin)) || hdr.reserved[0]>1 || hdr.reserved[1])return Status::InvalidFile;
  if (hdr.wifiCount > Profiles::wifi.capacity || hdr.sshCount > Profiles::ssh.capacity)
    return Status::InvalidFile;
  if (hdr.payloadLen < 4 || hdr.payloadLen > MaxBackupBytes - sizeof(Header) - 16)
    return Status::InvalidFile;
  if (fileSize && fileSize != sizeof(Header) + hdr.payloadLen + 16)
    return Status::InvalidFile;
  return Status::Ok;
}

static void fillSummary(const char *relPath, const Header &hdr, Summary &out) {
  out = Summary{};
  strlcpy(out.path, relPath, sizeof out.path);
  memcpy(out.fwVersion, hdr.fwVersion, sizeof out.fwVersion - 1);
  out.fwVersion[sizeof out.fwVersion - 1] = 0;
  out.formatVer = hdr.formatVer;
  out.createdUtc = hdr.createdUtc;
  out.wifiCount = hdr.wifiCount;
  out.sshCount = hdr.sshCount;
  out.hasKey = (hdr.flags & FlagHasKey) != 0;
  out.hasPin = (hdr.flags & FlagHasPin) != 0;
  out.valid = true;
}

Status inspect(const char *relPath, Summary &out) {
  out = Summary{};
  Header hdr{};
  size_t got = 0, fs = 0;
  auto err = Storage::readChunk(relPath, 0, reinterpret_cast<char *>(&hdr), sizeof hdr, got, fs);
  if (err != Storage::Error::Ok) return Status::StorageErr;
  if (got < sizeof hdr) return Status::InvalidFile;
  Status st = validateHeader(hdr, fs);
  if (st != Status::Ok) return st;
  fillSummary(relPath, hdr, out);
  return Status::Ok;
}

// v1 used native Wifi/Login records. v2 stores fixed fields in recent
// order, without ABI padding or a second copy of the recency counter.
static constexpr size_t WifiBytes=33+64, LoginBytes=97+49+56+97+2+25;
static_assert(sizeof(Profiles::PinRecord)==49 && sizeof(Profiles::DeviceKey)==696);
static_assert(sizeof(Profiles::Wifi)==104 && sizeof(Profiles::Login)==332);
template<size_t N> static void pack(uint8_t *p,size_t &off,const char (&s)[N]){
  memcpy(p+off,s,strlen(s));off+=N; // destination is zeroed
}
template<size_t N> static void unpack(const uint8_t *p,size_t &off,char (&s)[N]){
  memcpy(s,p+off,N);off+=N;
}
struct Snapshot {
  Profiles::PinRecord pin;
  Profiles::DeviceKey key;
  Profiles::Wifi wifi[6];
  Profiles::Login ssh[16];
  Tree::Layout layout;
  Tree::Catalog catalog;
  bool decode(const Header &h,const uint8_t *p){
    bool v2=h.formatVer==2;
    if(p[0]>1 || p[2]>1 || p[3]>1 ||
       !(p[1]==0 || p[1]==3 || p[1]==5 || p[1]==10 || p[1]==15))return false;
    size_t off=4;
    if(h.flags&FlagHasPin){
      memcpy(&pin,p+off,sizeof pin);off+=sizeof pin;
      if(!pin.valid())return false;
    }
    if(h.flags&FlagHasKey){
      memcpy(&key,p+off,sizeof key);off+=sizeof key;
      if(!key.valid())return false;
    }
    for(int i=0;i<h.wifiCount;i++){
      auto &w=wifi[i];
      if(v2){unpack(p,off,w.name);unpack(p,off,w.password);}
      else{memcpy(&w,p+off,sizeof w);off+=sizeof w;}
      if(!w.valid())return false;
      for(int j=0;j<i;j++)if(!strcmp(w.name,wifi[j].name))return false;
    }
    for(int i=0;i<h.sshCount;i++){
      auto &t=ssh[i];
      if(v2){
        unpack(p,off,t.host);unpack(p,off,t.user);unpack(p,off,t.finger);unpack(p,off,t.password);
        t.port=p[off]+256*p[off+1];off+=2;unpack(p,off,t.alias);
      }else{memcpy(&t,p+off,sizeof t);off+=sizeof t;}
      if(!t.valid())return false;
      for(int j=0;j<i;j++){
        const auto &prev=ssh[j];
        if(t.port==prev.port && !strcasecmp(t.host,prev.host) &&
           ((!*t.alias && !*prev.alias && !strcmp(t.user,prev.user)) ||
            (*t.finger && *prev.finger && strcmp(t.finger,prev.finger))))return false;
      }
      catalog.orders[i]=i+1;
      strlcpy(catalog.aliases[i],t.alias,25);
    }
    if(v2 && !Tree::decode(p+off,layout))return false;
    return Tree::valid(layout,catalog);
  }
  bool stage(const Header &h,const uint8_t *p){
    if(!Profiles::clearProfiles() || !I18n::setLanguage(I18n::Language(h.reserved[0])) ||
       !Profiles::saveSound(p[0]) || !Profiles::saveIdleMinutes(p[1]) ||
       !Profiles::saveStandbyStyle(p[2]) || !Profiles::saveTutorSeen(p[3]))return false;
    if((h.flags&FlagHasPin) && !Profiles::savePinRecord(pin))return false;
    if((h.flags&FlagHasKey) && !Profiles::saveKey(key))return false;
    for(int i=h.wifiCount-1;i>=0;i--)if(!Profiles::wifi.put(-1,wifi[i]))return false;
    for(int i=h.sshCount-1;i>=0;i--)if(!Profiles::ssh.put(-1,ssh[i]))return false;
    if(!Tree::restore(layout))return false;
    Tree::load();
    return !Tree::damaged && !Profiles::damaged;
  }
  bool commit(const Header &h,const uint8_t *p){
    uint8_t old=Profiles::bank,next=1-old;
    auto language=I18n::language();
    // No UI dispatch or workers access the staging handle in this call.
    bool committed=Profiles::openBank(next) && stage(h,p) &&
                   Profiles::nameDb.putBytes("bank1",&next,1)==1;
    if(!committed){
      if(Profiles::ready && Profiles::bank==next)Profiles::db.clear();
      Profiles::begin();
      I18n::setLanguage(language,false);
      return false;
    }
    // The selector is durable. Cleanup can fail without rolling back a commit.
    if(Profiles::openBank(old))Profiles::db.clear();
    Profiles::begin();
    return Profiles::ready && Profiles::bank==next && !Tree::damaged && !Profiles::damaged;
  }
};

Status save(const char *relPath, const char *fwVersion, uint32_t nowUtc,
            const char *passphrase, Summary *outSummary) {
  if (!passphrase || strlen(passphrase) < 4) return Status::WeakPassphrase;
  if (!Profiles::ready || !Profiles::nameReady || Profiles::damaged || Tree::damaged) return Status::NvsError;

  Profiles::PinRecord pinRec{};
  bool hasPin = Profiles::readPinRecord(pinRec);
  Profiles::DeviceKey devKey{};
  bool hasKey = Profiles::readKey(devKey);
  if ((Profiles::db.isKey("pin1") && !hasPin) || (Profiles::db.isKey("k10") && !hasKey))
    return Status::NvsError;
  uint8_t wCount = uint8_t(Profiles::wifi.count);
  uint8_t sCount = uint8_t(Profiles::ssh.count);

  size_t payloadLen = 4
                      + (hasPin ? sizeof(Profiles::PinRecord) : 0)
                      + (hasKey ? sizeof(Profiles::DeviceKey) : 0)
                      + size_t(wCount) * WifiBytes
                      + size_t(sCount) * LoginBytes + Tree::Encoded;
  size_t totalLen = sizeof(Header) + payloadLen + 16;
  if (totalLen > MaxBackupBytes) return Status::OutOfMemory;

  uint8_t *plain = static_cast<uint8_t *>(allocBuf(payloadLen));
  uint8_t *blob = static_cast<uint8_t *>(allocBuf(totalLen));
  if (!plain || !blob) {
    free(plain);
    free(blob);
    return Status::OutOfMemory;
  }

  size_t off = 0;
  plain[off++] = Profiles::soundEnabled() ? 1 : 0;
  plain[off++] = Profiles::idleMinutes();
  plain[off++] = Profiles::standbyStyle();
  plain[off++] = Profiles::tutorSeen() ? 1 : 0;
  if (hasPin) {
    memcpy(plain + off, &pinRec, sizeof pinRec);
    off += sizeof pinRec;
  }
  if (hasKey) {
    memcpy(plain + off, &devKey, sizeof devKey);
    off += sizeof devKey;
  }
  auto failed=[&](){
    Profiles::wipe(plain,payloadLen);free(plain);free(blob);
    return Status::NvsError;
  };
  for(int i=0;i<wCount;i++){
    Profiles::Wifi w{};
    if(!Profiles::wifi.read(i,w))return failed();
    pack(plain,off,w.name);pack(plain,off,w.password);
  }
  for(int i=0;i<sCount;i++){
    Profiles::Login t{};
    if(!Profiles::ssh.read(i,t))return failed();
    pack(plain,off,t.host);pack(plain,off,t.user);pack(plain,off,t.finger);pack(plain,off,t.password);
    plain[off++]=uint8_t(t.port);plain[off++]=uint8_t(t.port>>8);
    pack(plain,off,t.alias);
  }
  Tree::encode(Tree::snapshot(),plain+off);

  Header hdr{};
  memcpy(hdr.magic, "CTBK", 4);
  hdr.formatVer = FormatVersion;
  hdr.flags = uint16_t((hasKey ? FlagHasKey : 0) | (hasPin ? FlagHasPin : 0));
  strlcpy(hdr.fwVersion, fwVersion ? fwVersion : "", sizeof hdr.fwVersion);
  hdr.createdUtc = nowUtc;
  hdr.wifiCount = wCount;
  hdr.sshCount = sCount;
  // Authenticated header. Older writers zeroed this byte (English).
  hdr.reserved[0] = uint8_t(I18n::saved());
  esp_fill_random(hdr.salt, sizeof hdr.salt);
  esp_fill_random(hdr.nonce, sizeof hdr.nonce);
  hdr.payloadLen = uint32_t(payloadLen);

  uint8_t key[32]{};
  deriveKey(hdr.salt, passphrase, key);

  memcpy(blob, &hdr, sizeof hdr);
  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  int rc = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
  if (rc == 0) {
    rc = mbedtls_gcm_crypt_and_tag(
        &gcm, MBEDTLS_GCM_ENCRYPT, payloadLen,
        hdr.nonce, sizeof hdr.nonce,
        reinterpret_cast<const uint8_t *>(&hdr), sizeof hdr,
        plain, blob + sizeof(Header),
        16, blob + sizeof(Header) + payloadLen);
  }
  mbedtls_gcm_free(&gcm);
  Profiles::wipe(key, sizeof key);
  Profiles::wipe(plain, payloadLen);
  free(plain);

  Status res = Status::Ok;
  if (rc != 0) {
    res = Status::AuthFailed;
  } else {
    auto werr = Storage::writeAll(relPath, blob, totalLen);
    if (werr != Storage::Error::Ok) res = Status::StorageErr;
    else if (outSummary) fillSummary(relPath, hdr, *outSummary);
  }
  free(blob);
  return res;
}

Status load(const char *relPath, const char *passphrase, Summary *outSummary) {
  if (!passphrase || strlen(passphrase) < 4) return Status::WeakPassphrase;
  if (!Profiles::ready || !Profiles::nameReady || Profiles::damaged || Tree::damaged) return Status::NvsError;

  uint8_t *blob = static_cast<uint8_t *>(allocBuf(MaxBackupBytes));
  if (!blob) return Status::OutOfMemory;

  size_t got = 0;
  auto rerr = Storage::readBytes(relPath, blob, MaxBackupBytes, got);
  if (rerr != Storage::Error::Ok) {
    free(blob);
    return Status::StorageErr;
  }
  if (got < sizeof(Header) + 20) {
    free(blob);
    return Status::InvalidFile;
  }

  Header hdr{};
  memcpy(&hdr, blob, sizeof hdr);
  Status hst = validateHeader(hdr, got);
  if (hst != Status::Ok) {
    free(blob);
    return hst;
  }

  uint8_t *plain = static_cast<uint8_t *>(allocBuf(hdr.payloadLen));
  if (!plain) {
    free(blob);
    return Status::OutOfMemory;
  }

  uint8_t key[32]{};
  deriveKey(hdr.salt, passphrase, key);
  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  int rc = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
  if (rc == 0) {
    rc = mbedtls_gcm_auth_decrypt(
        &gcm, hdr.payloadLen,
        hdr.nonce, sizeof hdr.nonce,
        reinterpret_cast<const uint8_t *>(&hdr), sizeof hdr,
        blob + sizeof(Header) + hdr.payloadLen, 16,
        blob + sizeof(Header), plain);
  }
  mbedtls_gcm_free(&gcm);
  Profiles::wipe(key, sizeof key);
  free(blob);

  if (rc != 0) {
    Profiles::wipe(plain, hdr.payloadLen);
    free(plain);
    return Status::AuthFailed;
  }

  // Validate expected payload length before touching NVS!
  bool hasPin = (hdr.flags & FlagHasPin) != 0;
  bool hasKey = (hdr.flags & FlagHasKey) != 0;
  size_t expected = 4
                    + (hasPin ? sizeof(Profiles::PinRecord) : 0)
                    + (hasKey ? sizeof(Profiles::DeviceKey) : 0)
                    + size_t(hdr.wifiCount) * (hdr.formatVer==1?sizeof(Profiles::Wifi):WifiBytes)
                    + size_t(hdr.sshCount) * (hdr.formatVer==1?sizeof(Profiles::Login):LoginBytes)
                    + (hdr.formatVer==1?0:Tree::Encoded);
  if (hdr.payloadLen != expected) {
    Profiles::wipe(plain, hdr.payloadLen);
    free(plain);
    return Status::InvalidFile;
  }

  Status status=Status::OutOfMemory;
  if(void *mem=allocBuf(sizeof(Snapshot))){
    auto *snap=new(mem) Snapshot{};
    if(!snap->decode(hdr,plain))status=Status::InvalidFile;
    else status=snap->commit(hdr,plain)?Status::Ok:Status::NvsError;
    snap->~Snapshot();
    Profiles::wipe(mem,sizeof(Snapshot));
    free(mem);
  }
  Profiles::wipe(plain,hdr.payloadLen);
  free(plain);
  if(status==Status::Ok && outSummary)fillSummary(relPath,hdr,*outSummary);
  return status;
}

} // namespace CT::Backup
