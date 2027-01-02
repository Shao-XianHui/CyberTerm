#pragma once
#include "src/services/RemoteSession.h"
#include "src/services/RemoteShare.h"
#include "src/services/RemoteAuth.h"
#include "src/services/RemoteShell.h"
#include "src/services/Sshd.h"

static bool testV31(const std::string &name) {
  namespace S = CT::Storage;
  namespace RT = CT::RemoteTerm;
  namespace RS = CT::RemoteShare;
  namespace RA = CT::RemoteAuth;
  namespace RSH = CT::RemoteShell;

  // Canonical valid Ed25519 public key (32 zero bytes payload for deterministic test)
  static const char *kValidPubB64 =
      "AAAAC3NzaC1lZDI1NTE5AAAAIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
  static const char *kValidPubLine =
      "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA owner@lab\n";

  if (name == "ss") {
    onlineWifi();
    saveAccount("prod");
    run("ss prod", Status::Pending);
    CHECK(page == Connecting);
    return true;
  }

  if (name == "sshd") {
#if CT_FEATURE_SSHD
    CT::Sshd::begin();
    auto r = execCommand("sshd");
    CHECK(r.ok() && r.message && std::string(r.message).find("Off") != std::string::npos);
    r = execCommand("sshd status");
    CHECK(r.ok() && r.message && std::string(r.message).find("Off") != std::string::npos);
    r = execCommand("sshd invalid");
    CHECK(r.status == Status::Invalid);
    r = execCommand("sshd start extra");
    CHECK(r.status == Status::Invalid);
    // Start denied without PIN
    r = execCommand("sshd start");
    CHECK(r.status == Status::Denied);
    // Stop when already Off is idempotent Ok
    r = execCommand("sshd stop");
    CHECK(r.ok());
#else
    auto r = execCommand("sshd");
    CHECK(r.status == Status::Denied);
#endif
    return true;
  }

  if (name == "v31.stream") {
    RT::SessionContext ctx{};
    ctx.start(1, 10, false, 0, 0);
    CHECK(ctx.cols == 80 && ctx.rows == 24);

    std::vector<std::string> cmds;
    auto cb = [](RT::SessionContext &, const char *line, void *u) {
      static_cast<std::vector<std::string> *>(u)->emplace_back(line);
    };

    // 1. Fragmented "pwd" + split CRLF across packets
    CHECK(ctx.feedInput(reinterpret_cast<const uint8_t *>("p"), 1, 100, cb, &cmds));
    CHECK(ctx.feedInput(reinterpret_cast<const uint8_t *>("wd\r"), 3, 101, cb, &cmds));
    CHECK(cmds.size() == 1 && cmds[0] == "pwd");
    // Trailing LF of CRLF must merge (not submit empty line)
    ctx.feedInput(reinterpret_cast<const uint8_t *>("\n"), 1, 102, cb, &cmds);
    CHECK(cmds.size() == 1);

    // 2. UTF-8 multi-byte Chinese character split across packets + backspace
    // "中" = E4 B8 AD
    const uint8_t zh1[] = {'a', 0xE4, 0xB8};
    const uint8_t zh2[] = {0xAD, 'b', 0x7F, '\r'}; // "a中b" + backspace -> "a中"
    ctx.feedInput(zh1, sizeof zh1, 110, cb, &cmds);
    ctx.feedInput(zh2, sizeof zh2, 111, cb, &cmds);
    CHECK(cmds.size() == 2 && cmds[1] == std::string("a\xE4\xB8\xAD"));

    // 3. Invalid UTF-8 bytes ignored cleanly
    const uint8_t badUtf8[] = {0xFF, 0xFE, 'o', 'k', '\n'};
    ctx.feedInput(badUtf8, sizeof badUtf8, 120, cb, &cmds);
    CHECK(cmds.size() == 3 && cmds[2] == "ok");

    // 4. 400 B accepted vs 401 B rejected without executing truncated prefix
    std::string exact400(400, 'x');
    exact400.push_back('\n');
    ctx.feedInput(reinterpret_cast<const uint8_t *>(exact400.data()), exact400.size(), 130, cb, &cmds);
    CHECK(cmds.size() == 4 && cmds[3].size() == 400);

    std::string over401(401, 'y');
    over401.push_back('\n');
    ctx.feedInput(reinterpret_cast<const uint8_t *>(over401.data()), over401.size(), 131, cb, &cmds);
    CHECK(cmds.size() == 4); // Must NOT execute truncated prefix!

    // 5. Window resize: 80x24 -> 160x50 -> 0x0 (ignored) -> 9999x9999 (clamped 240x100)
    ctx.resize(160, 50);
    CHECK(ctx.cols == 160 && ctx.rows == 50);
    ctx.resize(0, 0);
    CHECK(ctx.cols == 160 && ctx.rows == 50);
    ctx.resize(9999, 9999);
    CHECK(ctx.cols == 240 && ctx.rows == 100);
    ctx.resize(5, 2);
    CHECK(ctx.cols == 20 && ctx.rows == 5);
    // Local terminal dimensions untouched
    CHECK(Terminal::cols == 50 && Terminal::rows == 18);

    // 6. Unknown CSI (F12 = ESC [ 2 4 ~) and OSC consumed cleanly without valid input
    const uint8_t f12[] = "\x1b[24~";
    CHECK(!ctx.feedInput(f12, 5, 140, cb, &cmds));
    CHECK(ctx.lineLen == 0);
    const uint8_t osc[] = "\x1b]0;title\x07";
    CHECK(!ctx.feedInput(osc, sizeof(osc) - 1, 141, cb, &cmds));
    CHECK(ctx.lineLen == 0);

    // 7. Ctrl+C clears line; Ctrl+D on non-empty ignored, on empty closes
    ctx.feedInput(reinterpret_cast<const uint8_t *>("abc\x04"), 4, 150, cb, &cmds);
    CHECK(!ctx.closeRequested && ctx.lineLen == 3);
    ctx.feedInput(reinterpret_cast<const uint8_t *>("\x03"), 1, 151, cb, &cmds);
    CHECK(ctx.lineLen == 0 && !ctx.closeRequested);
    ctx.feedInput(reinterpret_cast<const uint8_t *>("\x04"), 1, 152, cb, &cmds);
    CHECK(ctx.closeRequested);

    // 8. Stale generation output dropped
    uint32_t oldGen = ctx.generation;
    ctx.close();
    ctx.start(2, oldGen + 5, false, 0, 0);
    CHECK(ctx.writeStr(oldGen, "stale") == 0);
    CHECK(ctx.outputPending() == 0);

    // 9. Sanitize untrusted text (ESC/OSC/C0/C1 filtered, LF -> CRLF)
    char clean[128]{};
    const char *evil = "hi\x1b]52;c;AAAA\x07\xC2\x9B" "31m\nnext";
    size_t clen = RT::sanitizeText(evil, strlen(evil), clean, sizeof clean);
    std::string s(clean, clen);
    CHECK(s.find('\x1b') == std::string::npos);
    CHECK(s.find("\xC2\x9B") == std::string::npos);
    CHECK(s.find("\r\nnext") != std::string::npos);
    return true;
  }

  if (name == "v31.auth") {
    sdSetupHome();
    RA::clearAll();
    RA::begin();
    CHECK(RA::ready() && !RA::damaged() && !RA::hasHostKey() && !RA::hasUserKey());

    // 1. Pubkey parser: valid key
    RA::UserKeyPreview prev{};
    CHECK(RA::parseOwnerPubKey(kValidPubLine, strlen(kValidPubLine), prev));
    CHECK(prev.valid && !strcmp(prev.algo, "ssh-ed25519") && !strcmp(prev.pubB64, kValidPubB64));
    CHECK(!strncmp(prev.finger, "SHA256:", 7) && strlen(prev.finger) == 50);

    // 2. Pubkey parser rejects private key, options, multi-line, wrong algo, >1 KiB
    const char *priv = "-----BEGIN OPENSSH PRIVATE KEY-----\nabc\n";
    CHECK(!RA::parseOwnerPubKey(priv, strlen(priv), prev));
    const char *withOpt = "command=\"ls\" ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n";
    CHECK(!RA::parseOwnerPubKey(withOpt, strlen(withOpt), prev));
    std::string multi = std::string(kValidPubLine) + kValidPubLine;
    CHECK(!RA::parseOwnerPubKey(multi.c_str(), multi.size(), prev));
    const char *rsa = "ssh-rsa AAAAB3NzaC1yc2EAAAADAQABAAABAQC0\n";
    CHECK(!RA::parseOwnerPubKey(rsa, strlen(rsa), prev));
    std::string big(1025, 'a');
    CHECK(!RA::parseOwnerPubKey(big.c_str(), big.size(), prev));

    // 3. Preview & commit from /mnt/sd/ct-owner.pub
    S::simPut("ct-owner.pub", kValidPubLine);
    CHECK(RA::previewUserKeyFromSd(prev) == S::Error::Ok && prev.valid);
    // Tamper file before commit -> must fail!
    S::simPut("ct-owner.pub", "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB\n");
    CHECK(!RA::commitUserKey(prev));
    CHECK(!RA::hasUserKey());
    // Restore original and commit
    S::simPut("ct-owner.pub", kValidPubLine);
    CHECK(RA::commitUserKey(prev));
    CHECK(RA::hasUserKey());
    uint32_t gen1 = RA::authGeneration();
    CHECK(RA::verifyUserKey("ct", kValidPubB64, gen1));
    CHECK(!RA::verifyUserKey("root", kValidPubB64, gen1));
    CHECK(!RA::verifyUserKey("ct", kValidPubB64, gen1 + 1));

    // 4. Host key save & read
    CHECK(RA::generateHostKey());
    CHECK(RA::hasHostKey());
    char hfp[56]{};
    CHECK(RA::hostKeyFingerprint(hfp, sizeof hfp) && !strncmp(hfp, "SHA256:", 7));

    // 5. Normal backup save/load does NOT export or clobber ctsshd
    CHECK(Profiles::savePin("4821"));
    CHECK(CT::Backup::save("cyberterm/backups/v31test.ctbak", CT_VERSION, 0, "passphrase123") == CT::Backup::Status::Ok);
    CHECK(RA::revokeUserKey());
    CHECK(!RA::hasUserKey() && RA::authGeneration() != gen1);
    CHECK(CT::Backup::load("cyberterm/backups/v31test.ctbak", "passphrase123") == CT::Backup::Status::Ok);
    RA::begin();
    // Revoked user key must NOT be resurrected by backup restore!
    CHECK(!RA::hasUserKey());
    // Host key still intact until factory reset
    CHECK(RA::hasHostKey());

    // 6. Factory reset clears ctsshd completely
    CHECK(Profiles::factoryReset());
    RA::begin();
    CHECK(!RA::hasHostKey() && !RA::hasUserKey());

    // 7. /mnt/usb VFS (cd, ls, cat, cp -> /mnt/sd) and editable import path UI
    CT::UsbExchange::simReset();
    CT::UsbExchange::simPut("ct-owner.pub", kValidPubLine);
    run("shell");
    CHECK(execShellLine("cd /mnt/usb").ok() && !strcmp(execShellLine("pwd").message, "/mnt/usb"));
    CHECK(execShellLine("ls").ok());
    CHECK(execShellLine("cat /mnt/usb/ct-owner.pub").ok());
    CHECK(execShellLine("cp /mnt/usb/ct-owner.pub /mnt/sd/copied.pub").ok());
    CHECK(S::sim().files.count("copied.pub") && S::sim().files["copied.pub"] == kValidPubLine);
    // File -> SD root directory (/mnt/sd and /mnt/sd/)
    S::sim().files.erase("ct-owner.pub");
    CHECK(execShellLine("cp /mnt/usb/ct-owner.pub /mnt/sd").ok());
    CHECK(S::sim().files.count("ct-owner.pub") && S::sim().files["ct-owner.pub"] == kValidPubLine);
    // Recursive folder copy (cp -r): USB->SD and SD->SD, plus rejecting folder copy without -r and self-copy
    CT::UsbExchange::simMkdir("bundle");
    CT::UsbExchange::simPut("bundle/a.txt", "alpha");
    CHECK(!execShellLine("cp /mnt/usb/bundle /mnt/sd").ok()); // requires -r
    CHECK(execShellLine("cp -r /mnt/usb/bundle /mnt/sd").ok());
    CHECK(S::sim().files.count("bundle/a.txt") && S::sim().files["bundle/a.txt"] == "alpha");
    S::simMkdir("dest");
    CHECK(execShellLine("cp -r /mnt/sd/bundle /mnt/sd/dest").ok());
    CHECK(S::sim().files.count("dest/bundle/a.txt") && S::sim().files["dest/bundle/a.txt"] == "alpha");
    CHECK(!execShellLine("cp -r /mnt/sd/dest /mnt/sd/dest/sub").ok()); // self-descendant blocked
    // While Host owns MSC, /mnt/usb access must fail safely
    CT::UsbExchange::sim().hostOwned = true;
    CHECK(!execShellLine("ls /mnt/usb").ok());
    CT::UsbExchange::sim().hostOwned = false;
    CHECK(execShellLine("exit").ok());

    // Preview & commit from custom SD path and directly from /mnt/usb/ct-owner.pub
    CHECK(RA::previewUserKeyFromPath("/mnt/sd/copied.pub", prev) == S::Error::Ok && prev.valid && !prev.fromUsb);
    CHECK(RA::previewUserKeyFromPath("/mnt/usb/ct-owner.pub", prev) == S::Error::Ok && prev.valid && prev.fromUsb);
    // UI flow: RemoteIdentityPage -> RemoteImportPathPage (default /mnt/sd/ct-owner.pub -> edit to /mnt/usb/ct-owner.pub) -> Confirm -> y
    page = RemoteIdentityPage;
    remoteIdOpt = 1;
    key(40, 0, 0); // Enter
    CHECK(page == RemoteImportPathPage && !strcmp(remotePathField.text, "/mnt/sd/ct-owner.pub"));
    remotePathField.set("/mnt/usb/ct-owner.pub");
    key(40, 0, 0); // Enter -> preview -> RemoteConfirmPage
    CHECK(page == RemoteConfirmPage && remoteConfirm == RemoteConfirmKind::UserKey);
    key(0, 0, 'y');
    CHECK(page == RemoteIdentityPage && RA::hasUserKey());
    return true;
  }

  if (name == "v31.share") {
    sdSetupHome();
    RS::disable();
    // Share must NOT auto-create cyberterm/share
    CHECK(RS::enable() == S::Error::NotFound);
    CHECK(!RS::isEnabled());

    S::simMkdir("cyberterm/share");
    S::simMkdir("cyberterm/share/docs");
    S::simPut("cyberterm/share/hello.txt", "Hello V3.1\nSecond line");
    S::simPut("cyberterm/share/docs/readme.txt", "Nested text");
    S::simPut("cyberterm/share/.hidden", "secret");
    S::simPut("cyberterm/.history", "local history");
    CHECK(RS::enable() == S::Error::Ok && RS::isAvailable());

    char virt[S::MaxPath]{}, sdRel[S::MaxPath]{};
    bool isDir = false;
    // Valid paths
    CHECK(RS::resolve("/", "~", virt, sizeof virt, sdRel, sizeof sdRel, isDir) == S::Error::Ok);
    CHECK(!strcmp(virt, "/") && !strcmp(sdRel, "cyberterm/share") && isDir);
    CHECK(RS::resolve("/", "docs/readme.txt", virt, sizeof virt, sdRel, sizeof sdRel, isDir) == S::Error::Ok);
    CHECK(!strcmp(virt, "/docs/readme.txt") && !strcmp(sdRel, "cyberterm/share/docs/readme.txt") && !isDir);

    // Attack / traversal / FAT alias / case-mismatch paths MUST be rejected
    const char *badPaths[] = {
      "..", "/..", "../.history", "docs/../../.history",
      "a\\b", "C:file", ".hidden", "hello.txt.", "hello.txt ",
      "HELLO~1.TXT", "CON", "NUL.txt", "COM1", "HELLO.TXT", "/connections"
    };
    for (const char *bp : badPaths) {
      CHECK(RS::resolve("/", bp, virt, sizeof virt, sdRel, sizeof sdRel, isDir) != S::Error::Ok);
    }

    // Listing filters hidden entries
    S::Entry entries[S::MaxEntries];
    size_t cnt = 0;
    bool trunc = false;
    CHECK(RS::listDir("cyberterm/share", entries, S::MaxEntries, cnt, trunc) == S::Error::Ok);
    for (size_t i = 0; i < cnt; ++i) CHECK(entries[i].name[0] != '.');

    // Card swap immediately invalidates share
    S::sim().serial = 99;
    ++S::generation;
    CHECK(!RS::isAvailable() && !RS::isEnabled());
    return true;
  }

  if (name == "v31.policy") {
    sdSetupHome();
    S::simMkdir("cyberterm/share");
    S::simPut("cyberterm/share/note.txt", "share-body");
    RS::disable();

    // 1. Full command table traversal under Origin::Remote
    const std::set<std::string> allowedAll = {
      "help", "exit", "info", "uname", "uptime", "free", "df", "pwd", "cd", "ls", "cat"
    };
    for (size_t i = 0; i < CT::commands.count; ++i) {
      const auto &spec = CT::commands.entries[i];
      const CT::CommandSpec *found = nullptr;
      auto res = CT::commands.resolve({spec.name, "", CT::Origin::Remote}, found);
      bool expectOk = allowedAll.count(spec.name) > 0;
      CHECK(res.ok() == expectOk);
    }
    // Aliases (h, ?, i, in, ll, cls, connect, ss) must NOT resolve in Origin::Remote
    for (const char *alias : {"h", "?", "i", "in", "ll", "cls", "connect", "ss", "q"}) {
      const CT::CommandSpec *found = nullptr;
      CHECK(!CT::commands.resolve({alias, "", CT::Origin::Remote}, found).ok());
    }

    // 2. RemoteShell execution & dynamic help & no info leakage
    RT::SessionContext rctx{};
    rctx.start(1, 1, false, 0, 0);
    auto runRemote = [&](const char *cmd) {
      uint8_t drain[RT::OutputQueueCap]{};
      rctx.consumeOutput(rctx.outputPending(), 1);
      RSH::execute(rctx, cmd, nullptr);
      rctx.pumpFileRead(2);
      size_t n = rctx.peekOutput(drain, sizeof drain);
      rctx.consumeOutput(n, 3);
      return std::string(reinterpret_cast<char *>(drain), n);
    };
    std::string hOff = runRemote("help");
    CHECK(hOff.find("info") != std::string::npos && hOff.find("cat") == std::string::npos);
    CHECK(runRemote("ls").find("Unavailable") != std::string::npos);
    CHECK(runRemote("info > x").find("Denied") != std::string::npos);
    CHECK(runRemote("ps").find("Denied") != std::string::npos);
    CHECK(runRemote("sshd status").find("Denied") != std::string::npos);
    std::string infoOut = runRemote("info");
    CHECK(infoOut.find(CT_SOFTWARE_VERSION) != std::string::npos);
    CHECK(infoOut.find("MAC") == std::string::npos && infoOut.find("Wi-Fi") == std::string::npos);

    // Enable share and verify file commands appear and work
    CHECK(RS::enable() == S::Error::Ok);
    rctx.start(2, 2, true, RS::state().mountGen, RS::state().cardSerial);
    CHECK(runRemote("help").find("cat") != std::string::npos);
    CHECK(runRemote("pwd").find("/") != std::string::npos);
    CHECK(runRemote("ls").find("note.txt") != std::string::npos);
    CHECK(runRemote("cat note.txt").find("share-body") != std::string::npos);
    CHECK(runRemote("cat ../.history").find("Error") != std::string::npos);
    runRemote("exit");
    CHECK(rctx.closeRequested);

    // 3. Vi ':ss' compatibility alias vs Shell 'ss' rejection & 'ssh sshd' preserved
    {
      const CT::CommandSpec *spec = nullptr;
      CHECK(CT::commands.resolve({"ss", "lab", CT::Origin::Vi}, spec).ok() && !strcmp(spec->name, "ssh"));
      CHECK(!CT::commands.resolve({"ss", "lab", CT::Origin::Shell}, spec).ok());
    }

    // 4. Script preflight must reject sshd
    S::simPut("cyberterm/bad.ct", "sound on\nsshd start\n");
    CT::Script::Plan plan{};
    CT::Context sctx{false, false, false, true, nullptr};
    auto sres = CT::Script::check("cyberterm/bad.ct", sctx, true, 512 * 1024, plan);
    CHECK((sres.status == Status::Invalid || sres.status == Status::Denied) && !plan.valid);

#if CT_FEATURE_SSHD
    // 5. SSHD lifecycle + PIN + Identity + Wi-Fi + Lock/Standby stop + PC API deny
    RA::clearAll();
    RA::begin();
    CT::Sshd::begin();
    CHECK(Profiles::savePin("4821"));
    CHECK(RA::generateHostKey());
    CHECK(RA::saveUserKey(kValidPubB64, "SHA256:0000000000000000000000000000000000000000000"));
    onlineWifi();
    // Request start -> opens RemoteConfirmPage
    auto sr = execCommand("sshd start");
    CHECK(sr.status == Status::Confirm && page == RemoteConfirmPage);
    // Confirm with 'y' -> Listening
    key(0, 0, 'y');
    CHECK(CT::Sshd::isRunning());
    // Lock screen immediately stops SSHD
    run("lock");
    CHECK(page == PinUnlock && !CT::Sshd::isRunning());
#endif
    return true;
  }

  return false;
}
