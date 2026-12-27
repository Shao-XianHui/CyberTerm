#include "Scp.h"
#if CT_FEATURE_SCP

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

Result parseArgs(const char *args, const char *sdDir, int ctDir, Spec &out) {
  out = Spec{};
  if (!args || !*args) return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  Objects::Path a{}, b{};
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
  if (!rlen || rlen >= sizeof(out.remotePath) || rpath[rlen - 1] == '/' ||
      hasUnsafeChars(rpath, true))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  memcpy(out.remotePath, rpath, rlen + 1);

  if (hasUnsafeChars(localArg, true) || Objects::trailing(localArg))
    return {Status::Invalid, CT_TEXT(ScpInvalidArgs)};
  if (!Objects::sdPath(sdDir ? sdDir : "", localArg, out.localPath) || !out.localPath[0])
    return {Status::Invalid, CT_TEXT(InvalidSdPath)};

  int idx = strchr(out.remoteLabel, '/')
                ? Tree::accountIndex(Tree::resolve(ctDir, out.remoteLabel))
                : Profiles::accountByAlias(out.remoteLabel);
  if (idx < 0) return {Status::Failed, CT_TEXT(UnknownAlias)};
  out.accountIndex = idx;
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

static Storage::Error commitLocalTemp(const char *tmpPath, const char *dstPath, bool targetExists, uint32_t expectedGen) {
  if (Storage::generation != expectedGen) return Storage::Error::NoCard;
  if (!targetExists) {
    return Storage::renamePath(tmpPath, dstPath);
  }
  char backupPath[Storage::MaxPath]{};
  if (!makeTempPath(dstPath, "old", backupPath, sizeof backupPath))
    return Storage::Error::InvalidPath;
  Storage::Error e = Storage::renamePath(dstPath, backupPath);
  if (e != Storage::Error::Ok) return e;
  e = Storage::renamePath(tmpPath, dstPath);
  if (e != Storage::Error::Ok) {
    Storage::renamePath(backupPath, dstPath);
    return e;
  }
  Storage::removePath(backupPath, expectedGen);
  return Storage::Error::Ok;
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
    if (w.stop.load()) return false;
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
    if (w.stop.load()) return false;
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
                     bool &exists, bool &isDir, uint64_t &sizeOut, bool &hasSize) {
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
  if (flags & ATTR_PERMISSIONS) {
    if (off + 4 <= plen) {
      uint32_t perms = getU32(body + off);
      isDir = ((perms & 0170000u) == 0040000u);
    }
  }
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

static void updateProgress(uint64_t done, uint64_t total, bool hasTotal, uint32_t &lastEmit) {
  uint32_t now = millis();
  if (done > 0 && done < total && uint32_t(now - lastEmit) < 350) return;
  lastEmit = now;
  std::lock_guard<std::mutex> lk(w.mu);
  w.prog.done = done;
  w.prog.total = total;
  w.prog.hasTotal = hasTotal;
  w.prog.elapsedMs = uint32_t(now - w.startedMs);
  w.prog.changed = true;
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
  bool libInited = false;
  uint32_t reqId = 1;
  uint32_t lastEmit = 0;

  do {
    if (!buf) {
      res.message = CT_TEXT(ScpNoMem);
      break;
    }
    if (ssh_init() != SSH_OK) break;
    libInited = true;

    sess = ssh_new();
    if (!sess) break;
    long timeout = 12;
    int noDelay = 1;
    bool cfg = false;
    unsigned port = w.account.port;
    if (ssh_options_set(sess, SSH_OPTIONS_PROCESS_CONFIG, &cfg) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_HOST, w.account.host) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_PORT, &port) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_USER, w.account.user) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_NODELAY, &noDelay) != SSH_OK ||
        ssh_options_set(sess, SSH_OPTIONS_TIMEOUT, &timeout) != SSH_OK) {
      res.message = CT_TEXT(InvalidSshSettings);
      break;
    }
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
    if (!sftpInit(ch, buf, BufCap)) break;

    if (w.spec.dir == Direction::Upload) {
      bool localIsDir = false;
      size_t localSize = 0;
      if (Storage::statPath(w.spec.localPath, localIsDir, localSize) != Storage::Error::Ok || localIsDir) {
        res.message = CT_TEXT(NotAReadableFile);
        break;
      }
      bool remoteExists = false, remoteIsDir = false, hasSize = false;
      uint64_t rsize = 0;
      if (!sftpStat(ch, buf, BufCap, reqId++, w.spec.remotePath, remoteExists, remoteIsDir, rsize, hasSize))
        break;
      if (remoteExists && remoteIsDir) {
        res.message = CT_TEXT(NotAReadableFile);
        break;
      }
      if (remoteExists && !w.overwriteConfirmed) {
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

      bool ok = true;
      size_t offset = 0;
      updateProgress(0, localSize, true, lastEmit);
      while (offset < localSize) {
        if (w.stop.load()) { ok = false; break; }
        if (Storage::generation != w.sdGen) { ok = false; res.outcome = Outcome::NoCard; break; }
        size_t got = 0, curSize = 0;
        // Read directly into packet payload slot at buf + 21 + hlen
        size_t hdrSize = 21 + hlen;
        size_t maxChunk = (BufCap - hdrSize < ChunkSize) ? (BufCap - hdrSize) : ChunkSize;
        if (Storage::readChunk(w.spec.localPath, offset, reinterpret_cast<char *>(buf + hdrSize),
                               maxChunk, got, curSize) != Storage::Error::Ok) {
          ok = false;
          break;
        }
        if (!got) break;
        uint32_t id = reqId++;
        buf[0] = FXP_WRITE;
        putU32(buf + 1, id);
        putU32(buf + 5, uint32_t(hlen));
        memcpy(buf + 9, handle, hlen);
        putU64(buf + 9 + hlen, uint64_t(offset));
        putU32(buf + 17 + hlen, uint32_t(got));
        if (!sendPacket(ch, buf, hdrSize + got)) { ok = false; break; }
        uint8_t type = 0;
        size_t plen = 0;
        uint32_t code = 0;
        if (!recvPacket(ch, buf, BufCap, type, plen) ||
            type != FXP_STATUS || !parseStatus(buf + 1, plen, id, code) || code != FX_OK) {
          ok = false;
          break;
        }
        offset += got;
        updateProgress(offset, localSize, true, lastEmit);
      }

      bool closedOk = sftpClose(ch, buf, BufCap, reqId++, handle, hlen);
      if (!ok || !closedOk || w.stop.load()) {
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
      bool committed = remoteExists
                           ? sftpRename(ch, buf, BufCap, reqId++, remoteTmp, w.spec.remotePath, true)
                           : sftpRename(ch, buf, BufCap, reqId++, remoteTmp, w.spec.remotePath, false);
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

      bool localExists = false, localIsDir = false;
      size_t localExistingSize = 0;
      auto stErr = Storage::statPath(w.spec.localPath, localIsDir, localExistingSize);
      if (stErr == Storage::Error::Ok) {
        if (localIsDir) { res.message = CT_TEXT(NotAReadableFile); break; }
        localExists = true;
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
      updateProgress(0, remoteSize, hasSize, lastEmit);
      while (true) {
        if (w.stop.load()) { ok = false; break; }
        uint32_t id = reqId++;
        buf[0] = FXP_READ;
        putU32(buf + 1, id);
        putU32(buf + 5, uint32_t(hlen));
        memcpy(buf + 9, handle, hlen);
        putU64(buf + 9 + hlen, offset);
        putU32(buf + 17 + hlen, uint32_t(ChunkSize));
        if (!sendPacket(ch, buf, 21 + hlen)) { ok = false; break; }

        uint8_t type = 0;
        size_t plen = 0;
        if (!recvPacket(ch, buf, BufCap, type, plen)) { ok = false; break; }
        const uint8_t *body = buf + 1;
        if (type == FXP_STATUS) {
          uint32_t code = 0;
          if (!parseStatus(body, plen, id, code) || code != FX_EOF) ok = false;
          break;
        }
        if (type != FXP_DATA || plen < 8 || getU32(body) != id) { ok = false; break; }
        uint32_t dlen = getU32(body + 4);
        if (8 + dlen > plen) { ok = false; break; }
        if (dlen == 0) break;
        auto we = Storage::writeChunk(ws, body + 8, dlen);
        if (we != Storage::Error::Ok) {
          ok = false;
          if (we == Storage::Error::NoCard) res.outcome = Outcome::NoCard;
          break;
        }
        offset += dlen;
        updateProgress(offset, remoteSize, hasSize, lastEmit);
      }

      sftpClose(ch, buf, BufCap, reqId++, handle, hlen);
      if (!ok || w.stop.load()) {
        Storage::closeWrite(ws, false);
        if (w.stop.load()) {
          res.outcome = Outcome::Cancelled;
          res.message = CT_TEXT(ScpCancelled);
        } else if (res.outcome == Outcome::NoCard) {
          res.message = CT_TEXT(NoSdCardDetected);
        }
        break;
      }

      if (Storage::closeWrite(ws, true) != Storage::Error::Ok) {
        Storage::removePath(localTmp, w.sdGen);
        res.message = CT_TEXT(SdCardIOError);
        break;
      }

      auto ce = commitLocalTemp(localTmp, w.spec.localPath, localExists, w.sdGen);
      if (ce != Storage::Error::Ok) {
        Storage::removePath(localTmp, w.sdGen);
        res.message = Storage::errorMessage(ce);
        break;
      }

      res.outcome = Outcome::Ok;
      res.bytes = offset;
      res.message = CT_TEXT(ScpDone);
    }
  } while (false);

  if (ch) { ssh_channel_close(ch); ssh_channel_free(ch); }
  if (sess) { ssh_disconnect(sess); ssh_free(sess); }
  if (libInited) ssh_finalize();
  if (buf) { Profiles::wipe(buf, BufCap); free(buf); }

  res.elapsedMs = uint32_t(millis() - w.startedMs);
  {
    std::lock_guard<std::mutex> lk(w.mu);
    w.summary = res;
    Profiles::wipe(&w.account, sizeof w.account);
    Profiles::wipe(w.keyPem, sizeof w.keyPem);
  }
  w.state.store(State::Finished);
#ifdef ARDUINO_ARCH_ESP32
  vTaskDelete(nullptr);
#endif
}

Result start(const Spec &spec, bool overwriteConfirmed, bool wifiOnline,
             int activeSshCount, size_t freeHeap, size_t maxAlloc) {
  if (!wifiOnline) return {Status::Denied, CT_TEXT(OfflineConnectWiFiFirst)};
  if (w.state.load() != State::Idle) return {Status::Busy, CT_TEXT(ScpBusy)};
  if (activeSshCount >= Remote::MaxSessions) return {Status::Busy, CT_TEXT(ScpNoMem)};
  if (freeHeap < MinFreeHeap || maxAlloc < MinMaxAlloc) return {Status::Failed, CT_TEXT(ScpNoMem)};
  if (Storage::ensureMounted() != Storage::Error::Ok) return {Status::Failed, CT_TEXT(NoSdCardDetected)};

  // Pre-validate local side before spawning worker.
  bool localIsDir = false;
  size_t localSize = 0;
  auto st = Storage::statPath(spec.localPath, localIsDir, localSize);
  if (spec.dir == Direction::Upload) {
    if (st != Storage::Error::Ok) return {Status::Failed, Storage::errorMessage(st)};
    if (localIsDir) return {Status::Failed, CT_TEXT(NotAReadableFile)};
  } else {
    if (st == Storage::Error::Ok) {
      if (localIsDir) return {Status::Failed, CT_TEXT(NotAReadableFile)};
      if (!overwriteConfirmed) return {Status::Confirm, CT_TEXT(ScpOverwritePrompt)};
    } else if (st != Storage::Error::NotFound) {
      return {Status::Failed, Storage::errorMessage(st)};
    }
  }

  Profiles::Login acc{};
  if (!Profiles::ssh.read(spec.accountIndex, acc))
    return {Status::Failed, CT_TEXT(AccountNotFound)};
  Profiles::DeviceKey dk{};
  if (acc.usesKey() && !Profiles::readKey(dk)) {
    Profiles::wipe(&acc, sizeof acc);
    return {Status::Failed, CT_TEXT(DeviceKeyUnavailable)};
  }

  {
    std::lock_guard<std::mutex> lk(w.mu);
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
  if (xTaskCreate(runWorker, "ct-scp", 16384, nullptr, 1, nullptr) != pdPASS) {
    w.state.store(State::Idle);
    Profiles::wipe(&w.account, sizeof w.account);
    return {Status::Failed, CT_TEXT(ScpNoMem)};
  }
#else
  std::thread([] { runWorker(nullptr); }).detach();
#endif
  return {Status::Pending};
}

#else // Host unit-test simulation

static SimConfig gSim;
SimConfig &sim() { return gSim; }
void simReset() {
  gSim = SimConfig{};
  std::lock_guard<std::mutex> lk(w.mu);
  Profiles::wipe(&w.account, sizeof w.account);
  w.prog = Progress{};
  w.summary = Summary{};
  w.stop.store(false);
  w.state.store(State::Idle);
}

Result start(const Spec &spec, bool overwriteConfirmed, bool wifiOnline,
             int activeSshCount, size_t freeHeap, size_t maxAlloc) {
  if (!wifiOnline) return {Status::Denied, CT_TEXT(OfflineConnectWiFiFirst)};
  if (w.state.load() != State::Idle) return {Status::Busy, CT_TEXT(ScpBusy)};
  if (activeSshCount >= Remote::MaxSessions) return {Status::Busy, CT_TEXT(ScpNoMem)};
  if (freeHeap < MinFreeHeap || maxAlloc < MinMaxAlloc) return {Status::Failed, CT_TEXT(ScpNoMem)};
  if (Storage::ensureMounted() != Storage::Error::Ok) return {Status::Failed, CT_TEXT(NoSdCardDetected)};

  bool localIsDir = false;
  size_t localSize = 0;
  auto st = Storage::statPath(spec.localPath, localIsDir, localSize);
  if (spec.dir == Direction::Upload) {
    if (st != Storage::Error::Ok) return {Status::Failed, Storage::errorMessage(st)};
    if (localIsDir) return {Status::Failed, CT_TEXT(NotAReadableFile)};
  } else {
    if (st == Storage::Error::Ok) {
      if (localIsDir) return {Status::Failed, CT_TEXT(NotAReadableFile)};
      if (!overwriteConfirmed) return {Status::Confirm, CT_TEXT(ScpOverwritePrompt)};
    } else if (st != Storage::Error::NotFound) {
      return {Status::Failed, Storage::errorMessage(st)};
    }
  }

  Profiles::Login acc{};
  if (!Profiles::ssh.read(spec.accountIndex, acc))
    return {Status::Failed, CT_TEXT(AccountNotFound)};

  {
    std::lock_guard<std::mutex> lk(w.mu);
    w.spec = spec;
    w.account = acc;
    w.overwriteConfirmed = overwriteConfirmed;
    w.sdGen = Storage::generation;
    w.startedMs = millis();
    w.prog = Progress{};
    w.summary = Summary{};
  }
  Profiles::wipe(&acc, sizeof acc);
  w.stop.store(false);
  ++gSim.activeWorkers;
  ++gSim.totalRuns;
  w.state.store(State::Running);
  return {Status::Pending};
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
  } else if (gSim.failTransfer) {
    res.outcome = Outcome::Failed;
    res.message = CT_TEXT(ScpFailed);
  } else if (w.spec.dir == Direction::Upload) {
    if (gSim.remoteExists && gSim.remoteIsDir) {
      res.message = CT_TEXT(NotAReadableFile);
    } else if (gSim.remoteExists && !w.overwriteConfirmed) {
      res.outcome = Outcome::NeedOverwrite;
      res.message = CT_TEXT(ScpOverwritePrompt);
    } else if (gSim.remoteExists && !gSim.supportPosixRename) {
      res.outcome = Outcome::Failed;
      res.message = CT_TEXT(ScpFailed);
    } else {
      std::string out;
      char chunk[ChunkSize];
      size_t off = 0, got = 0, total = 0;
      bool ok = true;
      while (true) {
        if (Storage::generation != w.sdGen) { ok = false; res.outcome = Outcome::NoCard; break; }
        auto e = Storage::readChunk(w.spec.localPath, off, chunk, sizeof chunk, got, total);
        if (e != Storage::Error::Ok) { ok = false; break; }
        if (!got) break;
        out.append(chunk, got);
        off += got;
        if (off >= total) break;
      }
      if (ok) {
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
    if (!gSim.remoteExists) {
      res.message = CT_TEXT(FileOrFolderNotFound);
    } else if (gSim.remoteIsDir) {
      res.message = CT_TEXT(NotAReadableFile);
    } else {
      bool localExists = false, localIsDir = false;
      size_t dummy = 0;
      if (Storage::statPath(w.spec.localPath, localIsDir, dummy) == Storage::Error::Ok)
        localExists = true;
      char localTmp[Storage::MaxPath]{};
      Storage::WriteStream ws{};
      if (makeTempPath(w.spec.localPath, "tmp", localTmp, sizeof localTmp) &&
          Storage::openWrite(localTmp, ws) == Storage::Error::Ok) {
        size_t off = 0;
        bool ok = true;
        while (off < gSim.remoteContent.size()) {
          size_t n = gSim.remoteContent.size() - off;
          if (n > ChunkSize) n = ChunkSize;
          auto we = Storage::writeChunk(ws, reinterpret_cast<const uint8_t *>(gSim.remoteContent.data() + off), n);
          if (we != Storage::Error::Ok) { ok = false; break; }
          off += n;
        }
        if (ok && Storage::closeWrite(ws, true) == Storage::Error::Ok &&
            commitLocalTemp(localTmp, w.spec.localPath, localExists, w.sdGen) == Storage::Error::Ok) {
          res.outcome = Outcome::Ok;
          res.bytes = off;
          res.message = CT_TEXT(ScpDone);
        } else {
          Storage::closeWrite(ws, false);
          Storage::removePath(localTmp, w.sdGen);
          res.message = CT_TEXT(SdCardIOError);
        }
      }
    }
  }

  if (gSim.activeWorkers > 0) --gSim.activeWorkers;
  {
    std::lock_guard<std::mutex> lk(w.mu);
    w.summary = res;
    Profiles::wipe(&w.account, sizeof w.account);
  }
  w.state.store(State::Finished);
}
#endif
} // namespace CT::Scp

#endif // CT_FEATURE_SCP
