#include "Sshd.h"
#if CT_FEATURE_SSHD

#include "RemoteAuth.h"
#include "RemoteSession.h"
#include "RemoteShare.h"
#include "RemoteShell.h"
#include "../../Profiles.h"
#include <Arduino.h>
#include <atomic>
#include <mutex>
#include <new>
#include <stdio.h>
#include <string.h>

#if defined(ARDUINO_ARCH_ESP32) || defined(CT_REAL_LIBSSH)
#include "SshRuntime.h"
#include <libssh/libssh.h>
#include <libssh/server.h>
#include <libssh/callbacks.h>
#endif

#ifdef ARDUINO_ARCH_ESP32
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <errno.h>
#elif defined(CT_REAL_LIBSSH)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <thread>
#endif

namespace CT::Sshd {

static constexpr uint32_t HandshakeTimeoutMs = 15000;
static constexpr uint32_t PtyTimeoutMs = 10000;
static constexpr uint32_t IdleTimeoutMs = 10u * 60u * 1000u;
static constexpr uint8_t MaxInvalidSigs = 3;
static constexpr uint8_t MaxPubkeyProbes = 8;
static constexpr uint32_t MinStartFreeInternalHeap = 32 * 1024;
static constexpr uint32_t MinStartLargestInternalBlock = 18 * 1024;
static constexpr uint32_t MinAcceptFreeInternalHeap = 20 * 1024;
static constexpr uint32_t MinAcceptLargestInternalBlock = 10 * 1024;
static constexpr uint32_t MinFreePsram = 128 * 1024;
static char sErrBuf[48]{};

static std::mutex sLock;
static Snapshot sSnap{};
static std::atomic<bool> sStopReq{false};
static std::atomic<bool> sKickUser{false};
static std::atomic<bool> sLockStatusOnly{false};
static std::atomic<bool> sWorkerAlive{false};
static uint32_t sNextOpId = 1;
static uint32_t sSessionSeq = 0;

#ifdef ARDUINO_ARCH_ESP32
static TaskHandle_t sTask = nullptr;
#elif defined(CT_REAL_LIBSSH)
static std::thread sThread;
#endif

const char *stateName(State s) {
  switch (s) {
    case State::Off: return "Off";
    case State::Starting: return "Starting";
    case State::Listening: return "Listening";
    case State::Handshake: return "Handshake";
    case State::AwaitPTY: return "AwaitPTY";
    case State::Active: return "Active";
    case State::Closing: return "Closing";
  }
  return "Off";
}

const char *entryModeName(EntryMode m) {
  switch (m) {
    case EntryMode::None: return "None";
    case EntryMode::Lan: return "LAN";
    case EntryMode::Loopback: return "Loopback";
  }
  return "None";
}

void begin() {
  RemoteAuth::begin();
  std::lock_guard<std::mutex> lk(sLock);
  sSnap = Snapshot{};
  sSnap.state = State::Off;
  sSnap.entryMode = EntryMode::None;
  sStopReq.store(false);
  sKickUser.store(false);
  sLockStatusOnly.store(false);
}

Snapshot snapshot() {
  std::lock_guard<std::mutex> lk(sLock);
  Snapshot out = sSnap;
  out.shareEnabled = RemoteShare::isEnabled();
  return out;
}

bool isRunning() {
  std::lock_guard<std::mutex> lk(sLock);
  return sSnap.state != State::Off;
}

bool hasActiveClient() {
  std::lock_guard<std::mutex> lk(sLock);
  return sSnap.activeUser && sSnap.state == State::Active;
}

static bool validIpv4(const char *ip) {
  if (!ip || !*ip || !strcmp(ip, "0.0.0.0")) return false;
  unsigned a = 0, b = 0, c = 0, d = 0;
  char tail = 0;
  if (sscanf(ip, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4) return false;
  return a <= 255 && b <= 255 && c <= 255 && d <= 255;
}

static bool checkResources(bool forAccept = false) {
#ifdef ARDUINO_ARCH_ESP32
  size_t freeInt = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  size_t maxBlk = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  size_t minFree = forAccept ? MinAcceptFreeInternalHeap : MinStartFreeInternalHeap;
  size_t minBlk = forAccept ? MinAcceptLargestInternalBlock : MinStartLargestInternalBlock;
  if (freeInt < minFree || maxBlk < minBlk || ESP.getFreePsram() < MinFreePsram) {
    snprintf(sErrBuf, sizeof sErrBuf, "Low mem %uK/%uK", unsigned(freeInt / 1024), unsigned(maxBlk / 1024));
    return false;
  }
#else
  (void)forAccept;
#endif
  return true;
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

struct ConnState {
  ssh_key allowedKey = nullptr;
  uint32_t expectedAuthGen = 0;
  ssh_channel channel = nullptr;
  bool signedIn = false;
  bool hasPty = false;
  bool hasShell = false;
  bool peerClosed = false;
  bool authFailed = false;
  uint8_t invalidSigs = 0;
  uint8_t probes = 0;
  uint32_t ptyCols = RemoteTerm::DefaultCols;
  uint32_t ptyRows = RemoteTerm::DefaultRows;
  uint32_t lastInputMs = 0;
  CT::Ssh::Lease *lease = nullptr;
  RemoteTerm::SessionContext *term = nullptr;
};

static int cbAuthPubkey(ssh_session, const char *user, ssh_key key, char state, void *userdata) {
  auto &c = *static_cast<ConnState *>(userdata);
  if (sStopReq.load() || RemoteAuth::authGeneration() != c.expectedAuthGen) {
    c.authFailed = true;
    return SSH_AUTH_DENIED;
  }
  if (c.invalidSigs >= MaxInvalidSigs || c.probes >= MaxPubkeyProbes) {
    c.authFailed = true;
    return SSH_AUTH_DENIED;
  }
  if (!user || strcmp(user, RemoteAuth::RemoteUser) != 0 || !key || !c.allowedKey ||
      ssh_key_cmp(key, c.allowedKey, SSH_KEY_CMP_PUBLIC) != 0) {
    if (state == SSH_PUBLICKEY_STATE_NONE) ++c.probes;
    else ++c.invalidSigs;
    if (c.invalidSigs >= MaxInvalidSigs) c.authFailed = true;
    return SSH_AUTH_DENIED;
  }
  if (state == SSH_PUBLICKEY_STATE_NONE) {
    ++c.probes;
    return SSH_AUTH_SUCCESS; // Public key probe only; NOT authenticated yet.
  }
  if (state != SSH_PUBLICKEY_STATE_VALID) {
    ++c.invalidSigs;
    if (c.invalidSigs >= MaxInvalidSigs) c.authFailed = true;
    return SSH_AUTH_DENIED;
  }
  c.signedIn = true;
  if (c.lease) c.lease->authenticated();
  return SSH_AUTH_SUCCESS;
}

static int cbPtyRequest(ssh_session, ssh_channel, const char *, int width, int height,
                        int /*pxw*/, int /*pxh*/, void *userdata) {
  auto &c = *static_cast<ConnState *>(userdata);
  if (!c.signedIn || c.hasPty) return -1;
  c.hasPty = true;
  c.ptyCols = width > 0 ? uint32_t(width) : 0;
  c.ptyRows = height > 0 ? uint32_t(height) : 0;
  return 0;
}

static int cbShellRequest(ssh_session, ssh_channel, void *userdata) {
  auto &c = *static_cast<ConnState *>(userdata);
  if (!c.signedIn || !c.hasPty || c.hasShell) return -1;
  c.hasShell = true;
  return 0;
}

static int cbWindowChange(ssh_session, ssh_channel, int width, int height,
                          int /*pxw*/, int /*pxh*/, void *userdata) {
  auto &c = *static_cast<ConnState *>(userdata);
  if (c.term && c.term->active) {
    c.term->resize(width > 0 ? uint32_t(width) : 0, height > 0 ? uint32_t(height) : 0);
  }
  return 0;
}

static int cbChannelData(ssh_session, ssh_channel, void *data, uint32_t len,
                         int isStderr, void *userdata) {
  if (isStderr) return int(len);
  auto &c = *static_cast<ConnState *>(userdata);
  if (!c.term || !c.term->active) return int(len);
  uint32_t now = uint32_t(millis());
  if (c.term->feedInput(static_cast<const uint8_t *>(data), len, now,
                        RemoteShell::execute, nullptr)) {
    c.lastInputMs = now;
  }
  return int(len);
}

static void cbChannelEof(ssh_session, ssh_channel, void *userdata) {
  static_cast<ConnState *>(userdata)->peerClosed = true;
}

static void cbChannelClose(ssh_session, ssh_channel, void *userdata) {
  static_cast<ConnState *>(userdata)->peerClosed = true;
}

static int cbRejectExec(ssh_session, ssh_channel, const char *, void *) { return -1; }
static int cbRejectSubsystem(ssh_session, ssh_channel, const char *, void *) { return -1; }
static int cbRejectEnv(ssh_session, ssh_channel, const char *, const char *, void *) { return -1; }

static ssh_channel_callbacks_struct sChanCb{};

static ssh_channel cbOpenSession(ssh_session session, void *userdata) {
  auto &c = *static_cast<ConnState *>(userdata);
  if (!c.signedIn || c.channel) return nullptr;
  ssh_channel ch = ssh_channel_new(session);
  if (!ch) return nullptr;
  sChanCb = ssh_channel_callbacks_struct{};
  ssh_callbacks_init(&sChanCb);
  sChanCb.userdata = &c;
  sChanCb.channel_pty_request_function = cbPtyRequest;
  sChanCb.channel_shell_request_function = cbShellRequest;
  sChanCb.channel_pty_window_change_function = cbWindowChange;
  sChanCb.channel_data_function = cbChannelData;
  sChanCb.channel_eof_function = cbChannelEof;
  sChanCb.channel_close_function = cbChannelClose;
  sChanCb.channel_exec_request_function = cbRejectExec;
  sChanCb.channel_subsystem_request_function = cbRejectSubsystem;
  sChanCb.channel_env_request_function = cbRejectEnv;
  if (ssh_set_channel_callbacks(ch, &sChanCb) != SSH_OK) {
    ssh_channel_free(ch);
    return nullptr;
  }
  c.channel = ch;
  return ch;
}

static void drainPendingPeers(socket_t listenFd) {
  // Reject any concurrent second TCP connection immediately without touching active user.
  for (int i = 0; i < 4; ++i) {
    socket_t extra = accept(listenFd, nullptr, nullptr);
    if (extra == SSH_INVALID_SOCKET) break;
    closeSock(extra);
  }
}

static void runOneClient(socket_t listenFd, socket_t clientFd,
                         const RemoteAuth::HostKey &hk, const RemoteAuth::UserKey &uk) {
  CT::Ssh::Lease lease;
  if (lease.acquire(true) != CT::Ssh::Lease::Result::Ok) {
    closeSock(clientFd);
    return;
  }

  ssh_key hostKey = nullptr;
  ssh_key allowedKey = nullptr;
  ssh_bind bind = nullptr;
  ssh_session sess = nullptr;
  ssh_event event = nullptr;
  bool adopted = false;
  bool attached = false;
  bool config = false;
  long timeout = 5;

  ConnState conn{};
  conn.expectedAuthGen = uk.generation;
  conn.lease = &lease;

#ifdef ARDUINO_ARCH_ESP32
  void *termMem = ps_calloc(1, sizeof(RemoteTerm::SessionContext));
  RemoteTerm::SessionContext *term = termMem ? new (termMem) RemoteTerm::SessionContext() : nullptr;
#else
  RemoteTerm::SessionContext *term = new (std::nothrow) RemoteTerm::SessionContext();
#endif
  conn.term = term;

  {
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.state = State::Handshake;
    sSnap.activeUser = false;
  }

  do {
    if (!term) break;
    if (ssh_pki_import_privkey_base64(hk.pem, nullptr, nullptr, nullptr, &hostKey) != SSH_OK) break;
    if (ssh_pki_import_pubkey_base64(uk.pubB64, SSH_KEYTYPE_ED25519, &allowedKey) != SSH_OK) break;
    conn.allowedKey = allowedKey;

    bind = ssh_bind_new();
    sess = ssh_new();
    if (!bind || !sess) break;
    if (ssh_bind_options_set(bind, SSH_BIND_OPTIONS_PROCESS_CONFIG, &config) != SSH_OK) break;
    if (ssh_options_set(sess, SSH_OPTIONS_TIMEOUT, &timeout) != SSH_OK) break;
    // bind takes ownership of hostKey on SSH_OK
    if (ssh_bind_options_set(bind, SSH_BIND_OPTIONS_IMPORT_KEY, hostKey) != SSH_OK) break;
    hostKey = nullptr;

    int rc = ssh_bind_accept_fd(bind, sess, clientFd);
#ifdef _WIN32
    if (rc != SSH_OK) {
      ssh_free(sess);
      sess = nullptr;
      int opt = 0, len = sizeof opt;
      adopted = getsockopt(clientFd, SOL_SOCKET, SO_TYPE,
                           reinterpret_cast<char *>(&opt), &len) == SOCKET_ERROR &&
                WSAGetLastError() == WSAENOTSOCK;
      break;
    }
#endif
    adopted = (ssh_get_fd(sess) == clientFd);
    if (rc != SSH_OK) break;

    ssh_server_callbacks_struct cb{};
    ssh_callbacks_init(&cb);
    cb.userdata = &conn;
    cb.auth_pubkey_function = cbAuthPubkey;
    cb.channel_open_request_session_function = cbOpenSession;
    if (ssh_set_server_callbacks(sess, &cb) != SSH_OK) break;
    ssh_set_auth_methods(sess, SSH_AUTH_METHOD_PUBLICKEY);

    if (ssh_handle_key_exchange(sess) != SSH_OK) break;

    event = ssh_event_new();
    if (!event || ssh_event_add_session(event, sess) != SSH_OK) break;
    attached = true;

    const uint32_t handshakeStart = uint32_t(millis());
    uint32_t authDoneAt = 0;

    // Wait for authentication + session channel + PTY + shell
    while (!sStopReq.load() && ssh_is_connected(sess) && !conn.authFailed && !conn.peerClosed) {
      drainPendingPeers(listenFd);
      if (RemoteAuth::authGeneration() != conn.expectedAuthGen) break;
      if (ssh_event_dopoll(event, 50) == SSH_ERROR) break;

      uint32_t now = uint32_t(millis());
      if (!conn.signedIn) {
        if (uint32_t(now - handshakeStart) >= HandshakeTimeoutMs) break;
      } else {
        if (!authDoneAt) {
          authDoneAt = now ? now : 1;
          std::lock_guard<std::mutex> lk(sLock);
          sSnap.state = State::AwaitPTY;
        }
        if (conn.hasShell) break;
        if (uint32_t(now - authDoneAt) >= PtyTimeoutMs) break;
      }
    }

    if (!conn.signedIn || !conn.hasShell || !conn.channel || sStopReq.load() || conn.peerClosed) {
      if (!conn.signedIn) {
        std::lock_guard<std::mutex> lk(sLock);
        ++sSnap.authFailures;
      }
      break;
    }

    // Enter Active interactive session.
    // When locked (V3.2 keepOnLock), share is strictly disabled for the lifetime of this session.
    const bool lockedSession = sLockStatusOnly.load();
    const bool shareOk = !lockedSession && RemoteShare::isAvailable();
    const auto &sh = RemoteShare::state();
    term->start(++sSessionSeq, sSessionSeq, shareOk, shareOk ? sh.mountGen : 0, shareOk ? sh.cardSerial : 0);
    term->resize(conn.ptyCols, conn.ptyRows);
    conn.lastInputMs = uint32_t(millis());
    sKickUser.store(false);
    {
      std::lock_guard<std::mutex> lk(sLock);
      sSnap.state = State::Active;
      sSnap.activeUser = true;
      sSnap.sessionStartMs = conn.lastInputMs;
    }

    term->writeLine(term->generation, lockedSession
        ? "CyberTerm Remote Shell (locked status-only). Type 'help' or 'exit'."
        : "CyberTerm Remote Shell (read-only). Type 'help' or 'exit'.");
    term->writePrompt();

    uint8_t txBuf[RemoteTerm::OutputTurnMax];
    while (!sStopReq.load() && !sKickUser.load() && ssh_is_connected(sess) &&
           !conn.peerClosed && !term->closeRequested &&
           !ssh_channel_is_closed(conn.channel) && !ssh_channel_is_eof(conn.channel)) {
      drainPendingPeers(listenFd);
      if (RemoteAuth::authGeneration() != conn.expectedAuthGen) {
        term->closeRequested = true;
        break;
      }
      if (term->shareEnabled && !RemoteShare::isAvailable()) {
        term->invalidateShare();
      }

      uint32_t now = uint32_t(millis());
      term->pumpFileRead(now);

      // Flush pending output to SSH channel
      size_t avail = term->peekOutput(txBuf, sizeof txBuf);
      if (avail > 0) {
        int wrote = ssh_channel_write(conn.channel, txBuf, uint32_t(avail));
        if (wrote > 0) {
          term->consumeOutput(size_t(wrote), now);
        } else if (wrote == SSH_ERROR) {
          break;
        }
      }

      if (term->checkSlowDrain(now)) break;
      if (uint32_t(now - conn.lastInputMs) >= IdleTimeoutMs) {
        term->writeLine(term->generation, "\r\nIdle timeout.");
        size_t rem = term->peekOutput(txBuf, sizeof txBuf);
        if (rem > 0) ssh_channel_write(conn.channel, txBuf, uint32_t(rem));
        break;
      }

      if (ssh_event_dopoll(event, 40) == SSH_ERROR) break;
    }

    // Flush any final output before closing
    if (!sStopReq.load() && ssh_is_connected(sess) && conn.channel &&
        !ssh_channel_is_closed(conn.channel)) {
      size_t rem = term->peekOutput(txBuf, sizeof txBuf);
      if (rem > 0) ssh_channel_write(conn.channel, txBuf, uint32_t(rem));
      ssh_channel_request_send_exit_status(conn.channel, 0);
      ssh_channel_send_eof(conn.channel);
      for (int i = 0; i < 10 && !ssh_channel_is_closed(conn.channel); ++i) {
        if (ssh_event_dopoll(event, 50) == SSH_ERROR) break;
      }
      ssh_channel_close(conn.channel);
    }
  } while (false);

  {
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.state = State::Closing;
    sSnap.activeUser = false;
  }

  if (term) {
    term->close();
#ifdef ARDUINO_ARCH_ESP32
    term->~SessionContext();
    free(term);
#else
    delete term;
#endif
    term = nullptr;
  }
  if (attached) ssh_event_remove_session(event, sess);
  if (event) ssh_event_free(event);
  if (conn.channel) ssh_channel_free(conn.channel);
  if (sess) {
    if (adopted && ssh_is_connected(sess)) ssh_disconnect(sess);
    ssh_free(sess);
  }
  if (!adopted) closeSock(clientFd);
  if (allowedKey) ssh_key_free(allowedKey);
  if (hostKey) ssh_key_free(hostKey);
  if (bind) ssh_bind_free(bind);
  lease.reset();
}

static void workerMain() {
  char ip[20]{};
  uint16_t port = 22;
  {
    std::lock_guard<std::mutex> lk(sLock);
    strlcpy(ip, sSnap.bindIp, sizeof ip);
    port = sSnap.port;
  }

  socket_t listenFd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (listenFd == SSH_INVALID_SOCKET) {
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.state = State::Off;
    sSnap.lastError = "Socket allocation failed";
    sWorkerAlive.store(false);
    return;
  }

  int yes = 1;
  setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&yes), sizeof yes);

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1 ||
      bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0 ||
      listen(listenFd, 1) != 0) {
    closeSock(listenFd);
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.state = State::Off;
    sSnap.lastError = "Bind or listen failed";
    sWorkerAlive.store(false);
    return;
  }

  // Query actual bound port (supports port=0 ephemeral assignment in loopback tests)
  socklen_t alen = sizeof addr;
  if (getsockname(listenFd, reinterpret_cast<sockaddr *>(&addr), &alen) == 0) {
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.port = ntohs(addr.sin_port);
  }
  setNonBlocking(listenFd);

  {
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.state = State::Listening;
    sSnap.lastError = nullptr;
  }

  while (!sStopReq.load()) {
    if (!RemoteAuth::hasHostKey() || !RemoteAuth::hasUserKey() || !Profiles::hasPin()) {
      break;
    }
    socket_t clientFd = accept(listenFd, nullptr, nullptr);
    if (clientFd == SSH_INVALID_SOCKET) {
      sleepMs(40);
      continue;
    }
    if (!checkResources(true)) {
      closeSock(clientFd);
      std::lock_guard<std::mutex> lk(sLock);
      sSnap.lastError = sErrBuf[0] ? sErrBuf : "Low memory: connection rejected";
      continue;
    }
    RemoteAuth::HostKey hk{};
    RemoteAuth::UserKey uk{};
    if (!RemoteAuth::readHostKey(hk) || !RemoteAuth::readUserKey(uk)) {
      closeSock(clientFd);
      break;
    }
    runOneClient(listenFd, clientFd, hk, uk);
    if (!sStopReq.load() && RemoteAuth::hasHostKey() && RemoteAuth::hasUserKey() && Profiles::hasPin()) {
      std::lock_guard<std::mutex> lk(sLock);
      sSnap.state = State::Listening;
      sSnap.activeUser = false;
    } else {
      break;
    }
  }

  closeSock(listenFd);
  {
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.state = State::Off;
    sSnap.entryMode = EntryMode::None;
    sSnap.activeUser = false;
  }
  sWorkerAlive.store(false);
}

#ifdef ARDUINO_ARCH_ESP32
static void espTaskEntry(void *) {
  workerMain();
  sTask = nullptr;
  vTaskDelete(nullptr);
}
#endif

#endif // ARDUINO_ARCH_ESP32 || CT_REAL_LIBSSH

static Result startInternal(EntryMode mode, const char *bindIp, uint16_t port, bool lockStatusOnly) {
  if (!Profiles::hasPin()) {
    return {Status::Denied, CT_TEXT(SshdNeedPin)};
  }
  if (RemoteAuth::damaged() || !RemoteAuth::hasHostKey() || !RemoteAuth::hasUserKey()) {
    return {Status::Denied, CT_TEXT(SshdNeedIdentity)};
  }
  if (!validIpv4(bindIp)) {
    return {Status::Denied, CT_TEXT(OfflineConnectWiFiFirst)};
  }
  if (!checkResources()) {
    return {Status::Busy, CT_TEXT(SshdLowMem)};
  }

  std::lock_guard<std::mutex> lk(sLock);
  if (sSnap.state == State::Listening || sSnap.state == State::Active ||
      sSnap.state == State::Handshake || sSnap.state == State::AwaitPTY) {
    if (sSnap.entryMode == mode) return {Status::Ok}; // Idempotent for same mode
    return {Status::Busy, CT_TEXT(SshdBusy)};          // Mutual exclusion LAN vs Loopback
  }
  if (sSnap.state == State::Starting || sSnap.state == State::Closing || sWorkerAlive.load()) {
    return {Status::Busy, CT_TEXT(SshdBusy)};
  }

  sStopReq.store(false);
  sKickUser.store(false);
  sLockStatusOnly.store(lockStatusOnly);
  sSnap.entryMode = mode;
  sSnap.lockStatusOnly = lockStatusOnly;
  strlcpy(sSnap.bindIp, bindIp, sizeof sSnap.bindIp);
  sSnap.port = port;
  sSnap.activeUser = false;
  sSnap.lastError = nullptr;
  sSnap.operationId = sNextOpId++;

#if defined(ARDUINO_ARCH_ESP32)
  sSnap.state = State::Starting;
  sWorkerAlive.store(true);
  BaseType_t ok = xTaskCreatePinnedToCore(espTaskEntry, "ct_sshd", 16 * 1024,
                                          nullptr, 1, &sTask, 0);
  if (ok != pdPASS) {
    sWorkerAlive.store(false);
    sSnap.state = State::Off;
    sSnap.entryMode = EntryMode::None;
    sSnap.lastError = "Task creation failed";
    return {Status::Busy, CT_TEXT(SshdLowMem)};
  }
  return {Status::Pending, nullptr, sSnap.operationId};
#elif defined(CT_REAL_LIBSSH)
  if (sThread.joinable()) sThread.join();
  sSnap.state = State::Starting;
  sWorkerAlive.store(true);
  sThread = std::thread(workerMain);
  return {Status::Pending, nullptr, sSnap.operationId};
#else
  // Deterministic offline simulation for L2 command/UI regression tests.
  sSnap.state = State::Listening;
  if (mode == EntryMode::Loopback && sSnap.port == 0) sSnap.port = 22220;
  return {Status::Ok, nullptr, sSnap.operationId};
#endif
}

Result startLan(const char *staIpv4, uint16_t port) {
  return startInternal(EntryMode::Lan, staIpv4, port, false);
}

Result startLoopback(bool lockStatusOnly) {
  return startInternal(EntryMode::Loopback, "127.0.0.1", 0, lockStatusOnly);
}

Result stop(const char *reason) {
  std::lock_guard<std::mutex> lk(sLock);
  if (sSnap.state == State::Off && !sWorkerAlive.load()) {
    if (reason) sSnap.lastError = reason;
    return {Status::Ok};
  }
  sStopReq.store(true);
  if (reason) sSnap.lastError = reason;
#if !defined(ARDUINO_ARCH_ESP32) && !defined(CT_REAL_LIBSSH)
  sSnap.state = State::Off;
  sSnap.entryMode = EntryMode::None;
  sSnap.activeUser = false;
  return {Status::Ok};
#else
  sSnap.state = State::Closing;
  return {Status::Pending, nullptr, sSnap.operationId};
#endif
}

void waitStopped() {
#if defined(CT_REAL_LIBSSH)
  if (sThread.joinable()) sThread.join();
#elif defined(ARDUINO_ARCH_ESP32)
  for (int i = 0; i < 60 && sWorkerAlive.load(); ++i) {
    vTaskDelay(pdMS_TO_TICKS(50));
  }
#endif
}

void poll() {
#if defined(CT_REAL_LIBSSH)
  if (!sWorkerAlive.load() && sThread.joinable()) {
    sThread.join();
  }
#endif
}

void onLockOrStandby(bool keepTunnelOnLock) {
  Snapshot cur = snapshot();
  if (cur.state == State::Off) return;
  if (cur.entryMode == EntryMode::Loopback && keepTunnelOnLock) {
    // Disconnect any active inner user immediately and restrict new sessions to status-only.
    sLockStatusOnly.store(true);
    sKickUser.store(true);
    std::lock_guard<std::mutex> lk(sLock);
    sSnap.lockStatusOnly = true;
    return;
  }
  stop("Locked");
}

void onUnlock() {
  // Never escalate an existing locked session; only new sessions after unlock may use share.
  sLockStatusOnly.store(false);
  std::lock_guard<std::mutex> lk(sLock);
  sSnap.lockStatusOnly = false;
}

void onWifiState(bool connected, const char *staIpv4) {
  Snapshot cur = snapshot();
  if (cur.state == State::Off || cur.entryMode != EntryMode::Lan) return;
  if (!connected || !staIpv4 || strcmp(cur.bindIp, staIpv4) != 0) {
    stop("Wi-Fi changed");
  }
}

void onAuthRevoked() {
  if (isRunning()) stop("Authorization revoked");
}

void onShareChanged() {
  // Active session checks RemoteShare::isAvailable() on each tick and invalidates automatically.
}

} // namespace CT::Sshd

#endif // CT_FEATURE_SSHD
