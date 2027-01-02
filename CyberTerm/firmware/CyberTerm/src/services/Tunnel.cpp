#include "Tunnel.h"

namespace CT::Tunnel {

uint32_t BackoffTracker::onTransientFailure(uint32_t nowMs, uint32_t jitterPct) {
  ++failures;
  onlineSinceMs = 0;
  uint32_t base = 0;
  if (failures >= CooldownThreshold) {
    base = CooldownMs;
  } else {
    uint32_t idx = failures - 1;
    if (idx > 5) idx = 5;
    base = LadderMs[idx];
    if (jitterPct > 20) jitterPct = 20;
    uint32_t add = (base * jitterPct) / 100u;
    base += add;
    if (base > MaxBackoffMs) base = MaxBackoffMs;
  }
  waitStartMs = nowMs;
  waitDurationMs = base;
  waiting = true;
  return base;
}

void BackoffTracker::onOnline(uint32_t nowMs) {
  waiting = false;
  waitDurationMs = 0;
  onlineSinceMs = nowMs ? nowMs : 1;
}

void BackoffTracker::tickOnline(uint32_t nowMs) {
  if (onlineSinceMs && failures > 0) {
    if (uint32_t(nowMs - onlineSinceMs) >= StableResetMs) {
      failures = 0;
    }
  }
}

bool BackoffTracker::retryDue(uint32_t nowMs) const {
  if (!waiting) return false;
  return uint32_t(nowMs - waitStartMs) >= waitDurationMs;
}

uint32_t BackoffTracker::remainingSec(uint32_t nowMs) const {
  if (!waiting) return 0;
  uint32_t elapsed = uint32_t(nowMs - waitStartMs);
  if (elapsed >= waitDurationMs) return 0;
  return (waitDurationMs - elapsed + 999u) / 1000u;
}

} // namespace CT::Tunnel

#if CT_FEATURE_TUNNEL

#include "RemoteAuth.h"
#include "Sshd.h"
#include "TunnelBridge.h"
#include "TunnelProto.h"
#include "../../Profiles.h"
#include <Arduino.h>
#include <esp_random.h>
#include <atomic>
#include <mutex>
#include <new>
#include <stdio.h>
#include <string.h>

#if defined(ARDUINO_ARCH_ESP32) || defined(CT_REAL_LIBSSH)
#include "SshRuntime.h"
#include <libssh/libssh.h>
#endif

#ifdef ARDUINO_ARCH_ESP32
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <fcntl.h>
#include <errno.h>
#elif defined(CT_REAL_LIBSSH)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <thread>
#endif

namespace CT::Tunnel {

static std::mutex sLock;
static Snapshot sSnap{};
static BackoffTracker sBackoff{};
static std::atomic<bool> sStopReq{false};
static std::atomic<bool> sWorkerAlive{false};
static std::atomic<uint32_t> sGeneration{0};
static uint32_t sNextOpId = 1;
static bool sDesiredOnline = false;
static bool sLockedMode = false;

#ifdef ARDUINO_ARCH_ESP32
static TaskHandle_t sTask = nullptr;
#elif defined(CT_REAL_LIBSSH)
static std::thread sThread;
#endif

const char *stateName(State s) {
  switch (s) {
    case State::Off: return "Off";
    case State::Starting: return "Starting";
    case State::WaitingNetwork: return "WaitingNetwork";
    case State::WaitingResource: return "WaitingResource";
    case State::Connecting: return "Connecting";
    case State::Authenticating: return "Authenticating";
    case State::Registering: return "Registering";
    case State::Online: return "Online";
    case State::Backoff: return "Backoff";
    case State::Blocked: return "Blocked";
    case State::Stopping: return "Stopping";
  }
  return "Off";
}

void begin() {
  TunnelAuth::begin();
  std::lock_guard<std::mutex> lk(sLock);
  sSnap = Snapshot{};
  sSnap.state = State::Off;
  sBackoff.reset();
  sStopReq.store(false);
  sDesiredOnline = false;
  sLockedMode = false;
}

Snapshot snapshot() {
  std::lock_guard<std::mutex> lk(sLock);
  Snapshot out = sSnap;
  out.generation = sGeneration.load();
  out.consecutiveFailures = sBackoff.failures;
  out.nextRetryInSec = sBackoff.remainingSec(uint32_t(millis()));
  auto ss = Sshd::snapshot();
  if (ss.entryMode == Sshd::EntryMode::Loopback) {
    out.loopbackPort = ss.port;
    out.activeUser = ss.activeUser;
  }
  return out;
}

bool isRunning() {
  std::lock_guard<std::mutex> lk(sLock);
  return sSnap.state != State::Off;
}

bool isOnline() {
  std::lock_guard<std::mutex> lk(sLock);
  return sSnap.state == State::Online && sSnap.registered;
}

bool hasActiveClient() {
  return isOnline() && Sshd::hasActiveClient();
}

uint32_t currentGeneration() { return sGeneration.load(); }

static bool isPermanentError(ErrorKind k) {
  return k == ErrorKind::HostKeyMismatch || k == ErrorKind::AuthDenied ||
         k == ErrorKind::PortConflict || k == ErrorKind::PolicyDenied ||
         k == ErrorKind::ProtocolError;
}

#if defined(ARDUINO_ARCH_ESP32) || defined(CT_REAL_LIBSSH)

static void closeSock(socket_t fd) {
#ifdef _WIN32
  closesocket(fd);
#else
  close(fd);
#endif
}

static void setNonBlocking(socket_t fd) {
#ifdef _WIN32
  u_long mode = 1;
  ioctlsocket(fd, FIONBIO, &mode);
#else
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#endif
}

static void sleepMs(uint32_t ms) {
#ifdef ARDUINO_ARCH_ESP32
  vTaskDelay(pdMS_TO_TICKS(ms));
#else
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
#endif
}

static bool verifyGatewayHostKey(ssh_session sess, const char *expectedFinger) {
  ssh_key srvKey = nullptr;
  if (ssh_get_server_publickey(sess, &srvKey) != SSH_OK || !srvKey) return false;
  unsigned char *hash = nullptr;
  size_t hlen = 0;
  bool ok = false;
  if (ssh_get_publickey_hash(srvKey, SSH_PUBLICKEY_HASH_SHA256, &hash, &hlen) == SSH_OK && hash) {
    char *fp = ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256, hash, hlen);
    if (fp) {
      ok = (strcmp(fp, expectedFinger) == 0);
      ssh_string_free_char(fp);
    }
    ssh_clean_pubkey_hash(&hash);
  }
  ssh_key_free(srvKey);
  return ok;
}

static socket_t connectLoopback(uint16_t port) {
  socket_t fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd == SSH_INVALID_SOCKET) return SSH_INVALID_SOCKET;
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
  if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) {
    closeSock(fd);
    return SSH_INVALID_SOCKET;
  }
  setNonBlocking(fd);
  return fd;
}

static void runOuterSession(uint32_t myGen, const TunnelAuth::Config &cfg,
                            const TunnelAuth::ClientKey &ck, uint16_t loopbackPort) {
  CT::Ssh::Lease lease;
  if (lease.acquire(true) != CT::Ssh::Lease::Result::Ok) {
    std::lock_guard<std::mutex> lk(sLock);
    if (sGeneration.load() == myGen) {
      sSnap.lastErrorKind = ErrorKind::LowResource;
      sSnap.lastError = "SSH runtime busy";
    }
    return;
  }

  ssh_session sess = nullptr;
  ssh_key privKey = nullptr;
  ssh_channel ctrlCh = nullptr;
  ssh_channel fwdCh = nullptr;
  socket_t localFd = SSH_INVALID_SOCKET;
#ifdef ARDUINO_ARCH_ESP32
  void *pumpMem = ps_calloc(1, sizeof(TunnelBridge::BidirectionalPump));
  auto *pump = pumpMem ? new (pumpMem) TunnelBridge::BidirectionalPump() : nullptr;
#else
  auto *pump = new (std::nothrow) TunnelBridge::BidirectionalPump();
#endif

  ErrorKind errKind = ErrorKind::Transient;
  const char *errMsg = "Disconnected";

  do {
    if (!pump) { errKind = ErrorKind::LowResource; errMsg = "Out of memory"; break; }
    sess = ssh_new();
    if (!sess) { errKind = ErrorKind::LowResource; errMsg = "Session alloc failed"; break; }

    unsigned int portOpt = cfg.gatewayPort;
    long timeoutOpt = 10;
    bool procConfig = false;
    ssh_options_set(sess, SSH_OPTIONS_HOST, cfg.host);
    ssh_options_set(sess, SSH_OPTIONS_PORT, &portOpt);
    ssh_options_set(sess, SSH_OPTIONS_USER, TunnelAuth::GatewayUser);
    ssh_options_set(sess, SSH_OPTIONS_TIMEOUT, &timeoutOpt);
    ssh_options_set(sess, SSH_OPTIONS_PROCESS_CONFIG, &procConfig);

    {
      std::lock_guard<std::mutex> lk(sLock);
      if (sGeneration.load() != myGen) break;
      sSnap.state = State::Connecting;
    }

    if (ssh_connect(sess) != SSH_OK) {
      errKind = ErrorKind::Transient;
      errMsg = "Gateway connect failed";
      break;
    }

    // Strict gateway Host Key SHA-256 verification (never auto-trust).
    if (!verifyGatewayHostKey(sess, cfg.hostFinger)) {
      errKind = ErrorKind::HostKeyMismatch;
      errMsg = "Gateway host key mismatch";
      break;
    }

    {
      std::lock_guard<std::mutex> lk(sLock);
      if (sGeneration.load() != myGen) break;
      sSnap.state = State::Authenticating;
    }

    if (ssh_pki_import_privkey_base64(ck.pem, nullptr, nullptr, nullptr, &privKey) != SSH_OK || !privKey) {
      errKind = ErrorKind::AuthDenied;
      errMsg = "Invalid tunnel client key";
      break;
    }
    if (ssh_userauth_publickey(sess, TunnelAuth::GatewayUser, privKey) != SSH_AUTH_SUCCESS) {
      errKind = ErrorKind::AuthDenied;
      errMsg = "Gateway rejected tunnel key";
      break;
    }
    lease.authenticated();

    {
      std::lock_guard<std::mutex> lk(sLock);
      if (sGeneration.load() != myGen) break;
      sSnap.state = State::Registering;
    }

    // Request tcpip-forward with empty bind address and protocol placeholder port 80.
    int boundPort = 0;
    if (ssh_channel_listen_forward(sess, "", TunnelAuth::ForwardPlaceholderPort, &boundPort) != SSH_OK) {
      errKind = ErrorKind::PolicyDenied;
      errMsg = "Gateway forward request denied";
      break;
    }

    ctrlCh = ssh_channel_new(sess);
    if (!ctrlCh || ssh_channel_open_session(ctrlCh) != SSH_OK) {
      errKind = ErrorKind::ProtocolError;
      errMsg = "Control channel open failed";
      break;
    }

    char execCmd[96]{};
    if (!TunnelProto::buildExecCommand(cfg, execCmd, sizeof execCmd) ||
        ssh_channel_request_exec(ctrlCh, execCmd) != SSH_OK) {
      errKind = ErrorKind::ProtocolError;
      errMsg = "Gateway exec request failed";
      break;
    }

    // Read registration receipt within 5 s using bounded parser.
    TunnelProto::ReceiptParser parser{};
    char rbuf[256];
    uint32_t regStart = uint32_t(millis());
    while (!sStopReq.load() && sGeneration.load() == myGen &&
           parser.status == TunnelProto::ReceiptStatus::Pending &&
           uint32_t(millis() - regStart) < 5000) {
      int n = ssh_channel_read_nonblocking(ctrlCh, rbuf, sizeof rbuf, 0);
      if (n > 0) {
        parser.feed(rbuf, size_t(n), cfg);
      } else if (n == SSH_EOF || ssh_channel_is_eof(ctrlCh) || ssh_channel_is_closed(ctrlCh)) {
        parser.finishEof();
        break;
      } else if (n == SSH_ERROR) {
        parser.finishEof();
        break;
      } else {
        sleepMs(20);
      }
    }

    if (parser.status != TunnelProto::ReceiptStatus::Ok) {
      if (parser.status == TunnelProto::ReceiptStatus::PortConflict) {
        errKind = ErrorKind::PortConflict;
        errMsg = "Proxy port or name conflict";
      } else if (parser.status == TunnelProto::ReceiptStatus::AuthDenied) {
        errKind = ErrorKind::AuthDenied;
        errMsg = "Gateway proxy denied";
      } else if (parser.status == TunnelProto::ReceiptStatus::Pending) {
        errKind = ErrorKind::Transient;
        errMsg = "Registration timeout";
      } else {
        errKind = ErrorKind::ProtocolError;
        errMsg = "Invalid gateway receipt";
      }
      break;
    }

    // Registered & Online!
    {
      std::lock_guard<std::mutex> lk(sLock);
      if (sGeneration.load() != myGen) break;
      sSnap.state = State::Online;
      sSnap.registered = true;
      sSnap.lastErrorKind = ErrorKind::None;
      sSnap.lastError = nullptr;
      sBackoff.onOnline(uint32_t(millis()));
    }

    uint8_t ioBuf[TunnelBridge::TurnMax];
    while (!sStopReq.load() && sGeneration.load() == myGen && ssh_is_connected(sess) &&
           !ssh_channel_is_closed(ctrlCh) && !ssh_channel_is_eof(ctrlCh)) {
      uint32_t now = uint32_t(millis());
      {
        std::lock_guard<std::mutex> lk(sLock);
        sBackoff.tickOnline(now);
      }

      // Drain control channel heartbeats without leaking to inner SSHD.
      int cn = ssh_channel_read_nonblocking(ctrlCh, rbuf, sizeof rbuf, 0);
      if (cn == SSH_ERROR || cn == SSH_EOF) break;

      // Accept incoming forwarded-tcpip channel from gateway.
      int destPort = 0;
      ssh_channel incoming = ssh_channel_accept_forward(sess, 10, &destPort);
      if (incoming) {
        if (fwdCh != nullptr) {
          // Single concurrent inner session: reject second forwarded channel cleanly.
          ssh_channel_send_eof(incoming);
          ssh_channel_close(incoming);
          ssh_channel_free(incoming);
        } else {
          socket_t lfd = connectLoopback(loopbackPort);
          if (lfd == SSH_INVALID_SOCKET) {
            ssh_channel_send_eof(incoming);
            ssh_channel_close(incoming);
            ssh_channel_free(incoming);
          } else {
            fwdCh = incoming;
            localFd = lfd;
            pump->reset();
          }
        }
      }

      // Pump active bridge (single owner, bounded 1 KiB per direction).
      if (fwdCh) {
        // 1. Gateway channel -> pump
        if (!pump->gwEof && pump->gwToLocal.freeSpace() > 0) {
          size_t want = pump->gwToLocal.freeSpace();
          if (want > sizeof ioBuf) want = sizeof ioBuf;
          int n = ssh_channel_read_nonblocking(fwdCh, ioBuf, uint32_t(want), 0);
          if (n > 0) pump->onGwRead(ioBuf, size_t(n), now);
          else if (n == SSH_EOF || ssh_channel_is_eof(fwdCh)) pump->markGwEof(now);
          else if (n == SSH_ERROR) pump->cancel();
        }
        // 2. Pump -> local loopback socket
        size_t toLocal = pump->nextToLocal(ioBuf, sizeof ioBuf);
        if (toLocal > 0) {
          int w = send(localFd, reinterpret_cast<const char *>(ioBuf), int(toLocal), 0);
          if (w > 0) pump->ackToLocal(size_t(w), now);
          else if (w < 0) {
#ifdef _WIN32
            int e = WSAGetLastError();
            if (e != WSAEWOULDBLOCK) pump->cancel();
#else
            if (errno != EAGAIN && errno != EWOULDBLOCK) pump->cancel();
#endif
          }
        }
        if (pump->shouldCloseLocalWrite()) {
#ifdef _WIN32
          shutdown(localFd, SD_SEND);
#else
          shutdown(localFd, SHUT_WR);
#endif
          pump->localWriteClosed = true;
        }

        // 3. Local loopback socket -> pump
        if (!pump->localEof && pump->localToGw.freeSpace() > 0) {
          size_t want = pump->localToGw.freeSpace();
          if (want > sizeof ioBuf) want = sizeof ioBuf;
          int n = recv(localFd, reinterpret_cast<char *>(ioBuf), int(want), 0);
          if (n > 0) pump->onLocalRead(ioBuf, size_t(n), now);
          else if (n == 0) pump->markLocalEof(now);
          else {
#ifdef _WIN32
            int e = WSAGetLastError();
            if (e != WSAEWOULDBLOCK) pump->cancel();
#else
            if (errno != EAGAIN && errno != EWOULDBLOCK) pump->cancel();
#endif
          }
        }
        // 4. Pump -> gateway channel
        size_t toGw = pump->nextToGw(ioBuf, sizeof ioBuf);
        if (toGw > 0) {
          int w = ssh_channel_write(fwdCh, ioBuf, uint32_t(toGw));
          if (w > 0) pump->ackToGw(size_t(w), now);
          else if (w == SSH_ERROR) pump->cancel();
        }
        if (pump->shouldCloseGwWrite()) {
          ssh_channel_send_eof(fwdCh);
          pump->gwWriteClosed = true;
        }

        if (!pump->tick(now) || ssh_channel_is_closed(fwdCh)) {
          closeSock(localFd);
          localFd = SSH_INVALID_SOCKET;
          ssh_channel_close(fwdCh);
          ssh_channel_free(fwdCh);
          fwdCh = nullptr;
        }
      } else {
        sleepMs(15);
      }
    }
    errKind = ErrorKind::Transient;
    errMsg = "Gateway disconnected";
  } while (false);

  if (localFd != SSH_INVALID_SOCKET) closeSock(localFd);
  if (fwdCh) { ssh_channel_close(fwdCh); ssh_channel_free(fwdCh); }
  if (ctrlCh) { ssh_channel_close(ctrlCh); ssh_channel_free(ctrlCh); }
  if (privKey) ssh_key_free(privKey);
  if (sess) {
    if (ssh_is_connected(sess)) ssh_disconnect(sess);
    ssh_free(sess);
  }
  if (pump) {
#ifdef ARDUINO_ARCH_ESP32
    pump->~BidirectionalPump();
    free(pump);
#else
    delete pump;
#endif
  }
  lease.reset();

  if (!sStopReq.load() && sGeneration.load() == myGen) {
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.registered = false;
    sSnap.lastErrorKind = errKind;
    sSnap.lastError = errMsg;
    if (isPermanentError(errKind)) {
      sSnap.state = State::Blocked;
      sDesiredOnline = false;
    } else {
      uint32_t rnd = 0;
      esp_fill_random(reinterpret_cast<uint8_t *>(&rnd), sizeof rnd);
      uint32_t jitter = rnd % 21u;
      sBackoff.onTransientFailure(uint32_t(millis()), jitter);
      sSnap.state = State::Backoff;
    }
  }
}

static void workerLoop(uint32_t myGen) {
  TunnelAuth::Config cfg{};
  TunnelAuth::ClientKey ck{};
  if (!TunnelAuth::readConfig(cfg) || !TunnelAuth::readClientKey(ck)) {
    std::lock_guard<std::mutex> lk(sLock);
    if (sGeneration.load() == myGen) {
      sSnap.state = State::Blocked;
      sSnap.lastErrorKind = ErrorKind::PolicyDenied;
      sSnap.lastError = "Missing tunnel config or key";
    }
    sWorkerAlive.store(false);
    return;
  }

  // Wait for loopback SSHD to become Listening and obtain its ephemeral port.
  uint16_t loopbackPort = 0;
  for (int i = 0; i < 100 && !sStopReq.load() && sGeneration.load() == myGen; ++i) {
    auto ss = Sshd::snapshot();
    if (ss.entryMode == Sshd::EntryMode::Loopback && ss.state == Sshd::State::Listening && ss.port != 0) {
      loopbackPort = ss.port;
      break;
    }
    sleepMs(25);
  }
  if (!loopbackPort) {
    std::lock_guard<std::mutex> lk(sLock);
    if (sGeneration.load() == myGen) {
      sSnap.state = State::Off;
      sSnap.lastErrorKind = ErrorKind::LowResource;
      sSnap.lastError = "Loopback SSHD failed to start";
    }
    sWorkerAlive.store(false);
    return;
  }

  while (!sStopReq.load() && sGeneration.load() == myGen) {
    {
      std::lock_guard<std::mutex> lk(sLock);
      if (sSnap.state == State::Blocked) break;
      if (sSnap.state == State::Backoff && !sBackoff.retryDue(uint32_t(millis()))) {
        // Wait for backoff timer
      } else if (sSnap.state != State::WaitingNetwork) {
        goto doConnect;
      }
    }
    sleepMs(50);
    continue;

  doConnect:
    runOuterSession(myGen, cfg, ck, loopbackPort);
    if (sStopReq.load() || sGeneration.load() != myGen) break;
    {
      std::lock_guard<std::mutex> lk(sLock);
      if (sSnap.state == State::Blocked) break;
    }
  }

  Sshd::stop("Tunnel stopped");
  Sshd::waitStopped();
  {
    std::lock_guard<std::mutex> lk(sLock);
    if ((sGeneration.load() == myGen || sSnap.state == State::Stopping) && sSnap.state != State::Blocked) {
      sSnap.state = State::Off;
    }
    sSnap.registered = false;
    sSnap.activeUser = false;
  }
  sWorkerAlive.store(false);
}

#ifdef ARDUINO_ARCH_ESP32
static void espWorkerEntry(void *arg) {
  uint32_t gen = uint32_t(uintptr_t(arg));
  workerLoop(gen);
  sTask = nullptr;
  vTaskDelete(nullptr);
}
#endif

#endif // ARDUINO_ARCH_ESP32 || CT_REAL_LIBSSH

Result start(bool wifiOnline, const char *ssid, bool locked, uint32_t nowMs) {
  if (!Profiles::hasPin()) return {Status::Denied, CT_TEXT(SshdNeedPin)};
  if (RemoteAuth::damaged() || !RemoteAuth::hasHostKey() || !RemoteAuth::hasUserKey())
    return {Status::Denied, CT_TEXT(SshdNeedIdentity)};
  if (TunnelAuth::damaged() || !TunnelAuth::hasConfig() || !TunnelAuth::hasClientKey())
    return {Status::Denied, CT_TEXT(TunnelNeedConfig)};

  // Strict mutual exclusion: never silently stop LAN SSHD.
  auto ss = Sshd::snapshot();
  if (ss.state != Sshd::State::Off && ss.entryMode == Sshd::EntryMode::Lan) {
    return {Status::Busy, CT_TEXT(TunnelLanConflict)};
  }

  TunnelAuth::Config cfg{};
  if (!TunnelAuth::readConfig(cfg)) return {Status::Denied, CT_TEXT(TunnelNeedConfig)};
  if (cfg.approvedSsid[0] && wifiOnline && (!ssid || strcmp(ssid, cfg.approvedSsid) != 0)) {
    return {Status::Denied, CT_TEXT(TunnelWifiNotApproved)};
  }

  {
    std::lock_guard<std::mutex> lk(sLock);
    if (sSnap.state == State::Online || sSnap.state == State::Connecting ||
        sSnap.state == State::Authenticating || sSnap.state == State::Registering ||
        sSnap.state == State::WaitingNetwork || sSnap.state == State::Backoff) {
      return {Status::Ok}; // Idempotent
    }
    if (sSnap.state == State::Starting || sSnap.state == State::Stopping || sWorkerAlive.load()) {
      return {Status::Busy, CT_TEXT(SshdBusy)};
    }
  }

  // Start inner Loopback SSHD first (127.0.0.1 ephemeral port).
  Result lb = Sshd::startLoopback(locked && cfg.keepOnLock);
  if (!lb.ok() && lb.status != Status::Pending) return lb;

  uint32_t gen = ++sGeneration;
  {
    std::lock_guard<std::mutex> lk(sLock);
    sStopReq.store(false);
    sDesiredOnline = true;
    sLockedMode = locked;
    sBackoff.reset();
    sSnap = Snapshot{};
    sSnap.generation = gen;
    sSnap.operationId = sNextOpId++;
    strlcpy(sSnap.host, cfg.host, sizeof sSnap.host);
    sSnap.gatewayPort = cfg.gatewayPort;
    sSnap.remotePort = cfg.remotePort;
    strlcpy(sSnap.proxyName, cfg.proxyName, sizeof sSnap.proxyName);
    sSnap.keepOnLock = cfg.keepOnLock != 0;
    sSnap.autoConnect = cfg.autoConnect != 0;
    sSnap.state = wifiOnline ? State::Starting : State::WaitingNetwork;
  }

#if defined(ARDUINO_ARCH_ESP32)
  sWorkerAlive.store(true);
  BaseType_t ok = xTaskCreatePinnedToCore(espWorkerEntry, "ct_tunnel", 16 * 1024,
                                          reinterpret_cast<void *>(uintptr_t(gen)), 1, &sTask, 0);
  if (ok != pdPASS) {
    sWorkerAlive.store(false);
    Sshd::stop("Tunnel task failed");
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.state = State::Off;
    sDesiredOnline = false;
    return {Status::Busy, CT_TEXT(SshdLowMem)};
  }
  return {Status::Pending, nullptr, sSnap.operationId};
#elif defined(CT_REAL_LIBSSH)
  if (sThread.joinable()) sThread.join();
  sWorkerAlive.store(true);
  sThread = std::thread(workerLoop, gen);
  return {Status::Pending, nullptr, sSnap.operationId};
#else
  // Deterministic offline simulation for L2 tests.
  {
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.loopbackPort = Sshd::snapshot().port;
    if (wifiOnline) {
      sSnap.state = State::Online;
      sSnap.registered = true;
      sBackoff.onOnline(nowMs);
    } else {
      sSnap.state = State::WaitingNetwork;
    }
  }
  return {Status::Ok, nullptr, sSnap.operationId};
#endif
}

Result stop(bool disableAutoConnect, const char *reason) {
  bool unsaved = false;
  if (disableAutoConnect) {
    if (!TunnelAuth::disableAutoConnect()) {
      unsaved = true;
    }
  }

  ++sGeneration;
  sStopReq.store(true);
  {
    std::lock_guard<std::mutex> lk(sLock);
    sDesiredOnline = false;
    sBackoff.reset();
    sSnap.registered = false;
    sSnap.activeUser = false;
    if (disableAutoConnect && !unsaved) sSnap.autoConnect = false;
    if (reason) sSnap.lastError = reason;
#if !defined(ARDUINO_ARCH_ESP32) && !defined(CT_REAL_LIBSSH)
    sSnap.state = State::Off;
#else
    if (sWorkerAlive.load()) sSnap.state = State::Stopping;
    else sSnap.state = State::Off;
#endif
  }

  auto ss = Sshd::snapshot();
  if (ss.entryMode == Sshd::EntryMode::Loopback) {
    Sshd::stop(reason ? reason : "Tunnel stopped");
  }

  if (unsaved) {
    return {Status::Unsaved, CT_TEXT(TunnelUnsavedAuto)};
  }
  return {Status::Ok};
}

void waitStopped() {
#if defined(CT_REAL_LIBSSH)
  if (sThread.joinable()) sThread.join();
#elif defined(ARDUINO_ARCH_ESP32)
  for (int i = 0; i < 80 && sWorkerAlive.load(); ++i) {
    vTaskDelay(pdMS_TO_TICKS(50));
  }
#endif
  Sshd::waitStopped();
}

void poll(bool wifiOnline, const char *ssid, uint32_t nowMs) {
#if defined(CT_REAL_LIBSSH)
  if (!sWorkerAlive.load() && sThread.joinable()) sThread.join();
#endif
  std::lock_guard<std::mutex> lk(sLock);
  if (sSnap.state == State::Online) {
    sBackoff.tickOnline(nowMs);
  }
  if (sSnap.state == State::WaitingNetwork && wifiOnline && sDesiredOnline) {
    TunnelAuth::Config cfg{};
    if (TunnelAuth::readConfig(cfg) &&
        (!cfg.approvedSsid[0] || (ssid && !strcmp(ssid, cfg.approvedSsid)))) {
      sSnap.state = State::Connecting;
    }
  }
}

void onLockOrStandby() {
  Snapshot cur = snapshot();
  if (cur.state == State::Off) return;
  TunnelAuth::Config cfg{};
  if (TunnelAuth::readConfig(cfg) && cfg.keepOnLock && Profiles::hasPin()) {
    sLockedMode = true;
    Sshd::onLockOrStandby(true);
    return;
  }
  stop(false, "Locked");
}

void onUnlock() {
  sLockedMode = false;
  Sshd::onUnlock();
}

void onWifiState(bool online, const char *ssid, uint32_t nowMs) {
  if (!isRunning()) return;
  if (!online) {
    std::lock_guard<std::mutex> lk(sLock);
    if (sSnap.state != State::Off && sSnap.state != State::Blocked) {
      sSnap.state = State::WaitingNetwork;
      sSnap.registered = false;
    }
    return;
  }
  poll(online, ssid, nowMs);
}

void onAuthRevoked() {
  if (isRunning()) stop(false, "Authorization revoked");
}

void maybeAutoStart(bool wifiOnline, const char *ssid, bool locked, uint32_t nowMs) {
  if (isRunning() || !wifiOnline) return;
  TunnelAuth::Config cfg{};
  if (!TunnelAuth::readConfig(cfg) || !cfg.autoConnect || !cfg.keepOnLock) return;
  if (!Profiles::hasPin() || !TunnelAuth::hasClientKey() ||
      !RemoteAuth::hasHostKey() || !RemoteAuth::hasUserKey()) return;
  if (cfg.approvedSsid[0] && (!ssid || strcmp(ssid, cfg.approvedSsid) != 0)) return;
  start(wifiOnline, ssid, locked, nowMs);
}

#if !defined(ARDUINO_ARCH_ESP32) && !defined(CT_REAL_LIBSSH)
bool simDeliverEvent(uint32_t gen, ErrorKind err, const char *msg, uint32_t nowMs, uint32_t jitterPct) {
  std::lock_guard<std::mutex> lk(sLock);
  if (gen != sGeneration.load() || !sDesiredOnline || sSnap.state == State::Off) {
    return false; // Drop late callback from stale generation or stopped service!
  }
  sSnap.registered = false;
  sSnap.lastErrorKind = err;
  sSnap.lastError = msg;
  if (isPermanentError(err)) {
    sSnap.state = State::Blocked;
    sDesiredOnline = false;
  } else {
    sBackoff.onTransientFailure(nowMs, jitterPct);
    sSnap.state = State::Backoff;
  }
  return true;
}

bool simMarkOnline(uint32_t gen, uint32_t nowMs) {
  std::lock_guard<std::mutex> lk(sLock);
  if (gen != sGeneration.load() || !sDesiredOnline || sSnap.state == State::Off || sSnap.state == State::Blocked) {
    return false;
  }
  sSnap.state = State::Online;
  sSnap.registered = true;
  sSnap.lastErrorKind = ErrorKind::None;
  sSnap.lastError = nullptr;
  sBackoff.onOnline(nowMs);
  return true;
}
#endif

} // namespace CT::Tunnel

#endif // CT_FEATURE_TUNNEL
