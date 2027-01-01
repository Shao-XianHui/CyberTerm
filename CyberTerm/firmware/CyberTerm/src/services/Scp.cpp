#include "../config/FeaturesConfig.h"
#if CT_FEATURE_SCP

#include "Scp.h"
#include "Vfs.h"
#include "ObjectOps.h"
#include "ConnectionTree.h"
#include "../../Remote.h"
#include <atomic>
#include <mutex>
#include <new>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <libssh_esp32.h>
#include <libssh/libssh.h>
#elif defined(CT_REAL_LIBSSH)
#include <Arduino.h>
#include <libssh/libssh.h>
#include <thread>
#endif
#if defined(ARDUINO_ARCH_ESP32) || defined(CT_REAL_LIBSSH)
#include "SshRuntime.h"
#endif

namespace CT::Scp {

static bool hasUnsafeChars(const char *s, bool allowSlash) {
  if (!s || !*s) return true;
  for (const char *p = s; *p; ++p) {
    unsigned char ch = (unsigned char)*p;
    if (ch < 0x20 || ch == 0x7f) return true;
    if (ch == '*' || ch == '?' || ch == '[' || ch == ']') return true;
    if (!allowSlash && ch == '/') return true;
  }
  return false;
}

static bool hasUrlScheme(const char *s) {
  return s && strstr(s, "://") != nullptr;
}

static const char *remoteBaseName(const char *rpath) {
  if (!rpath || !*rpath) return nullptr;
  size_t len = strlen(rpath);
  if (rpath[len - 1] == '/') return nullptr;
  const char *slash = strrchr(rpath, '/');
  const char *base = slash ? slash + 1 : rpath;
  if (!*base || !strcmp(base, ".") || !strcmp(base, "..")) return nullptr;
  return base;
}

static bool joinRemotePath(const char *dir, const char *base, char *out, size_t cap) {
  if (!dir || !*dir || !base || !*base) return false;
  char clean[MaxRemotePath]{};
  size_t len = strlcpy(clean, dir, sizeof clean);
  if (len >= sizeof clean) return false;
  while (len > 1 && clean[len - 1] == '/') clean[--len] = 0;
  int n = 0;
  if (!strcmp(clean, ".")) n = snprintf(out, cap, "%s", base);
  else if (!strcmp(clean, "/")) n = snprintf(out, cap, "/%s", base);
  else n = snprintf(out, cap, "%s/%s", clean, base);
  return n > 0 && size_t(n) < cap;
}

Result parseArgs(const char *args, const char *cwd, Spec &out) {
  out = Spec{};
  if (!args || !*args) return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  Vfs::Path a{}, b{};
  if (!Objects::parse(args, a, &b) || !*a || !*b)
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  if (a[0] == '-' || b[0] == '-')
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  if (hasUrlScheme(a) || hasUrlScheme(b))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};

  const char *ca = strchr(a, ':');
  const char *cb = strchr(b, ':');
  if ((ca != nullptr) == (cb != nullptr))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)}; // double remote or double local

  const char *remoteArg = ca ? a : b;
  const char *colon = ca ? ca : cb;
  const char *localArg = ca ? b : a;
  out.dir = ca ? Direction::Download : Direction::Upload;

  size_t labelLen = size_t(colon - remoteArg);
  const char *rpath = colon + 1;
  if (!labelLen || labelLen >= sizeof(out.remoteLabel))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  memcpy(out.remoteLabel, remoteArg, labelLen);
  out.remoteLabel[labelLen] = 0;

  if (strchr(out.remoteLabel, '@') || hasUnsafeChars(out.remoteLabel, true))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};

  size_t rlen = strlen(rpath);
  if (!rlen || rlen >= sizeof(out.remotePath) || hasUnsafeChars(rpath, true))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  bool rTrail = rpath[rlen - 1] == '/';
  if (out.dir == Direction::Download && !remoteBaseName(rpath))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  out.remoteTrailingSlash = rTrail;
  memcpy(out.remotePath, rpath, rlen + 1);

  bool lTrail = Objects::trailing(localArg);
  if (hasUnsafeChars(localArg, true) || (out.dir == Direction::Upload && lTrail))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  Vfs::Target local;
  if (!local.resolve(cwd, localArg) || local.kind != Vfs::Kind::Sd)
    return {Status::Invalid, CT_TEXT(VfsPath)};
  if (out.dir == Direction::Upload && !*local.relative())
    return {Status::Invalid, CT_TEXT(VfsPath)};

  int idx = strchr(out.remoteLabel, '/')
                ? Vfs::connection(cwd, out.remoteLabel)
                : Profiles::accountByAlias(out.remoteLabel);
  if (idx < 0) return {Status::Failed, CT_TEXT(UnknownAlias)};
  out.accountIndex = idx;
  out.revision = Tree::revision;

  bool isDir = false;
  size_t size = 0;
  auto e = Storage::statPath(local.relative(), isDir, size, &out.localStamp);
  if (e != Storage::Error::Ok && e != Storage::Error::NotFound) return Objects::result(e);
  if (out.dir == Direction::Download) {
    if (e == Storage::Error::Ok && isDir) {
      const char *rbase = remoteBaseName(out.remotePath);
      if (!rbase) return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
      char joined[Storage::MaxPath]{};
      if (!Storage::joinPath(local.relative(), rbase, joined, sizeof joined))
        return {Status::Invalid, CT_TEXT(VfsPath)};
      if (Storage::isProtectedPath(joined)) return {Status::Denied, CT_TEXT(ProtectedFile)};
      strcpy(out.localPath, joined);
      e = Storage::statPath(out.localPath, isDir, size, &out.localStamp);
      if (e != Storage::Error::Ok && e != Storage::Error::NotFound) return Objects::result(e);
    } else if (lTrail) {
      return Objects::result(e == Storage::Error::Ok ? Storage::Error::NotDir : Storage::Error::NotFound);
    } else {
      if (!*local.relative()) return {Status::Invalid, CT_TEXT(VfsPath)};
      if (Storage::isProtectedPath(local.relative())) return {Status::Denied, CT_TEXT(ProtectedFile)};
      strcpy(out.localPath, local.relative());
    }
  } else {
    if (Storage::isProtectedPath(local.relative())) return {Status::Denied, CT_TEXT(ProtectedFile)};
    strcpy(out.localPath, local.relative());
  }
  out.generation = Storage::generation;
  out.localExists = e == Storage::Error::Ok;
  out.localSize = size;
  return {Status::Ok};
}

struct WorkerState {
  std::atomic<State> state{State::Idle};
  std::atomic<bool> stop{false};
  std::mutex mu;
  Spec spec{};
  Profiles::Login account{};
  char keyPem[512]{};
  bool overwriteConfirmed = false;
  bool awaiting=false;
  uint8_t remoteStamp[32]{};
  bool cleaning=false;
  uint32_t sdGen = 0;
  uint32_t startedMs = 0;
  Progress prog{};
  Summary summary{};
};

static WorkerState w;

State state() { return w.state.load(); }
bool active() {
  State st = w.state.load();
  return st == State::Running || st == State::Cancelling;
}

void cancel() {
  State expected = State::Running;
  if (w.state.compare_exchange_strong(expected, State::Cancelling)) {
    w.stop.store(true);
  }
}

bool pollProgress(Progress &out) {
  std::lock_guard<std::mutex> lk(w.mu);
  if (!w.prog.changed) return false;
  out = w.prog;
  w.prog.changed = false;
  return true;
}

bool finish(Summary &out) {
  if (w.state.load() != State::Finished) return false;
  {
    std::lock_guard<std::mutex> lk(w.mu);
    out = w.summary;
    Profiles::wipe(&w.account, sizeof w.account);
    Profiles::wipe(w.keyPem, sizeof w.keyPem);
  }
  w.stop.store(false);
  w.state.store(State::Idle);
  return true;
}

static bool makeTempPath(const char *target, const char *suffix, char *out, size_t outLen) {
  const char *slash = strrchr(target, '/');
  uint32_t tag = 0;
#ifdef ARDUINO_ARCH_ESP32
  tag = esp_random();
#else
  static uint32_t seq = 0x1000;
  tag = ++seq;
#endif
  int n = 0;
  if (slash) {
    size_t dirLen = size_t(slash - target);
    n = snprintf(out, outLen, "%.*s/.ctscp.%08x.%s", int(dirLen), target, unsigned(tag), suffix);
  } else {
    n = snprintf(out, outLen, ".ctscp.%08x.%s", unsigned(tag), suffix);
  }
  return n > 0 && size_t(n) < outLen;
}

static bool unchanged(const Spec &s){
  size_t size;uint64_t stamp=0;bool dir;
  auto e=Storage::statPath(s.localPath,dir,size,&stamp);
  return s.generation==Storage::generation && (s.localExists?
    e==Storage::Error::Ok && !dir && size==s.localSize && stamp==s.localStamp:
    e==Storage::Error::NotFound);
}
static void cleanupLocal(Summary &res,const char *path){
  auto e=Storage::removePath(path,w.sdGen);
  if(e!=Storage::Error::Ok && e!=Storage::Error::NotFound){
    size_t n=strlen(res.cleanupNote);
    snprintf(res.cleanupNote+n,sizeof res.cleanupNote-n," Temp: %s",path);
  }
}
static Storage::Error commitLocalTemp(const char *tmp,Summary &res){
  if(w.stop.load() || !unchanged(w.spec))return Storage::Error::IoError;
  if(!w.spec.localExists)return Storage::renamePath(tmp,w.spec.localPath);
  char old[Storage::MaxPath]{};
  auto e=Storage::replaceFile(tmp,w.spec.localPath,w.sdGen,old);
  if(*old)snprintf(res.cleanupNote,sizeof res.cleanupNote,"Recovery: %s",old);
  return e;
}
static void wipeSecrets(){
  Profiles::wipe(&w.account,sizeof w.account);
  Profiles::wipe(w.keyPem,sizeof w.keyPem);
}
static bool validData(uint64_t offset,uint64_t total,bool known,uint32_t requested,uint32_t n,size_t payload){
  return n && n<=requested && n==payload && offset<=Limit && n<=Limit-offset &&
         (!known || (offset<=total && n<=total-offset));
}

static void updateProgress(uint64_t done, uint64_t total, bool hasTotal, uint32_t &lastEmit) {
  uint32_t now = millis();
  if (!done || uint32_t(now-w.startedMs)<500 || uint32_t(now-lastEmit)<350) return;
  lastEmit = now;
  std::lock_guard<std::mutex> lk(w.mu);
  w.prog.done = done;
  w.prog.total = total;
  w.prog.hasTotal = hasTotal;
  w.prog.elapsedMs = uint32_t(now - w.startedMs);
  w.prog.changed = true;
}

#if defined(ARDUINO_ARCH_ESP32) || defined(CT_REAL_LIBSSH)

// SFTP v3 constants (draft-ietf-secsh-filexfer-02)
static constexpr uint8_t FXP_INIT = 1;
static constexpr uint8_t FXP_VERSION = 2;
static constexpr uint8_t FXP_OPEN = 3;
static constexpr uint8_t FXP_CLOSE = 4;
static constexpr uint8_t FXP_READ = 5;
static constexpr uint8_t FXP_WRITE = 6;
static constexpr uint8_t FXP_REMOVE = 13;
static constexpr uint8_t FXP_STAT = 17;
static constexpr uint8_t FXP_RENAME = 18;
static constexpr uint8_t FXP_STATUS = 101;
static constexpr uint8_t FXP_HANDLE = 102;
static constexpr uint8_t FXP_DATA = 103;
static constexpr uint8_t FXP_ATTRS = 105;
static constexpr uint8_t FXP_EXTENDED = 200;

static constexpr uint32_t FXF_READ = 0x01;
static constexpr uint32_t FXF_WRITE = 0x02;
static constexpr uint32_t FXF_CREAT = 0x08;
static constexpr uint32_t FXF_TRUNC = 0x10;
static constexpr uint32_t FXF_EXCL = 0x20;

static constexpr uint32_t FX_OK = 0;
static constexpr uint32_t FX_EOF = 1;
static constexpr uint32_t FX_NO_SUCH_FILE = 2;

static constexpr uint32_t ATTR_SIZE = 0x01;
static constexpr uint32_t ATTR_UIDGID = 0x02;
static constexpr uint32_t ATTR_PERMISSIONS = 0x04;

static void putU32(uint8_t *p, uint32_t v) {
  p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16);
  p[2] = uint8_t(v >> 8);  p[3] = uint8_t(v);
}
static void putU64(uint8_t *p, uint64_t v) {
  putU32(p, uint32_t(v >> 32));
  putU32(p + 4, uint32_t(v));
}
static uint32_t getU32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
static uint64_t getU64(const uint8_t *p) {
  return (uint64_t(getU32(p)) << 32) | getU32(p + 4);
}

static bool sendAll(ssh_channel ch, const uint8_t *data, size_t len) {
  size_t off = 0;
  uint32_t start = millis();
  while (off < len) {
    if (w.stop.load() && !w.cleaning) return false;
#ifdef ARDUINO_ARCH_ESP32
    if (!WiFi.isConnected()) return false;
#endif
    int n = ssh_channel_write(ch, data + off, uint32_t(len - off));
    if (n > 0) {
      off += size_t(n);
      start = millis();
    } else if (n == SSH_AGAIN || n == 0) {
      if (uint32_t(millis() - start) >= IoTimeoutMs) return false;
      delay(5);
    } else {
      return false;
    }
  }
  return true;
}

static bool recvAll(ssh_channel ch, uint8_t *data, size_t len) {
  size_t off = 0;
  uint32_t start = millis();
  while (off < len) {
    if (w.stop.load() && !w.cleaning) return false;
#ifdef ARDUINO_ARCH_ESP32
    if (!WiFi.isConnected()) return false;
#endif
    int n = ssh_channel_read_timeout(ch, data + off, uint32_t(len - off), 0, 250);
    if (n > 0) {
      off += size_t(n);
      start = millis();
    } else if (n == 0 || n == SSH_AGAIN) {
      if (ssh_channel_is_eof(ch) || ssh_channel_is_closed(ch)) return false;
      if (uint32_t(millis() - start) >= IoTimeoutMs) return false;
    } else {
      return false;
    }
  }
  return true;
}

static bool recvPacket(ssh_channel ch, uint8_t *buf, size_t cap, uint8_t &type, size_t &payloadLen) {
  uint8_t hdr[4];
  if (!recvAll(ch, hdr, 4)) return false;
  uint32_t plen = getU32(hdr);
  if (plen < 1 || plen > cap) return false;
  if (!recvAll(ch, buf, plen)) return false;
  type = buf[0];
  payloadLen = plen - 1;
  return true;
}

static bool sendPacket(ssh_channel ch, const uint8_t *payload, size_t payloadLen) {
  uint8_t hdr[4];
  putU32(hdr, uint32_t(payloadLen));
  return sendAll(ch, hdr, 4) && sendAll(ch, payload, payloadLen);
}

static bool parseStatus(const uint8_t *body, size_t bodyLen, uint32_t expectedId, uint32_t &codeOut) {
  if (bodyLen < 8) return false;
  if (getU32(body) != expectedId) return false;
  codeOut = getU32(body + 4);
  return true;
}

static bool sftpInit(ssh_channel ch, uint8_t *buf, size_t cap) {
  uint8_t pkt[5];
  pkt[0] = FXP_INIT;
  putU32(pkt + 1, 3);
  if (!sendPacket(ch, pkt, sizeof pkt)) return false;
  uint8_t type = 0;
  size_t plen = 0;
  if (!recvPacket(ch, buf, cap, type, plen)) return false;
  if (type != FXP_VERSION || plen < 4) return false;
  return getU32(buf + 1) >= 3;
}

static bool sftpStat(ssh_channel ch, uint8_t *buf, size_t cap, uint32_t reqId, const char *path,
                     bool &exists, bool &isDir, uint64_t &sizeOut, bool &hasSize, uint8_t *stamp=nullptr) {
  exists = isDir = hasSize = false;
  sizeOut = 0;
  size_t pathLen = strlen(path);
  if (9 + pathLen > cap) return false;
  buf[0] = FXP_STAT;
  putU32(buf + 1, reqId);
  putU32(buf + 5, uint32_t(pathLen));
  memcpy(buf + 9, path, pathLen);
  if (!sendPacket(ch, buf, 9 + pathLen)) return false;
  uint8_t type = 0;
  size_t plen = 0;
  if (!recvPacket(ch, buf, cap, type, plen)) return false;
  const uint8_t *body = buf + 1;
  if (type == FXP_STATUS) {
    uint32_t code = 0;
    if (!parseStatus(body, plen, reqId, code)) return false;
    if (code == FX_NO_SUCH_FILE) { exists = false; return true; }
    return false;
  }
  if (type != FXP_ATTRS || plen < 8 || getU32(body) != reqId) return false;
  exists = true;
  uint32_t flags = getU32(body + 4);
  size_t off = 8;
  if (flags & ATTR_SIZE) {
    if (off + 8 > plen) return false;
    sizeOut = getU64(body + off);
    hasSize = true;
    off += 8;
  }
  if (flags & ATTR_UIDGID) off += 8;
  if (off > plen) return false;
  if(stamp)Profiles::sha256(body+4,plen-4,stamp);
  if (flags & ATTR_PERMISSIONS) {
    if (off + 4 > plen) return false;
    uint32_t perms = getU32(body + off);
    isDir = ((perms & 0170000u) == 0040000u);
    off+=4;
  }
  if((flags & 8u) && off+8>plen)return false; // atime and mtime
  return true;
}

static bool sftpOpen(ssh_channel ch, uint8_t *buf, size_t cap, uint32_t reqId,
                     const char *path, uint32_t pflags, uint8_t *handleOut, size_t &handleLen) {
  size_t pathLen = strlen(path);
  if (17 + pathLen > cap) return false;
  buf[0] = FXP_OPEN;
  putU32(buf + 1, reqId);
  putU32(buf + 5, uint32_t(pathLen));
  memcpy(buf + 9, path, pathLen);
  putU32(buf + 9 + pathLen, pflags);
  putU32(buf + 13 + pathLen, 0); // attrs flags = 0
  if (!sendPacket(ch, buf, 17 + pathLen)) return false;
  uint8_t type = 0;
  size_t plen = 0;
  if (!recvPacket(ch, buf, cap, type, plen)) return false;
  const uint8_t *body = buf + 1;
  if (type != FXP_HANDLE || plen < 8 || getU32(body) != reqId) return false;
  uint32_t hlen = getU32(body + 4);
  if (!hlen || hlen > 64 || 8 + hlen > plen) return false;
  memcpy(handleOut, body + 8, hlen);
  handleLen = hlen;
  return true;
}

static bool sftpClose(ssh_channel ch, uint8_t *buf, size_t cap, uint32_t reqId,
                      const uint8_t *handle, size_t handleLen) {
  if (9 + handleLen > cap) return false;
  buf[0] = FXP_CLOSE;
  putU32(buf + 1, reqId);
  putU32(buf + 5, uint32_t(handleLen));
  memcpy(buf + 9, handle, handleLen);
  if (!sendPacket(ch, buf, 9 + handleLen)) return false;
  uint8_t type = 0;
  size_t plen = 0;
  if (!recvPacket(ch, buf, cap, type, plen)) return false;
  uint32_t code = 0;
  return type == FXP_STATUS && parseStatus(buf + 1, plen, reqId, code) && code == FX_OK;
}

static bool sftpRemove(ssh_channel ch, uint8_t *buf, size_t cap, uint32_t reqId, const char *path) {
  size_t pathLen = strlen(path);
  if (9 + pathLen > cap) return false;
  buf[0] = FXP_REMOVE;
  putU32(buf + 1, reqId);
  putU32(buf + 5, uint32_t(pathLen));
  memcpy(buf + 9, path, pathLen);
  if (!sendPacket(ch, buf, 9 + pathLen)) return false;
  uint8_t type = 0;
  size_t plen = 0;
  if (!recvPacket(ch, buf, cap, type, plen)) return false;
  uint32_t code = 0;
  return type == FXP_STATUS && parseStatus(buf + 1, plen, reqId, code) && code == FX_OK;
}

static bool sftpRename(ssh_channel ch, uint8_t *buf, size_t cap, uint32_t reqId,
                       const char *oldPath, const char *newPath, bool posixExt) {
  size_t olen = strlen(oldPath), nlen = strlen(newPath);
  const char *ext = "posix-rename@openssh.com";
  size_t elen = posixExt ? strlen(ext) : 0;
  size_t need = 5 + (posixExt ? (4 + elen) : 0) + 4 + olen + 4 + nlen;
  if (need > cap) return false;
  size_t off = 0;
  buf[off++] = posixExt ? FXP_EXTENDED : FXP_RENAME;
  putU32(buf + off, reqId); off += 4;
  if (posixExt) {
    putU32(buf + off, uint32_t(elen)); off += 4;
    memcpy(buf + off, ext, elen); off += elen;
  }
  putU32(buf + off, uint32_t(olen)); off += 4;
  memcpy(buf + off, oldPath, olen); off += olen;
  putU32(buf + off, uint32_t(nlen)); off += 4;
  memcpy(buf + off, newPath, nlen); off += nlen;
  if (!sendPacket(ch, buf, off)) return false;
  uint8_t type = 0;
  size_t plen = 0;
  if (!recvPacket(ch, buf, cap, type, plen)) return false;
  uint32_t code = 0;
  return type == FXP_STATUS && parseStatus(buf + 1, plen, reqId, code) && code == FX_OK;
}

static bool verifyPinnedHost(ssh_session s, const char *expectedFinger) {
  if (!expectedFinger || !*expectedFinger) return false;
  ssh_key key = nullptr;
  unsigned char *hash = nullptr;
  size_t hlen = 0;
  if (ssh_get_server_publickey(s, &key) != SSH_OK) return false;
  int rc = ssh_get_publickey_hash(key, SSH_PUBLICKEY_HASH_SHA256, &hash, &hlen);
  ssh_key_free(key);
  if (rc != SSH_OK) return false;
  char *text = ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256, hash, hlen);
  ssh_clean_pubkey_hash(&hash);
  if (!text) return false;
  bool match = (strcmp(text, expectedFinger) == 0);
  ssh_string_free_char(text);
  return match;
}

static void runWorker(void *) {
  constexpr size_t BufCap = ChunkSize + 512;
#ifdef ARDUINO_ARCH_ESP32
  uint8_t *buf = static_cast<uint8_t *>(heap_caps_malloc(BufCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!buf) buf = static_cast<uint8_t *>(malloc(BufCap));
#else
  uint8_t *buf = static_cast<uint8_t *>(malloc(BufCap));
#endif
  Summary res{};
  res.outcome = Outcome::Failed;
  res.message = CT_TEXT(ScpFailed);

  ssh_session sess = nullptr;
  ssh_channel ch = nullptr;
  CT::Ssh::Lease lease;
  uint32_t reqId = 1;
  uint32_t lastEmit = w.startedMs;

  do {
    if (!buf) {
      res.message = CT_TEXT(ScpNoMem);
      break;
    }
    auto acquired = lease.acquire(true);
    if (acquired != CT::Ssh::Lease::Result::Ok) {
      res.message = acquired == CT::Ssh::Lease::Result::Busy ?
          CT_TEXT(ScpBusy) : CT_TEXT(SshInitializationFailed);
      break;
    }

    sess = ssh_new();
    if (!sess) break;
    long timeout = 12;
    int noDelay = 1;
    bool cfg = false;
    unsigned port = w.account.port;
    const char *ciphers = "aes128-ctr,aes256-gcm@openssh.com,aes128-gcm@openssh.com,aes256-ctr";
    if (ssh_options_set(sess, SSH_OPTIONS_PROCESS_CONFIG, &cfg) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_HOST, w.account.host) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_PORT, &port) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_USER, w.account.user) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_NODELAY, &noDelay) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_TIMEOUT, &timeout) != SSH_OK) {
      res.message = CT_TEXT(InvalidSshSettings);
      break;
    }
    ssh_options_set(sess, SSH_OPTIONS_CIPHERS_C_S, ciphers);
    ssh_options_set(sess, SSH_OPTIONS_CIPHERS_S_C, ciphers);
    if (ssh_connect(sess) != SSH_OK) {
      res.message = w.stop.load() ? CT_TEXT(ScpCancelled) : CT_TEXT(SshConnectFailed);
      res.outcome = w.stop.load() ? Outcome::Cancelled : Outcome::Failed;
      break;
    }
    if (!verifyPinnedHost(sess, w.account.finger)) {
      res.outcome = Outcome::HostKeyMismatch;
      res.message = CT_TEXT(HostKeyChangedConnectionBlocked);
      break;
    }

    int auth = SSH_AUTH_ERROR;
    if (w.account.usesKey()) {
      ssh_key priv = nullptr;
      if (w.keyPem[0] && ssh_pki_import_privkey_base64(w.keyPem, nullptr, nullptr, nullptr, &priv) == SSH_OK && priv) {
        auth = ssh_userauth_publickey(sess, nullptr, priv);
        ssh_key_free(priv);
      }
      Profiles::wipe(w.keyPem, sizeof w.keyPem);
      if (auth != SSH_AUTH_SUCCESS) {
        res.message = CT_TEXT(SshKeyAuthenticationFailed);
        break;
      }
    } else {
      auth = ssh_userauth_password(sess, nullptr, w.account.password);
      Profiles::wipe(w.account.password, sizeof w.account.password);
      if (auth != SSH_AUTH_SUCCESS) {
        res.message = CT_TEXT(SshAuthenticationFailed);
        break;
      }
    }

    ch = ssh_channel_new(sess);
    if (!ch || ssh_channel_open_session(ch) != SSH_OK || ssh_channel_request_sftp(ch) != SSH_OK) {
      res.message = CT_TEXT(ScpFailed);
      break;
    }
    lease.authenticated();
    if (!sftpInit(ch, buf, BufCap)) break;

    if (w.spec.dir == Direction::Upload) {
      bool localIsDir = false;
      size_t localSize = 0;
      if (Storage::statPath(w.spec.localPath, localIsDir, localSize) != Storage::Error::Ok || localIsDir) {
        res.message = CT_TEXT(NotAReadableFile);
        break;
      }
      if(localSize>Limit){res.message=CT_TEXT(ScpLimit);break;}
      if(!unchanged(w.spec)){res.message=CT_TEXT(EdStale);break;}
      uint8_t stamp[32]{};
      bool remoteExists = false, remoteIsDir = false, hasSize = false;
      uint64_t rsize = 0;
      if (!sftpStat(ch, buf, BufCap, reqId++, w.spec.remotePath, remoteExists, remoteIsDir, rsize, hasSize,stamp))
        break;
      if (remoteExists && remoteIsDir) {
        const char *lslash = strrchr(w.spec.localPath, '/');
        const char *lbase = lslash ? lslash + 1 : w.spec.localPath;
        char resolved[MaxRemotePath]{};
        if (!joinRemotePath(w.spec.remotePath, lbase, resolved, sizeof resolved)) {
          res.message = CT_TEXT(ScpInvalidArgs);
          break;
        }
        strlcpy(w.spec.remotePath, resolved, sizeof w.spec.remotePath);
        w.spec.remoteTrailingSlash = false;
        remoteExists = false; remoteIsDir = false; hasSize = false; rsize = 0;
        memset(stamp, 0, sizeof stamp);
        if (!sftpStat(ch, buf, BufCap, reqId++, w.spec.remotePath, remoteExists, remoteIsDir, rsize, hasSize, stamp))
          break;
        if (remoteExists && remoteIsDir) {
          res.message = CT_TEXT(NotAReadableFile);
          break;
        }
      } else if (!remoteExists && w.spec.remoteTrailingSlash) {
        res.message = CT_TEXT(FileOrFolderNotFound);
        break;
      } else if (remoteExists && !remoteIsDir && w.spec.remoteTrailingSlash) {
        res.message = CT_TEXT(NotADirectory);
        break;
      }
      if(w.overwriteConfirmed && (!remoteExists || memcmp(w.remoteStamp,stamp,32))){
        res.message=CT_TEXT(EdStale);break;
      }
      if(remoteExists && !hasSize){res.message=CT_TEXT(EdStale);break;}
      if (remoteExists && !w.overwriteConfirmed) {
        memcpy(w.remoteStamp,stamp,32);
        strlcpy(res.resolvedRemotePath, w.spec.remotePath, sizeof res.resolvedRemotePath);
        res.outcome = Outcome::NeedOverwrite;
        res.message = CT_TEXT(ScpOverwritePrompt);
        break;
      }

      char remoteTmp[MaxRemotePath]{};
      if (!makeTempPath(w.spec.remotePath, "tmp", remoteTmp, sizeof remoteTmp)) break;
      uint8_t handle[64]{};
      size_t hlen = 0;
      if (!sftpOpen(ch, buf, BufCap, reqId++, remoteTmp,
                    FXF_WRITE | FXF_CREAT | FXF_TRUNC | FXF_EXCL, handle, hlen))
        break;

      Storage::ReadStream rs{};
      if (Storage::openRead(w.spec.localPath, rs) != Storage::Error::Ok || rs.fileSize != localSize) {
        Storage::closeRead(rs);
        sftpClose(ch, buf, BufCap, reqId++, handle, hlen);
        sftpRemove(ch, buf, BufCap, reqId++, remoteTmp);
        res.message = CT_TEXT(NotAReadableFile);
        break;
      }

      bool ok = true;
      size_t offset = 0;
      size_t acked = 0;
      size_t inflight = 0;
      uint32_t expectIds[4]{};
      size_t expectEnd[4]{};
      size_t head = 0, tail = 0;
      updateProgress(0, localSize, true, lastEmit);
      while (offset < localSize || inflight > 0) {
        if (w.stop.load()) { ok = false; break; }
        if (Storage::generation != w.sdGen) { ok = false; res.outcome = Outcome::NoCard; break; }
        while (offset < localSize && inflight < PipelineDepth) {
          size_t got = 0;
          size_t hdrSize = 21 + hlen;
          size_t maxChunk = (BufCap - hdrSize < ChunkSize) ? (BufCap - hdrSize) : ChunkSize;
          if (maxChunk > localSize - offset) maxChunk = localSize - offset;
          auto re = Storage::readStreamChunk(rs, buf + hdrSize, maxChunk, got);
          if (re != Storage::Error::Ok || !got || got > maxChunk ||
              uint64_t(offset) > Limit || got > Limit - offset ||
              w.sdGen != Storage::generation || w.stop.load()) {
            if (re == Storage::Error::NoCard) res.outcome = Outcome::NoCard;
            ok = false;
            break;
          }
          uint32_t id = reqId++;
          buf[0] = FXP_WRITE;
          putU32(buf + 1, id);
          putU32(buf + 5, uint32_t(hlen));
          memcpy(buf + 9, handle, hlen);
          putU64(buf + 9 + hlen, uint64_t(offset));
          putU32(buf + 17 + hlen, uint32_t(got));
          if (!sendPacket(ch, buf, hdrSize + got)) { ok = false; break; }
          offset += got;
          expectIds[tail & 3] = id;
          expectEnd[tail & 3] = offset;
          ++tail;
          ++inflight;
        }
        if (!ok) break;
        if (inflight > 0) {
          uint8_t type = 0;
          size_t plen = 0;
          uint32_t code = 0;
          if (!recvPacket(ch, buf, BufCap, type, plen) ||
              type != FXP_STATUS || !parseStatus(buf + 1, plen, expectIds[head & 3], code) || code != FX_OK) {
            ok = false;
            break;
          }
          acked = expectEnd[head & 3];
          ++head;
          --inflight;
          updateProgress(acked, localSize, true, lastEmit);
        }
#ifdef ARDUINO_ARCH_ESP32
        if ((acked & 0xFFFFF) < ChunkSize) vTaskDelay(1);
#endif
      }
      Storage::closeRead(rs);

      w.cleaning=true;
      bool closedOk = sftpClose(ch, buf, BufCap, reqId++, handle, hlen);
      if (!ok || !closedOk || offset!=localSize || w.stop.load()) {
        if (!sftpRemove(ch, buf, BufCap, reqId++, remoteTmp))
          snprintf(res.cleanupNote, sizeof res.cleanupNote, "Temp left: %s", remoteTmp);
        if (w.stop.load()) {
          res.outcome = Outcome::Cancelled;
          res.message = CT_TEXT(ScpCancelled);
        } else if (res.outcome == Outcome::NoCard) {
          res.message = CT_TEXT(NoSdCardDetected);
        }
        break;
      }

      // Commit temp -> target safely (never delete original before safe rename).
      bool existsNow=false;
      bool committed=sftpStat(ch,buf,BufCap,reqId++,w.spec.remotePath,existsNow,remoteIsDir,rsize,hasSize,stamp)
         && existsNow==remoteExists && !remoteIsDir && (!existsNow || !memcmp(stamp,w.remoteStamp,32))
         && unchanged(w.spec) && !w.stop.load()
         && sftpRename(ch,buf,BufCap,reqId++,remoteTmp,w.spec.remotePath,remoteExists);
      if (!committed) {
        if (!sftpRemove(ch, buf, BufCap, reqId++, remoteTmp))
          snprintf(res.cleanupNote, sizeof res.cleanupNote, "Temp left: %s", remoteTmp);
        res.outcome = Outcome::Failed;
        res.message = CT_TEXT(ScpFailed);
        break;
      }

      res.outcome = Outcome::Ok;
      res.bytes = offset;
      res.message = CT_TEXT(ScpDone);
    } else {
      // Download: remote -> local SD
      bool remoteExists = false, remoteIsDir = false, hasSize = false;
      uint64_t remoteSize = 0;
      if (!sftpStat(ch, buf, BufCap, reqId++, w.spec.remotePath, remoteExists, remoteIsDir, remoteSize, hasSize))
        break;
      if (!remoteExists) { res.message = CT_TEXT(FileOrFolderNotFound); break; }
      if (remoteIsDir) { res.message = CT_TEXT(NotAReadableFile); break; }

      if(hasSize && remoteSize>Limit){res.message=CT_TEXT(ScpLimit);break;}
      if (hasSize && remoteSize > 0) {
        Storage::SpaceInfo sp{};
        if (Storage::statFs(sp) == Storage::Error::Ok && sp.free < remoteSize + 65536ULL) {
          res.message = CT_TEXT(ScpNoSpace);
          break;
        }
      }
      if(!unchanged(w.spec)){res.message=CT_TEXT(EdStale);break;}
      bool localIsDir = false;
      size_t localExistingSize = 0;
      auto stErr = Storage::statPath(w.spec.localPath, localIsDir, localExistingSize);
      if (stErr == Storage::Error::Ok) {
        if (localIsDir) { res.message = CT_TEXT(NotAReadableFile); break; }
        if (!w.overwriteConfirmed) {
          res.outcome = Outcome::NeedOverwrite;
          res.message = CT_TEXT(ScpOverwritePrompt);
          break;
        }
      } else if (stErr != Storage::Error::NotFound) {
        res.message = Storage::errorMessage(stErr);
        break;
      }

      uint8_t handle[64]{};
      size_t hlen = 0;
      if (!sftpOpen(ch, buf, BufCap, reqId++, w.spec.remotePath, FXF_READ, handle, hlen))
        break;

      char localTmp[Storage::MaxPath]{};
      Storage::WriteStream ws{};
      if (!makeTempPath(w.spec.localPath, "tmp", localTmp, sizeof localTmp) ||
          Storage::openWrite(localTmp, ws) != Storage::Error::Ok) {
        sftpClose(ch, buf, BufCap, reqId++, handle, hlen);
        res.message = CT_TEXT(SdCardIOError);
        break;
      }

      bool ok = true;
      uint64_t offset = 0;
      uint64_t reqOffset = 0;
      size_t inflight = 0;
      uint32_t expectIds[4]{};
      uint32_t expectReq[4]{};
      size_t head = 0, tail = 0;
      bool eofSeen = false;
      updateProgress(0, remoteSize, hasSize, lastEmit);
      while (true) {
        if (w.stop.load()) { ok = false; break; }
        size_t maxPipe = hasSize ? PipelineDepth : 1;
        while (!eofSeen && inflight < maxPipe) {
          uint64_t remaining = (hasSize ? remoteSize : Limit) - reqOffset;
          if (hasSize && reqOffset >= remoteSize && inflight > 0) break;
          uint32_t request = remaining > ChunkSize ? ChunkSize : remaining ? uint32_t(remaining) : 1;
          uint32_t id = reqId++;
          buf[0] = FXP_READ;
          putU32(buf + 1, id);
          putU32(buf + 5, uint32_t(hlen));
          memcpy(buf + 9, handle, hlen);
          putU64(buf + 9 + hlen, reqOffset);
          putU32(buf + 17 + hlen, request); // probe EOF even at the exact limit
          if (!sendPacket(ch, buf, 21 + hlen)) { ok = false; break; }
          expectIds[tail & 3] = id;
          expectReq[tail & 3] = request;
          ++tail;
          ++inflight;
          if (hasSize && reqOffset >= remoteSize) { eofSeen = true; break; }
          reqOffset += request;
        }
        if (!ok || !inflight) break;

        uint8_t type = 0;
        size_t plen = 0;
        if (!recvPacket(ch, buf, BufCap, type, plen)) { ok = false; break; }
        const uint8_t *body = buf + 1;
        uint32_t curId = expectIds[head & 3];
        uint32_t curReq = expectReq[head & 3];
        ++head;
        --inflight;
        if (type == FXP_STATUS) {
          uint32_t code = 0;
          if (!parseStatus(body, plen, curId, code) || code != FX_EOF) ok = false;
          break;
        }
        if (type != FXP_DATA || plen < 8 || getU32(body) != curId) { ok = false; break; }
        uint32_t dlen = getU32(body + 4);
        if (!validData(offset,remoteSize,hasSize,curReq,dlen,plen-8) || w.stop.load()){
          if(offset<=Limit && dlen>Limit-offset)res.message=CT_TEXT(ScpLimit);
          ok=false;break;
        }
        auto we = Storage::writeChunk(ws, body + 8, dlen);
        if (we != Storage::Error::Ok) {
          ok = false;
          if (we == Storage::Error::NoCard) res.outcome = Outcome::NoCard;
          break;
        }
        offset += dlen;
        if (dlen < curReq) {
          // Short read: drain any remaining in-flight before closing, or stop cleanly.
          if (hasSize && offset < remoteSize) { ok = false; break; }
          eofSeen = true;
        }
        updateProgress(offset, remoteSize, hasSize, lastEmit);
#ifdef ARDUINO_ARCH_ESP32
        if ((offset & 0xFFFFF) < ChunkSize) vTaskDelay(1);
#endif
      }

      w.cleaning=true;
      if(!sftpClose(ch,buf,BufCap,reqId++,handle,hlen) || (hasSize && offset!=remoteSize))ok=false;
      if (!ok || w.stop.load()) {
        if(Storage::closeWrite(ws,false)!=Storage::Error::Ok)
          snprintf(res.cleanupNote,sizeof res.cleanupNote,"Temp: %s",localTmp);
        if (w.stop.load()) {
          res.outcome = Outcome::Cancelled;
          res.message = CT_TEXT(ScpCancelled);
        } else if (res.outcome == Outcome::NoCard) {
          res.message = CT_TEXT(NoSdCardDetected);
        }
        break;
      }

      if (Storage::closeWrite(ws, true) != Storage::Error::Ok) {
        cleanupLocal(res,localTmp);
        res.message = CT_TEXT(SdCardIOError);
        break;
      }

      auto ce = commitLocalTemp(localTmp,res);
      if (ce != Storage::Error::Ok) {
        cleanupLocal(res,localTmp);
        res.message = Storage::errorMessage(ce);
        break;
      }

      res.outcome = Outcome::Ok;
      res.bytes = offset;
      res.message = CT_TEXT(ScpDone);
    }
  } while (false);

  if(w.stop.load() && res.outcome!=Outcome::Ok){
    res.outcome=Outcome::Cancelled;
    res.message=CT_TEXT(ScpCancelled);
  }
  if (ch) { ssh_channel_close(ch); ssh_channel_free(ch); }
  if (sess) { ssh_disconnect(sess); ssh_free(sess); }
  lease.reset();
  if (buf) { Profiles::wipe(buf, BufCap); free(buf); }

  res.elapsedMs = uint32_t(millis() - w.startedMs);
  {
    std::lock_guard<std::mutex> lk(w.mu);
    w.summary = res;
    w.awaiting=res.outcome==Outcome::NeedOverwrite;
    wipeSecrets();
  }
  w.state.store(State::Finished);
#ifdef ARDUINO_ARCH_ESP32
  vTaskDelete(nullptr);
#endif
}

#else // Host unit-test simulation

static SimConfig gSim;
SimConfig &sim() { return gSim; }
bool secretsCleared(){
  for(char c:w.keyPem)if(c)return false;
  for(char c:w.account.password)if(c)return false;
  return true;
}
void simReset() {
  gSim = SimConfig{};
  std::lock_guard<std::mutex> lk(w.mu);
  wipeSecrets();w.awaiting=false;
  w.prog = Progress{};
  w.summary = Summary{};
  w.stop.store(false);
  w.state.store(State::Idle);
}

void simProgress(uint64_t done,uint64_t total,uint32_t &lastEmit){
  updateProgress(done,total,true,lastEmit);
}

void simStep() {
  if (w.state.load() != State::Running && w.state.load() != State::Cancelling) return;
  Summary res{};
  res.outcome = Outcome::Failed;
  res.message = CT_TEXT(ScpFailed);

  if (w.stop.load()) {
    res.outcome = Outcome::Cancelled;
    res.message = CT_TEXT(ScpCancelled);
  } else if (gSim.hostKeyMismatch) {
    res.outcome = Outcome::HostKeyMismatch;
    res.message = CT_TEXT(HostKeyChangedConnectionBlocked);
  } else if (gSim.failTransfer || !unchanged(w.spec)) {
    res.outcome = Outcome::Failed;
    res.message = CT_TEXT(ScpFailed);
  } else if (w.spec.dir == Direction::Upload) {
    uint8_t stamp[32];
    Profiles::sha256(reinterpret_cast<const uint8_t*>(gSim.remoteContent.data()),gSim.remoteContent.size(),stamp);
    bool targetExists = gSim.remoteExists;
    if (gSim.remoteExists && gSim.remoteIsDir) {
      const char *lslash = strrchr(w.spec.localPath, '/');
      const char *lbase = lslash ? lslash + 1 : w.spec.localPath;
      char resolved[MaxRemotePath]{};
      if (!joinRemotePath(w.spec.remotePath, lbase, resolved, sizeof resolved)) {
        res.message = CT_TEXT(ScpInvalidArgs);
        targetExists = false;
        goto simDone;
      }
      strlcpy(w.spec.remotePath, resolved, sizeof w.spec.remotePath);
      w.spec.remoteTrailingSlash = false;
      targetExists = false;
    } else if (!gSim.remoteExists && w.spec.remoteTrailingSlash) {
      res.message = CT_TEXT(FileOrFolderNotFound);
      goto simDone;
    } else if (gSim.remoteExists && !gSim.remoteIsDir && w.spec.remoteTrailingSlash) {
      res.message = CT_TEXT(NotADirectory);
      goto simDone;
    }
    if(w.overwriteConfirmed && (!targetExists || memcmp(stamp,w.remoteStamp,32))){
      res.message=CT_TEXT(EdStale);
    } else if (targetExists && !w.overwriteConfirmed) {
      memcpy(w.remoteStamp,stamp,32);
      strlcpy(res.resolvedRemotePath, w.spec.remotePath, sizeof res.resolvedRemotePath);
      res.outcome = Outcome::NeedOverwrite;
      res.message = CT_TEXT(ScpOverwritePrompt);
    } else if (targetExists && !gSim.supportPosixRename) {
      res.outcome = Outcome::Failed;
      res.message = CT_TEXT(ScpFailed);
    } else {
      std::string out;
      char chunk[ChunkSize];
      size_t off = 0, got = 0, total = 0;
      bool ok = true;
      while (off<w.spec.localSize) {
        if (Storage::generation != w.sdGen) { ok = false; res.outcome = Outcome::NoCard; break; }
        size_t request=w.spec.localSize-off;
        if(request>sizeof chunk)request=sizeof chunk;
        auto e = Storage::readChunk(w.spec.localPath, off, chunk, request, got, total);
        if (e != Storage::Error::Ok) { ok = false; break; }
        if(!got || got>request || total!=w.spec.localSize || off>Limit || got>Limit-off){ok=false;break;}
        out.append(chunk, got);
        off += got;
        if (off >= total) break;
      }
      if (ok && !gSim.failClose && off==w.spec.localSize) {
        gSim.lastUploaded = out;
        gSim.lastRemotePath = w.spec.remotePath;
        res.outcome = Outcome::Ok;
        res.bytes = out.size();
        res.message = CT_TEXT(ScpDone);
      } else if (res.outcome == Outcome::NoCard) {
        res.message = CT_TEXT(NoSdCardDetected);
      }
    }
  } else {
    // Download
    uint64_t total=gSim.declaredSize<0?gSim.remoteContent.size():uint64_t(gSim.declaredSize);
    if(!gSim.unknownSize && total>Limit){
      res.message=CT_TEXT(ScpLimit);
    }else if (!gSim.remoteExists) {
      res.message = CT_TEXT(FileOrFolderNotFound);
    } else if (gSim.remoteIsDir) {
      res.message = CT_TEXT(NotAReadableFile);
    } else {
      char localTmp[Storage::MaxPath]{};
      Storage::WriteStream ws{};
      if (makeTempPath(w.spec.localPath, "tmp", localTmp, sizeof localTmp) &&
          Storage::openWrite(localTmp, ws) == Storage::Error::Ok) {
        size_t off = 0;
        bool ok = true;
        while (off < gSim.remoteContent.size()) {
          size_t n = gSim.remoteContent.size() - off;
          if (n > ChunkSize) n = ChunkSize;
          if(!validData(off,total,!gSim.unknownSize,ChunkSize,gSim.zeroData?0:n,n)){ok=false;break;}
          auto we = Storage::writeChunk(ws, reinterpret_cast<const uint8_t *>(gSim.remoteContent.data() + off), n);
          if (we != Storage::Error::Ok) { ok = false; break; }
          off += n;
        }
        if (ok && !gSim.failClose && (gSim.unknownSize || off==total) && Storage::closeWrite(ws, true) == Storage::Error::Ok &&
            commitLocalTemp(localTmp,res) == Storage::Error::Ok) {
          res.outcome = Outcome::Ok;
          res.bytes = off;
          res.message = CT_TEXT(ScpDone);
        } else {
          Storage::closeWrite(ws,true);
          cleanupLocal(res,localTmp);
          res.message = CT_TEXT(SdCardIOError);
        }
      }
    }
  }
simDone:

  if (gSim.activeWorkers > 0) --gSim.activeWorkers;
  {
    std::lock_guard<std::mutex> lk(w.mu);
    w.summary = res;
    w.awaiting=res.outcome==Outcome::NeedOverwrite;
    wipeSecrets();
  }
  w.state.store(State::Finished);
}
#endif
Result start(const Spec &spec, bool overwriteConfirmed, bool wifiOnline,
             int activeSshCount, size_t freeHeap, size_t maxAlloc) {
  if (!wifiOnline) return {Status::Denied, CT_TEXT(OfflineConnectWiFiFirst)};
  if (w.state.load() != State::Idle) return {Status::Busy, CT_TEXT(ScpBusy)};
  if (activeSshCount >= Remote::MaxSessions) return {Status::Busy, CT_TEXT(ScpNoMem)};
  if (freeHeap < MinFreeHeap || maxAlloc < MinMaxAlloc) return {Status::Failed, CT_TEXT(ScpNoMem)};
  if (Storage::ensureMounted() != Storage::Error::Ok) return {Status::Failed, CT_TEXT(NoSdCardDetected)};

  if(spec.revision!=Tree::revision || !unchanged(spec))return {Status::Denied,CT_TEXT(EdStale)};
  if(overwriteConfirmed && (!w.awaiting || w.spec.dir!=spec.dir || w.spec.revision!=spec.revision ||
      w.spec.localExists!=spec.localExists ||
      w.spec.accountIndex!=spec.accountIndex || w.spec.generation!=spec.generation ||
      w.spec.localSize!=spec.localSize || w.spec.localStamp!=spec.localStamp ||
      strcmp(w.spec.localPath,spec.localPath) || strcmp(w.spec.remotePath,spec.remotePath)))
    return {Status::Denied,CT_TEXT(EdStale)};
  w.awaiting=false;
  Profiles::Login acc{};
  if(!Profiles::ssh.read(spec.accountIndex,acc))return {Status::Failed,CT_TEXT(AccountNotFound)};
  if(!acc.configured())return {Status::Denied,CT_TEXT(DraftFields)};
  if(!*acc.finger)return {Status::Denied,CT_TEXT(VerifyHost)};
  // Pre-validate local side before spawning worker.
  bool localIsDir = false;
  size_t localSize = 0;
  auto st = Storage::statPath(spec.localPath, localIsDir, localSize);
  if (spec.dir == Direction::Upload) {
    if(uint64_t(localSize)>Limit)return {Status::Denied,CT_TEXT(ScpLimit)};
    if (st != Storage::Error::Ok) return {Status::Failed, Storage::errorMessage(st)};
    if (localIsDir) return {Status::Failed, CT_TEXT(NotAReadableFile)};
  } else {
    if (st == Storage::Error::Ok) {
      if (localIsDir) return {Status::Failed, CT_TEXT(NotAReadableFile)};
      if(!overwriteConfirmed){
        w.spec=spec;w.awaiting=true;
        return {Status::Confirm,CT_TEXT(ScpOverwritePrompt)};
      }
    } else if (st != Storage::Error::NotFound) {
      return {Status::Failed, Storage::errorMessage(st)};
    }
  }

  Profiles::DeviceKey dk{};
  if (acc.usesKey() && !Profiles::readKey(dk)) {
    Profiles::wipe(&acc, sizeof acc);
    return {Status::Failed, CT_TEXT(DeviceKeyUnavailable)};
  }

  {
    std::lock_guard<std::mutex> lk(w.mu);
    w.cleaning=false;
    w.spec = spec;
    w.account = acc;
    if (acc.usesKey()) strlcpy(w.keyPem, dk.pem, sizeof w.keyPem);
    else w.keyPem[0] = 0;
    w.overwriteConfirmed = overwriteConfirmed;
    w.sdGen = Storage::generation;
    w.startedMs = millis();
    w.prog = Progress{};
    w.summary = Summary{};
  }
  Profiles::wipe(&dk, sizeof dk);
  Profiles::wipe(&acc, sizeof acc);
  w.stop.store(false);
  w.state.store(State::Running);

#ifdef ARDUINO_ARCH_ESP32
  if (xTaskCreatePinnedToCore(runWorker, "ct-scp", 20480, nullptr, 1, nullptr, 1) != pdPASS) {
    wipeSecrets();
    w.state.store(State::Idle);
    return {Status::Failed, CT_TEXT(ScpNoMem)};
  }
#elif defined(CT_REAL_LIBSSH)
  try{std::thread([] { runWorker(nullptr); }).detach();}
  catch(...){wipeSecrets();w.state.store(State::Idle);return {Status::Failed,CT_TEXT(ScpNoMem)};}
#else
  if(gSim.failStart){wipeSecrets();w.state.store(State::Idle);return {Status::Failed,CT_TEXT(ScpNoMem)};}
  ++gSim.activeWorkers;
  ++gSim.totalRuns;
#endif
  return {Status::Pending};
}

} // namespace CT::Scp

#endif // CT_FEATURE_SCP
