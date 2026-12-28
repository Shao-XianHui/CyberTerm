#include "SerialKeys.h"

static std::string drainPc(size_t chunk = 128) {
  std::string out;
  char buf[256];
  while (true) {
    size_t n = readPcFeedback(buf, chunk < sizeof buf ? chunk : sizeof buf);
    if (!n) break;
    out.append(buf, n);
  }
  return out;
}

static void feedPc(SerialKeys &sk, const char *bytes, uint32_t stepMs = 1) {
  for (const char *p = bytes; *p; ++p) {
    fakeTime += stepMs;
    sk.feed(uint8_t(*p), fakeTime, Launcher::key);
  }
}

static bool testV15(const std::string &name) {
  CT::Storage::simReset();
  pcFeedback.clear();

  if (name == "sd") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("notes/keys.txt", "hello");
    run("sd");
    // Root contains auto-created cyberterm/ and notes/
    CHECK(page == SdBrowser && sdCount == 2 && sdEntries[0].isDir &&
          !strcmp(sdEntries[0].name, "cyberterm") && !strcmp(sdEntries[1].name, "notes"));
    U8G2 screen;
    draw(&screen);
    CHECK(screen.text.find("notes/") != std::string::npos);
    // :sd ~ opens /cyberterm/ directly
    run("sd ~");
    CHECK(page == SdBrowser && !strcmp(sdDir, "cyberterm"));
  } else if (name == "sd.nocard") {
    CT::Storage::sim().inserted = false;
    run("sd", Status::Failed);
    CHECK(page == Home && strstr(hint, "No SD card"));
    // SSH still works without an SD card.
    onlineWifi();
    saveAccount("lab");
    run("ssh lab", Status::Pending);
    CHECK(page == Connecting);
  } else if (name == "sd.autohome") {
    // Blank formatted SD card auto-initializes /cyberterm/ on first mount.
    CT::Storage::sim().inserted = true;
    CT::Storage::sim().hasHome = false;
    run("sd");
    CHECK(page == SdBrowser && sdCount == 1 && sdEntries[0].isDir &&
          !strcmp(sdEntries[0].name, "cyberterm"));
  } else if (name == "sd.ioerror") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("notes/keys.txt", "line1\nline2\n");
    run("sd");
    CHECK(page == SdBrowser);
    // Simulate card pulled before opening folder.
    CT::Storage::sim().inserted = false;
    key(40, 0, 0); // Enter on cyberterm/
    CHECK(page == Home && strstr(hint, "Card changed"));
    key(20, 0, 'q'); // Exit browser
    CHECK(page == Home);
    // Re-insert card and retry.
    CT::Storage::sim().inserted = true;
    run("sd");
    CHECK(page == SdBrowser && sdCount == 2);
  } else if (name == "sd.browse") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("cyberterm/ctrc", "sound off\n");
    CT::Storage::simPut("cyberterm/notes/keys.txt", "Keybinds:\nj/k move\n");
    CT::Storage::simPut("cyberterm/scripts/work.ct", "sound off\nssh lab\n");
    // Open from Settings while an SSH session is active to verify isolation & return.
    onlineWifi();
    saveAccount("lab");
    run("ssh lab", Status::Pending);
    Remote::current = Remote::CheckKey;
    poll();
    Remote::current = Remote::Online;
    poll();
    CHECK(page == Shell && remote != nullptr);
    key(69, 0, 0); // F12 -> Settings
    CHECK(page == Settings && resume == Shell);
    run("sd ~");
    CHECK(page == SdBrowser && sdReturn == Settings && !strcmp(sdDir, "cyberterm"));
    // Dirs sorted first: notes/, scripts/, then ctrc.
    CHECK(sdCount == 3 && !strcmp(sdEntries[0].name, "notes") &&
          !strcmp(sdEntries[1].name, "scripts") && !strcmp(sdEntries[2].name, "ctrc"));
    key(13, 0, 'j'); // select scripts/ (row 1)
    CHECK(sdRow == 1);
    key(40, 0, 0); // Enter scripts/
    CHECK(page == SdBrowser && !strcmp(sdDir, "cyberterm/scripts") && sdCount == 1);
    key(40, 0, 0); // Enter work.ct -> opens viewer, NEVER executes script!
    CHECK(page == SdViewer && !strcmp(viewPath, "cyberterm/scripts/work.ct") && !Sound::isEnabled());
    key(20, 0, 'q'); // back to SdBrowser
    CHECK(page == SdBrowser && !strcmp(sdDir, "cyberterm/scripts") && sdRow == 0);
    key(11, 0, 'h'); // up to cyberterm/, restores row 1!
    CHECK(page == SdBrowser && !strcmp(sdDir, "cyberterm") && sdRow == 1);
    key(20, 0, 'q'); // close browser -> back to Settings
    CHECK(page == Settings && remote != nullptr);
    key(41, 0, 0); // Esc -> back to Shell
    CHECK(page == Shell && remote != nullptr && !remote->pending());
  } else if (name == "mkdir") {
    CT::Storage::sim().inserted = true;
    run("mkdir", Status::Invalid);
    run("sd");
    run("mkdir /mnt/sd/missing/child", Status::Failed);
    run("mkdir /mnt/sd/logs");
    run("mkdir ~/notes");run("mkdir ~/notes/sub");
    run("mkdir /mnt/sd/logs", Status::Failed); // already exists
    run("cd /mnt/sd/logs");
    CHECK(page == SdBrowser && !strcmp(sdDir, "logs") && sdCount == 0);
    // Relative mkdir inside SdBrowser creates under current dir and refreshes list!
    run("mkdir daily");
    CHECK(page == SdBrowser && sdCount == 1 && sdEntries[0].isDir &&
          !strcmp(sdEntries[0].name, "daily"));
  } else if (name == "touch") {
    CT::Storage::sim().inserted = true;
    run("touch", Status::Invalid);
    run("touch missing/child", Status::Invalid);
    run("sd");
    run("mkdir ~/notes");
    run("touch /mnt/sd/hello.txt");
    run("touch ~/notes/todo.txt");
    run("touch /mnt/sd/hello.txt"); // idempotent
    run("touch ~/notes", Status::Failed); // cannot touch directory
    run("sd ~/notes");
    CHECK(page == SdBrowser && sdCount == 1 && !strcmp(sdEntries[0].name, "todo.txt"));
    run("touch extra.txt");
    CHECK(page == SdBrowser && sdCount == 2);
  } else if (name == "view") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("cyberterm/notes/keys.txt", "Line A\nLine B\n");
    run("view notes/keys.txt");
    CHECK(page == SdViewer && !strcmp(viewPath, "cyberterm/notes/keys.txt"));
    U8G2 screen;
    draw(&screen);
    CHECK(screen.text.find("Line A") != std::string::npos);
    key(20, 0, 'q');
    CHECK(page == Home);
    run("view ~/notes/keys.txt");
    CHECK(page == SdViewer && !strcmp(viewPath, "cyberterm/notes/keys.txt"));
    CT::Storage::simPut("root.txt", "Root file\n");
    run("view /mnt/sd/root.txt");
    CHECK(page == SdViewer && !strcmp(viewPath, "root.txt"));
  } else if (name == "view.long") {
    CT::Storage::sim().inserted = true;
    std::string big;
    for (int i = 1; i <= 400; ++i) {
      big += "LINE-" + std::to_string(i) + " content for chunked viewer test\n";
    }
    CHECK(big.size() > 8192);
    CT::Storage::simPut("notes/big.txt", big.c_str());
    run("view notes/big.txt");
    CHECK(page == SdViewer && viewOffset == 0 && viewFileSize == big.size());
    key(13, 0, 'j');
    CHECK(viewOffset > 0);
    size_t afterJ = viewOffset;
    key(14, 0, 'k');
    CHECK(viewOffset == 0);
    key(77, 0, 'G'); // jump to end
    CHECK(viewOffset > 4096);
    U8G2 screen;
    draw(&screen);
    CHECK(screen.text.find("LINE-400") != std::string::npos);
    key(10, 0, 'g');CHECK(viewOffset>0);key(10, 0, 'g'); // jump to top
    CHECK(viewOffset == 0 && afterJ > 0);
  } else if (name == "view.traverse") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("notes/keys.txt", "ok\n");
    run("view ../secret.txt", Status::Invalid);
    run("view /../secret.txt", Status::Invalid);
    run("view notes/../../x", Status::Invalid);
    run("view ~/../x", Status::Failed); // Normalizes to /mnt/sd/x, which is absent.
    run("source ../evil.ct", Status::Invalid);
    CHECK(page == Home);
  } else if (name == "source" || name == "source.ctrc") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("ctrc", "# personal prefs\nsound off\n");
    // Persist sound ON first.
    run("sound on");
    CHECK(Sound::isEnabled() && Profiles::soundEnabled());
    // Manually source ctrc -> confirm -> session-only sound off.
    run("source ctrc", Status::Confirm);
    CHECK(page == ScriptConfirm && Sound::isEnabled());
    key(28, 0, 'y');
    CHECK(page == Home && !Sound::isEnabled());
    // Unplug SD card: setting remains active.
    CT::Storage::sim().inserted = false;
    CHECK(!Sound::isEnabled());
    // Reboot: restores persisted sound ON!
    Launcher::begin(nullptr);
    page = Home;
    CHECK(Sound::isEnabled());
    // Manual :sound off persists across reboot.
    run("sound off");
    Launcher::begin(nullptr);
    page = Home;
    CHECK(!Sound::isEnabled());
  } else if (name == "source.percent") {
    CT::Storage::sim().inserted = true;
    const char *longPath =
        "cyberterm/very_long_directory_name_for_v15/sub_directory_alpha/deep_script_target.ct";
    CHECK(strlen(longPath) > 64);
    CT::Storage::simPut(longPath, "sound on\n");
    // % outside SdViewer must fail.
    run("source %", Status::Invalid);
    // Navigate via :sd ~ into the long path and preview it.
    run("sd ~");
    key(40, 0, 0); // enter dir 1
    key(40, 0, 0); // enter dir 2
    key(40, 0, 0); // open deep_script_target.ct in SdViewer
    CHECK(page == SdViewer && !strcmp(viewPath, longPath));
    run("source %", Status::Confirm);
    CHECK(page == ScriptConfirm);
    key(28, 0, 'y');
    CHECK(page == SdViewer && Sound::isEnabled());
    // Leave viewer -> % is invalidated again.
    key(20, 0, 'q'); // back to SdBrowser
    run("source %", Status::Invalid);
  } else if (name == "source.history") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("ctrc", "sound on\n");
    run("source ctrc", Status::Confirm);
    key(28, 0, 'y');
    CHECK(Sound::isEnabled());
    for (int i = 0; i < CT::History::count(); ++i) {
      CHECK(strcmp(CT::History::at(i), "sound on") != 0);
    }
  } else if (name == "source.ssh") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("scripts/work.ct", "# work\nsound off\nssh lab\n");
    run("sound on");
    onlineWifi();
    saveAccount("lab");
    auto res = execCommand("source scripts/work.ct");
    CHECK(res.status == Status::Confirm && res.operation != 0 && page == ScriptConfirm);
    CHECK(Sound::isEnabled() && Remote::current == Remote::Idle);
    // Confirm page displays filename, pref change, alias, user@host:port.
    U8G2 screen;
    draw(&screen);
    CHECK(screen.text.find("scripts/work.ct") != std::string::npos);
    CHECK(screen.text.find("lab") != std::string::npos);
    CHECK(screen.text.find("demo@lab.local:22") != std::string::npos);
    // Confirm with Y: executes sound off + starts SSH once.
    key(28, 0, 'y');
    CHECK(!Sound::isEnabled() && page == Connecting);
    CHECK(operationResult(res.operation).status == Status::Pending);
    Remote::current = Remote::CheckKey;
    poll();
    Remote::current = Remote::Online;
    poll();
    CHECK(page == Shell && operationResult(res.operation).status == Status::Ok);
  } else if (name == "source.ssh.cancel") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("scripts/work.ct", "sound off\nssh lab\n");
    run("sound on");
    onlineWifi();
    saveAccount("lab");
    auto res = execCommand("source scripts/work.ct");
    CHECK(res.status == Status::Confirm);
    key(17, 0, 'n'); // cancel
    CHECK(page == Home && Sound::isEnabled() && Remote::current == Remote::Idle);
    CHECK(operationResult(res.operation).status == Status::Cancelled);
  } else if (name == "source.ssh.guards") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("scripts/work.ct", "sound off\nssh lab\n");
    run("sound on");
    // 1. Offline -> rejected, sound unchanged.
    run("source scripts/work.ct", Status::Denied);
    CHECK(Sound::isEnabled() && Remote::current == Remote::Idle);
    // 2. Online, alias missing -> Account not found, sound unchanged.
    onlineWifi();
    auto miss = execCommand("source scripts/work.ct");
    CHECK(miss.status == Status::Failed && miss.message && !strcmp(miss.message, "Account not found"));
    CHECK(Sound::isEnabled() && Remote::current == Remote::Idle);
    // 3. Active SSH session -> Busy, sound unchanged.
    saveAccount("lab");
    run("ssh lab", Status::Pending);
    Remote::current = Remote::CheckKey;
    poll();
    Remote::current = Remote::Online;
    poll();
    CHECK(page == Shell);
    key(69, 0, 0); // Settings
    run("source scripts/work.ct", Status::Busy);
    CHECK(Sound::isEnabled());
  } else if (name == "source.ssh.invalid") {
    CT::Storage::sim().inserted = true;
    onlineWifi();
    saveAccount("lab");
    run("sound on");
    // 1. ssh in ctrc
    CT::Storage::simPut("ctrc", "sound off\nssh lab\n");
    auto r1 = execCommand("source ctrc");
    CHECK(r1.status == Status::Denied && r1.message && strstr(r1.message, "ctrc:2") && Sound::isEnabled());
    // 2. direct user@host
    CT::Storage::simPut("scripts/bad1.ct", "sound off\nssh demo@lab.local\n");
    auto r2 = execCommand("source scripts/bad1.ct");
    CHECK(r2.status == Status::Invalid && r2.message && strstr(r2.message, "scripts/bad1.ct:2") && Sound::isEnabled());
    // 3. duplicate ssh
    CT::Storage::simPut("scripts/bad2.ct", "ssh lab\nssh lab\n");
    auto r3 = execCommand("source scripts/bad2.ct");
    CHECK(r3.status == Status::Invalid && r3.message && strstr(r3.message, "scripts/bad2.ct:2"));
    // 4. command after ssh
    CT::Storage::simPut("scripts/bad3.ct", "ssh lab\nsound off\n");
    auto r4 = execCommand("source scripts/bad3.ct");
    CHECK(r4.status == Status::Invalid && r4.message && strstr(r4.message, "scripts/bad3.ct:2") && Sound::isEnabled());
  } else if (name == "source.ssh.failnote") {
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("scripts/work.ct", "sound off\nssh lab\n");
    run("sound on");
    onlineWifi();
    saveAccount("lab");
    run("source scripts/work.ct", Status::Confirm);
    key(28, 0, 'y');
    CHECK(!Sound::isEnabled() && page == Connecting);
    Remote::current = Remote::Finished;
    poll();
    CHECK(page == Notice && strstr(message, "Disconnected") && strstr(message, "Sound: Off"));
  } else if (name == "pc.echo") {
    CHECK(setPcMode(true,PcOutput::Protocol));
    SerialKeys sk;
    // Type :sound off with typo + backspace + CRLF (executes only once!).
    feedPc(sk, ":sound ofx\x7f" "f\r\n");
    std::string out = drainPc();
    CHECK(!Sound::isEnabled());
    CHECK(out.find(":sound off") != std::string::npos);
    CHECK(out.find("OK\r\n") != std::string::npos);
    // Only one OK for CRLF!
    size_t firstOk = out.find("OK\r\n");
    CHECK(out.find("OK\r\n", firstOk + 4) == std::string::npos);
    // Split Up-arrow history sequence (\x1b then [ then A) + Esc cancel.
    feedPc(sk, ":");
    drainPc();
    fakeTime += 5;
    sk.feed(0x1b, fakeTime, Launcher::key);
    fakeTime += 5;
    sk.feed('[', fakeTime, Launcher::key);
    fakeTime += 5;
    sk.feed('A', fakeTime, Launcher::key);
    std::string histOut = drainPc();
    CHECK(histOut.find(":sound off") != std::string::npos);
    // Esc cancels cleanly.
    fakeTime += 5;
    sk.feed(0x1b, fakeTime, Launcher::key);
    fakeTime += 50;
    sk.tick(fakeTime, Launcher::key);
    std::string escOut = drainPc();
    CHECK(!cmdMode && escOut.find("\r\x1b[K") != std::string::npos);
    // Overflow beyond the interactive limit returns ERROR.
    std::string over = ":" + std::string(CT::CommandLimit+1, 'a') + "\r";
    feedPc(sk, over.c_str());
    std::string overOut = drainPc();
    CHECK(overOut.find("ERROR Command too long\r\n") != std::string::npos);
  } else if (name == "pc.async") {
    CHECK(setPcMode(true,PcOutput::Protocol));
    CT::Storage::sim().inserted = true;
    CT::Storage::simPut("scripts/work.ct", "sound off\nssh lab\n");
    onlineWifi();
    saveAccount("lab");
    SerialKeys sk;
    // 1. No-card error
    CT::Storage::sim().inserted = false;
    feedPc(sk, ":sd\r");
    CHECK(drainPc().find("ERROR No SD card detected\r\n") != std::string::npos);
    // 2. Async script confirm -> pending -> OK only when SSH online!
    CT::Storage::sim().inserted = true;
    feedPc(sk, ":source scripts/work.ct\r");
    std::string s1 = drainPc();
    CHECK(s1.find("CONFIRM on device\r\n") != std::string::npos);
    CHECK(s1.find("OK\r\n") == std::string::npos);
    // Confirm on device
    key(28, 0, 'y');
    poll();
    std::string s2 = drainPc();
    CHECK(s2.find("PENDING\r\n") != std::string::npos);
    CHECK(s2.find("OK\r\n") == std::string::npos);
    // Still connecting -> still not OK
    Remote::current = Remote::CheckKey;
    poll();
    CHECK(drainPc().find("OK\r\n") == std::string::npos);
    // SSH online -> NOW OK!
    Remote::current = Remote::Online;
    poll();
    CHECK(drainPc().find("OK\r\n") != std::string::npos);
    // 3. Remote Vim :q in Shell must NOT produce PC echo/result!
    feedPc(sk, ":q\r");
    CHECK(drainPc().empty());
    CHECK(remote->pending() > 0);
    // 4. F12 returns to Settings where local ':' works again.
    feedPc(sk, "\x1b[24~");
    CHECK(page == Settings);
    feedPc(sk, ":sound on\r");
    CHECK(drainPc().find("OK\r\n") != std::string::npos && Sound::isEnabled());
  } else if (name == "pc.isolation") {
    CHECK(setPcMode(true,PcOutput::Protocol));
    CHECK(Profiles::savePin("4821"));
    SerialKeys sk;
    // Lock screen: pending feedback cleared, PIN prompt emitted, PIN digits produce ZERO echo!
    feedPc(sk, ":lock\r");
    CHECK(page == PinUnlock);
    CHECK(drainPc() == "PIN: ");
    feedPc(sk, "4821");
    CHECK(drainPc().empty());
    feedPc(sk, "\r");
    CHECK(page == Home);
    std::string unlocked = drainPc();
    CHECK(unlocked.find("OK Unlocked\r\n") != std::string::npos);
    CHECK(unlocked.find("4821") == std::string::npos);
    // Stalled PC reader: stale echoes coalesced, result preserved!
    feedPc(sk, ":so");
    feedPc(sk, "und off");
    // Without draining between keystrokes, echo holds only the latest line!
    feedPc(sk, "\r");
    std::string stalled = drainPc(16);
    CHECK(stalled.find("OK\r\n") != std::string::npos);
    // Exiting PC mode clears any pending feedback so USB TTY sees nothing.
    feedPc(sk, ":sound");
    CHECK(pcFeedback.pending());
    CHECK(setPcMode(false));
    CHECK(!pcFeedback.pending() && drainPc().empty());
  } else if (name == "version") {
    auto r = execCommand("version");
    CHECK(r.ok() && r.message && strstr(r.message, CT_VERSION " ") == r.message);
    CHECK(strstr(r.message, ":") != nullptr); // build time HH:MM:SS
    CHECK(strstr(hint, CT_VERSION " ") == hint);
#if CT_GIT_DIRTY
    CHECK(strstr(r.message, "(dirty)") != nullptr);
#else
    CHECK(strstr(r.message, "(dirty)") == nullptr);
#endif
    // PC keyboard outputs OK + version string (return from VersionPage to Home first).
    key(41, 0, 0);
    CHECK(page == Home);
    CHECK(setPcMode(true,PcOutput::Protocol));
    SerialKeys sk;
    feedPc(sk, ":version\r");
    std::string out = drainPc();
    CHECK(out.find("OK " CT_VERSION " ") != std::string::npos);
    // Rejects unexpected arguments.
    run("version extra", Status::Invalid);
  } else {
    return false;
  }
  return true;
}
