#pragma once
#include "src/services/TunnelAuth.h"
#include "src/services/TunnelProto.h"
#include "src/services/TunnelBridge.h"
#include "src/services/Tunnel.h"

static bool testV32(const std::string &name) {
  namespace TA = CT::TunnelAuth;
  namespace TP = CT::TunnelProto;
  namespace TB = CT::TunnelBridge;
  namespace T = CT::Tunnel;
  namespace RA = CT::RemoteAuth;

  static const char *kFp = "SHA256:0123456789abcdefghijklmnopqrstuvwxyzABCDEFG";
  static const char *kValidPubB64 =
      "AAAAC3NzaC1lZDI1NTE5AAAAIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";

  auto makeValidCfg = [&]() {
    TA::Config cfg{};
    strcpy(cfg.host, "gw.example.net");
    cfg.gatewayPort = 2200;
    cfg.remotePort = 6022;
    strcpy(cfg.proxyName, "ct-lab_1");
    strcpy(cfg.hostFinger, kFp);
    return cfg;
  };

  if (name == "tu") {
    run("tu");
    CHECK(page == TutorPage);
    return true;
  }

  if (name == "tunnel") {
#if CT_FEATURE_TUNNEL
    T::begin();
    auto r = execCommand("tunnel");
    CHECK(r.ok() && r.message && std::string(r.message).find("Off") != std::string::npos);
    r = execCommand("tunnel status");
    CHECK(r.ok() && r.message && std::string(r.message).find("Off") != std::string::npos);
    r = execCommand("tunnel badarg");
    CHECK(r.status == Status::Invalid);
    r = execCommand("tunnel start extra");
    CHECK(r.status == Status::Invalid);
    r = execCommand("tunnel start");
    CHECK(r.status == Status::Denied);
    r = execCommand("tunnel stop");
    CHECK(r.ok());
#else
    auto r = execCommand("tunnel");
    CHECK(r.status == Status::Denied);
#endif
    return true;
  }

  if (name == "v32.proto") {
    // 1. Field validation
    CHECK(TA::validHost("gw.example.net") && TA::validHost("192.168.1.10"));
    CHECK(!TA::validHost("http://gw.example.net") && !TA::validHost("user@gw") &&
          !TA::validHost("gw:22") && !TA::validHost(".bad") && !TA::validHost("a..b"));
    CHECK(TA::validProxyName("ct-lab_01") && !TA::validProxyName("-bad") &&
          !TA::validProxyName("a b") && !TA::validProxyName("a;rm"));
    CHECK(TA::validPorts(2200, 6022) && !TA::validPorts(2200, 2200) && !TA::validPorts(0, 6022));
    CHECK(TA::validFinger(kFp) && !TA::validFinger("SHA256:short"));

    // 2. Exec builder
    auto cfg = makeValidCfg();
    cfg.generation = 1;
    char execBuf[96]{};
    CHECK(TP::buildExecCommand(cfg, execBuf, sizeof execBuf));
    CHECK(!strcmp(execBuf, "tcp --proxy_name ct-lab_1 --remote_port 6022"));

    // 3. Fragmented valid receipt
    TP::ReceiptParser p{};
    const char *okReceipt =
        "frp (via SSH) (Ctrl+C to quit)\r\n\r\n"
        "User: ct\r\n"
        "Type: tcp\r\n"
        "ProxyName: ct-lab_1\r\n"
        "RemoteAddress: gw.example.net:6022\r\n";
    for (size_t i = 0; i < strlen(okReceipt); i += 7) {
      size_t chunk = std::min<size_t>(7, strlen(okReceipt) - i);
      p.feed(okReceipt + i, chunk, cfg);
    }
    CHECK(p.status == TP::ReceiptStatus::Ok && p.parsedPort == 6022);

    // 4. Substring port trap ("60220" vs "6022") and fake "success" text rejected
    p.reset();
    const char *badPort = "Type: tcp\nProxyName: ct-lab_1\nRemoteAddress: gw.example.net:60220\n";
    CHECK(p.feed(badPort, strlen(badPort), cfg) == TP::ReceiptStatus::Mismatch);

    p.reset();
    const char *fakeOk = "success! port 6022 ready\n";
    CHECK(p.feed(fakeOk, strlen(fakeOk), cfg) == TP::ReceiptStatus::Pending);
    CHECK(p.finishEof() == TP::ReceiptStatus::PrematureEof);

    // 5. Duplicate conflicting field rejected
    p.reset();
    const char *dup = "Type: tcp\nType: tcp\nProxyName: ct-lab_1\nRemoteAddress: :6022\n";
    CHECK(p.feed(dup, strlen(dup), cfg) == TP::ReceiptStatus::Mismatch);

    // 6. Port conflict & auth denied classified explicitly
    p.reset();
    const char *conflict = "start error: port already used\n";
    CHECK(p.feed(conflict, strlen(conflict), cfg) == TP::ReceiptStatus::PortConflict);

    p.reset();
    const char *denied = "authorization failed\n";
    CHECK(p.feed(denied, strlen(denied), cfg) == TP::ReceiptStatus::AuthDenied);

    // 7. Overflow (>2048 B total or >256 B line)
    p.reset();
    std::string longLine(300, 'a');
    CHECK(p.feed(longLine.data(), longLine.size(), cfg) == TP::ReceiptStatus::Overflow);
    return true;
  }

  if (name == "v32.bridge") {
    TB::BidirectionalPump pump{};
    pump.reset();

    // 1. 64 KiB chunked bidirectional transfer with short reads/writes & 1 KiB backpressure
    std::string srcA(65536, '\0'), srcB(65536, '\0');
    for (size_t i = 0; i < 65536; ++i) {
      srcA[i] = char((i * 31 + 7) & 0xff);
      srcB[i] = char((i * 17 + 3) & 0xff);
    }
    std::string dstA, dstB;
    size_t offA = 0, offB = 0;
    uint32_t now = 100;
    uint8_t tmp[TB::TurnMax];
    while (offA < srcA.size() || !pump.gwToLocal.empty() ||
           offB < srcB.size() || !pump.localToGw.empty()) {
      now += 10;
      if (offA < srcA.size()) {
        size_t chunk = std::min<size_t>(333, srcA.size() - offA);
        offA += pump.onGwRead(reinterpret_cast<const uint8_t *>(srcA.data() + offA), chunk, now);
      }
      if (offB < srcB.size()) {
        size_t chunk = std::min<size_t>(411, srcB.size() - offB);
        offB += pump.onLocalRead(reinterpret_cast<const uint8_t *>(srcB.data() + offB), chunk, now);
      }
      size_t nA = pump.nextToLocal(tmp, 197);
      if (nA) { dstA.append(reinterpret_cast<char *>(tmp), nA); pump.ackToLocal(nA, now); }
      size_t nB = pump.nextToGw(tmp, 251);
      if (nB) { dstB.append(reinterpret_cast<char *>(tmp), nB); pump.ackToGw(nB, now); }
      CHECK(pump.tick(now));
    }
    CHECK(dstA == srcA && dstB == srcB);
    CHECK(pump.bytesGwToLocal == 65536 && pump.bytesLocalToGw == 65536);

    // 2. Half-close drain 3 s limit
    pump.reset();
    pump.markGwEof(1000);
    CHECK(pump.shouldCloseLocalWrite());
    pump.localWriteClosed = true;
    CHECK(pump.tick(3999));
    CHECK(!pump.tick(4000));

    // 3. Stall timeout 15 s when buffer stays full with zero progress
    pump.reset();
    uint8_t sample[64]{1, 2, 3};
    CHECK(pump.onGwRead(sample, sizeof sample, 5000) == sizeof sample);
    CHECK(pump.tick(19999));
    CHECK(!pump.tick(20000) && pump.stalled);
    return true;
  }

  if (name == "v32.lifecycle") {
    // 1. Pure BackoffTracker: 2,4,8,16,32,60s + <=20% jitter cap 60s, 10 -> 300s, 120s reset, wrap-around
    T::BackoffTracker bt{};
    const uint32_t expectedBase[] = {2000, 4000, 8000, 16000, 32000, 60000, 60000, 60000, 60000, 300000};
    uint32_t now = 0xFFFFFF00u; // Near uint32_t wrap-around!
    for (int i = 0; i < 10; ++i) {
      uint32_t d0 = bt.onTransientFailure(now, 0);
      CHECK(d0 == expectedBase[i]);
      CHECK(!bt.retryDue(now + d0 - 1));
      CHECK(bt.retryDue(now + d0));
      now += d0 + 100;
    }
    // Jitter check: 20% on 2s = 2400, 20% on 60s capped at 60000
    bt.reset();
    CHECK(bt.onTransientFailure(1000, 20) == 2400);
    bt.failures = 5;
    CHECK(bt.onTransientFailure(1000, 20) == 60000);
    // Stable online 120 s resets failure counter
    bt.onOnline(5000);
    bt.tickOnline(5000 + 119999);
    CHECK(bt.failures > 0);
    bt.tickOnline(5000 + 120000);
    CHECK(bt.failures == 0);

    // 2. TunnelAuth NVS persistence, backup exclusion, factoryReset wipe, NVS failure -> Unsaved
    sdSetupHome();
    TA::clearAll();
    TA::begin();
    RA::clearAll();
    RA::begin();
    CHECK(Profiles::savePin("4821"));
    CHECK(RA::generateHostKey());
    CHECK(RA::saveUserKey(kValidPubB64, kFp));
    CHECK(TA::generateClientKey());
    auto cfg = makeValidCfg();
    cfg.keepOnLock = 1;
    cfg.autoConnect = 1;
    CHECK(TA::saveConfig(cfg));
    CHECK(TA::hasConfig() && TA::hasClientKey());

    // Backup save/load must NOT clobber or resurrect cttunnel
    CHECK(CT::Backup::save("cyberterm/backups/v32test.ctbak", CT_VERSION, 0, "passphrase123") == CT::Backup::Status::Ok);
    CHECK(TA::disableAutoConnect());
    CHECK(CT::Backup::load("cyberterm/backups/v32test.ctbak", "passphrase123") == CT::Backup::Status::Ok);
    TA::begin();
    TA::Config reloaded{};
    CHECK(TA::readConfig(reloaded) && reloaded.autoConnect == 0);

#if CT_FEATURE_TUNNEL
    // 3. Stale generation drop, permanent error -> Blocked, stop with NVS fail -> Unsaved
    reloaded.autoConnect = 1;
    CHECK(TA::saveConfig(reloaded));
    T::begin();
    CT::Sshd::begin();
    CHECK(T::start(true, "LabWiFi", false, 1000).ok());
    uint32_t gen1 = T::currentGeneration();
    CHECK(T::isOnline());

    // Transient drop -> Backoff
    CHECK(T::simDeliverEvent(gen1, T::ErrorKind::Transient, "net", 2000, 0));
    CHECK(T::snapshot().state == T::State::Backoff);

    // Stop while autoConnect=1 and NVS write fails -> stops runtime AND returns Unsaved!
    TA::simSetFailWrite(true);
    auto stopRes = T::stop(true);
    TA::simSetFailWrite(false);
    CHECK(stopRes.status == Status::Unsaved && !T::isRunning());

    // Late callback from old generation MUST be ignored (no resurrection!)
    CHECK(!T::simMarkOnline(gen1, 3000));
    CHECK(!T::isRunning());

    // Permanent error -> Blocked (no retry)
    CHECK(T::start(true, "LabWiFi", false, 4000).ok());
    uint32_t gen2 = T::currentGeneration();
    CHECK(T::simDeliverEvent(gen2, T::ErrorKind::HostKeyMismatch, "fp changed", 4500, 0));
    CHECK(T::snapshot().state == T::State::Blocked);

    // Lock screen with keepOnLock=1 keeps Tunnel online & switches loopback SSHD to lockStatusOnly
    T::stop(false);
    CHECK(T::start(true, "LabWiFi", false, 5000).ok());
    T::onLockOrStandby();
    CHECK(T::isOnline() && CT::Sshd::snapshot().lockStatusOnly);
    T::onUnlock();
    CHECK(!CT::Sshd::snapshot().lockStatusOnly);
    T::stop(false);
#endif

    // Factory reset clears cttunnel completely
    CHECK(Profiles::factoryReset());
    TA::begin();
    CHECK(!TA::hasConfig() && !TA::hasClientKey());
    return true;
  }

  if (name == "v32.policy") {
    // 1. Prefix compatibility: :tu -> tutor, :tun -> tunnel, Shell rejects tu & tun
    const CT::CommandSpec *spec = nullptr;
    CHECK(CT::commands.resolve({"tu", "", CT::Origin::Vi}, spec).ok() && !strcmp(spec->name, "tutor"));
    CHECK(!CT::commands.resolve({"tu", "", CT::Origin::Shell}, spec).ok());
    CHECK(CT::commands.resolve({"tun", "", CT::Origin::Vi}, spec).ok() && !strcmp(spec->name, "tunnel"));
    CHECK(!CT::commands.resolve({"tun", "", CT::Origin::Shell}, spec).ok());
    CHECK(!CT::commands.resolve({"tunnel", "", CT::Origin::Remote}, spec).ok());

    // 2. Script preflight rejects tunnel
    sdSetupHome();
    CT::Storage::simPut("cyberterm/badtun.ct", "sound on\ntunnel start\n");
    CT::Script::Plan plan{};
    CT::Context sctx{false, false, false, true, nullptr};
    auto sres = CT::Script::check("cyberterm/badtun.ct", sctx, true, 512 * 1024, plan);
    CHECK((sres.status == Status::Invalid || sres.status == Status::Denied) && !plan.valid);

#if CT_FEATURE_TUNNEL
    // 3. Mutual exclusion LAN vs Tunnel + sshd stop cascade
    RA::clearAll(); RA::begin();
    TA::clearAll(); TA::begin();
    CT::Sshd::begin();
    T::begin();
    CHECK(Profiles::savePin("4821"));
    CHECK(RA::generateHostKey());
    CHECK(RA::saveUserKey(kValidPubB64, kFp));
    CHECK(TA::generateClientKey());
    auto cfg = makeValidCfg();
    CHECK(TA::saveConfig(cfg));
    onlineWifi();

    // Start LAN -> tunnel start returns Busy
    CHECK(CT::Sshd::startLan("192.168.1.50", 22).ok());
    CHECK(execCommand("tunnel start").status == Status::Busy);
    CHECK(CT::Sshd::stop().ok());

    // Start Tunnel -> sshd start returns Busy; sshd stop cascades to TunnelStop confirm
    CHECK(T::start(true, "LabWiFi", false, 1000).ok());
    CHECK(execCommand("sshd start").status == Status::Busy);
    auto sr = execCommand("sshd stop");
    CHECK(sr.status == Status::Confirm && page == RemoteConfirmPage &&
          remoteConfirm == RemoteConfirmKind::TunnelStop);
    key(0, 0, 'y');
    CHECK(!T::isRunning() && !CT::Sshd::isRunning());
#endif
    return true;
  }

  return false;
}
