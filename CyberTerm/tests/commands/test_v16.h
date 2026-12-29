#pragma once
#include "SerialKeys.h"

static void sdSetupHome() {
  CT::Storage::simReset();
  CT::Storage::sim().inserted = true;
  CT::Storage::sim().hasHome = true;
  CT::Storage::simMkdir("cyberterm");
}

static std::string shellScreenText() {
  std::string out;
  if (!shellTerm) return out;
  for (int r = 0; r < Terminal::rows; ++r) {
    for (int c = 0; c < Terminal::cols; ++c) {
      uint32_t cell = shellTerm->viewCell(r, c);
      uint32_t cp = cell & Terminal::Glyph;
      out.push_back((cp >= 32 && cp <= 126) ? char(cp) : ' ');
    }
    out.push_back('\n');
  }
  return out;
}

static bool testV16(const std::string &name) {
  if (name == "shell" || name == "sh") {
    page = Home;
    run(name);
    CHECK(page == LocalShellPage && view() == LocalShell && shellTerm != nullptr);
    std::string scr = shellScreenText();
    CHECK(scr.find("CyberTerm " CT_VERSION " Local Shell") != std::string::npos);
    CHECK(scr.find("ct:/>") != std::string::npos);
    // Home menu 3 -> Local Shell, 4 -> Settings.
    page = Home;
    U8G2 homeScr;
    draw(&homeScr);
    CHECK(homeScr.text.find("3   Local Shell") != std::string::npos);
    CHECK(homeScr.text.find("4   Settings") != std::string::npos);
    key(32, 0, '3');
    CHECK(page == LocalShellPage && selected == 2);
    page = Home;
    key(33, 0, '4');
    CHECK(page == Settings && selected == 3);
    // Reject extra args.
    page = Home;
    run(name + " extra", Status::Invalid);
  } else if (name == "shell.repl") {
    sdSetupHome();
    CT::Storage::simPut("cyberterm/notes/a.txt", "hello-repl\nline2\n");
    saveAccount("lab", "dev");
    page = Home;
    run("shell");
    CHECK(page == LocalShellPage);
    // Continuous command execution preserves multi-line output and stays in shell.
    CHECK(execShellLine("version").ok());
    CHECK(page == LocalShellPage);
    CHECK(shellScreenText().find(CT_VERSION " ") != std::string::npos);

    CHECK(execShellLine("sound on").status == Status::Denied);
    CHECK(execShellLine("cd /connections").ok());
    CHECK(execShellLine("ls").ok());
    CHECK(shellScreenText().find("lab") != std::string::npos);

    CHECK(execShellLine("info").ok());
    CHECK(shellScreenText().find("Stack HWM:") != std::string::npos);

    CHECK(execShellLine("cd /mnt/sd/cyberterm/notes").ok());
    CHECK(execShellLine("ls").ok());
    CHECK(shellScreenText().find("a.txt") != std::string::npos);

    CHECK(execShellLine("view a.txt").status == Status::Denied);
    auto catR = execShellLine("cat a.txt");
    CHECK(catR.status == Status::Pending);
    poll();
    CHECK(shellScreenText().find("hello-repl") != std::string::npos);

    // Unknown command prints ERR and stays in shell.
    CHECK(execShellLine("nosuchcmd").status == Status::Unknown);
    CHECK(page == LocalShellPage);
    CHECK(shellScreenText().find("ERR:") != std::string::npos);

    // Ctrl+C cancels draft input without exiting shell.
    key(4, 0, 'a'); // 'a'
    CHECK(strlen(shellField.text) == 1);
    key(6, 0x01, 0); // Ctrl+C
    CHECK(shellField.text[0] == 0 && page == LocalShellPage);
    CHECK(shellScreenText().find("^C") != std::string::npos);

    // Clear screen & exit via Ctrl+D on empty line.
    CHECK(execShellLine("clear").ok());
    CHECK(page == LocalShellPage);
    key(7, 0x01, 0); // Ctrl+D
    CHECK(page == Home);

    // Re-enter and exit via 'exit' command.
    run("shell");
    CHECK(page == LocalShellPage);
    CHECK(execShellLine("exit").ok());
    CHECK(page == Home);
  } else if (name == "shell.scroll") {
    page = Home;
    run("shell");
    CHECK(page == LocalShellPage);
    for (int i = 0; i < 30; ++i) {
      char cmd[32];
      snprintf(cmd, sizeof cmd, "version");
      execShellLine(cmd);
    }
    CHECK(shellTerm->scrollTotal() > 0);
    // Shift+PgUp enters scrollback mode inside LocalShell.
    key(75, 0x02, 0);
    CHECK(shellTerm->inScrollMode());
    // '/' search works inside shell scrollback.
    key(56, 0, '/');
    CHECK(scrollSearching);
    key(25, 0x02, 'V');
    // Type the active version's numeric part through the real HID path.
    for (const char *p = CT_VERSION + 1; *p == '.' || (*p >= '0' && *p <= '9'); ++p)
      key(*p == '.' ? 55 : *p == '0' ? 39 : 30 + (*p - '1'), 0, *p);
    key(40, 0, 0);
    CHECK(!scrollSearching && shellTerm->searchCount() > 0);
    // 'q' exits scrollback back to live shell.
    key(20, 0, 'q');
    CHECK(!shellTerm->inScrollMode() && page == LocalShellPage);
  } else if (name == "shell.script") {
    sdSetupHome();
    CT::Storage::simPut("cyberterm/ctrc", "sound on\n");
    Sound::setEnabled(false);
    page = Home;
    run("shell");
    CHECK(page == LocalShellPage);
    // source is Vi-only in V2.2 -> rejected in Shell; works in Vi.
    CHECK(execShellLine("source ctrc").status == Status::Denied && !Sound::isEnabled());
    CHECK(execShellLine("exit").ok());
    auto r = execCommand("source ctrc");
    CHECK(r.status == Status::Confirm && page == ScriptConfirm && scriptReturn == Home);
    key(28, 0, 'y');
    CHECK(page == Home && Sound::isEnabled());
  } else if (name == "shell.pc") {
    CHECK(setPcMode(true,PcOutput::Protocol));
    SerialKeys sk;
    feedPc(sk, ":shell\r");
    CHECK(page == LocalShellPage);
    std::string intro = drainPc();
    CHECK(intro.find("CyberTerm " CT_VERSION " Local Shell") != std::string::npos);
    CHECK(intro.find("ct:/> ") != std::string::npos);
    feedPc(sk, "version\r");
    std::string out = drainPc();
    CHECK(out.find(CT_VERSION " ") != std::string::npos);
    CHECK(out.find("ct:/> ") != std::string::npos);
    feedPc(sk, "exit\r");
    CHECK(page == Home);
    CHECK(drainPc().find("OK\r\n") != std::string::npos);
  } else if (name == "pc.pin.login") {
    // Without PIN, entering PC mode stays unlocked on Home.
    CHECK(!Profiles::hasPin());
    CHECK(setPcMode(true,PcOutput::Protocol));
    CHECK(page == Home && drainPc().empty());
    CHECK(setPcMode(false));

    // With PIN configured, entering PC mode forces PinUnlock and emits PIN prompt.
    CHECK(Profiles::savePin("4821"));
    page = Home;
    CHECK(setPcMode(true,PcOutput::Protocol));
    CHECK(page == PinUnlock);
    std::string prompt = drainPc();
    CHECK(prompt == "PIN: ");

    SerialKeys sk;
    // Commands cannot bypass PIN login.
    run("sound on", Status::Denied);
    run("shell", Status::Denied);

    // Typing PIN digits produces ZERO plaintext echo.
    feedPc(sk, "0000");
    CHECK(drainPc().empty());
    // Wrong PIN #1
    feedPc(sk, "\r");
    std::string w1 = drainPc();
    CHECK(w1.find("ERROR Wrong PIN") != std::string::npos && w1.find("PIN: ") != std::string::npos);
    CHECK(w1.find("0000") == std::string::npos);
    CHECK(page == PinUnlock);

    // Wrong PIN #2 & #3 trigger 5s backoff.
    feedPc(sk, "1111\r");
    CHECK(drainPc().find("ERROR Wrong PIN") != std::string::npos);
    feedPc(sk, "2222\r");
    std::string lockedOut = drainPc();
    CHECK(lockedOut.find("ERROR Locked, retry in ") != std::string::npos);
    CHECK(pinLockUntil != 0);

    // Toggling PC mode off/on does NOT bypass lockout cooldown.
    CHECK(setPcMode(false));
    CHECK(!pcFeedback.pending());
    CHECK(setPcMode(true,PcOutput::Protocol));
    CHECK(page == PinUnlock);
    CHECK(drainPc().find("ERROR Locked, retry in ") != std::string::npos);

    // Advance past 5s lockout and unlock with correct PIN (still zero digit echo).
    fakeTime += 6000;
    poll();
    feedPc(sk, "4821");
    CHECK(drainPc().empty());
    feedPc(sk, "\r");
    std::string okOut = drainPc();
    CHECK(okOut.find("OK Unlocked\r\n") != std::string::npos);
    CHECK(okOut.find("4821") == std::string::npos);
    CHECK(page == Home);

    // Now PC commands work normally.
    feedPc(sk, ":sound on\r");
    CHECK(drainPc().find("OK\r\n") != std::string::npos && Sound::isEnabled());
  } else if (name == "rm") {
    sdSetupHome();
    CT::Storage::simPut("cyberterm/notes/old.txt", "bye");
    run("shell");
    auto r = execShellLine("rm /mnt/sd/cyberterm/notes/old.txt");
    CHECK(r.status == Status::Confirm && page == SdDeleteConfirm);
    // Cancel preserves file.
    key(17, 0, 'n');
    CHECK(page == LocalShellPage && CT::Storage::sim().files.count("cyberterm/notes/old.txt") == 1);
    // Confirm removes file.
    r = execShellLine("rm /mnt/sd/cyberterm/notes/old.txt");
    CHECK(r.status == Status::Confirm && page == SdDeleteConfirm);
    key(28, 0, 'y');
    CHECK(page == LocalShellPage && CT::Storage::sim().files.count("cyberterm/notes/old.txt") == 0);
  } else if (name == "sdrm.guards") {
    sdSetupHome();
    CT::Storage::simMkdir("cyberterm/empty");
    CT::Storage::simPut("cyberterm/nonempty/a.txt", "keep");
    run("sdrm", Status::Denied);
    run("sdrm ../escape", Status::Denied);
    run("sdrm missing.txt", Status::Denied);
    run("shell");
    CHECK(execShellLine("sdrm missing.txt").status == Status::Denied);
    CHECK(execShellLine("rm /mnt/sd/missing.txt").status == Status::Failed);
    // Non-empty directory must NOT be deleted.
    auto r = execShellLine("rm /mnt/sd/cyberterm/nonempty");
    CHECK(r.status == Status::Failed && page == LocalShellPage);
    CHECK(CT::Storage::sim().dirs.count("cyberterm/nonempty") == 1);
    // Empty directory can be deleted.
    r = execShellLine("rm /mnt/sd/cyberterm/empty");
    CHECK(r.status == Status::Confirm && page == SdDeleteConfirm);
    key(28, 0, 'y');
    CHECK(page == LocalShellPage && CT::Storage::sim().dirs.count("cyberterm/empty") == 0);
  } else if (name == "sd.browser.del") {
    sdSetupHome();
    CT::Storage::simPut("cyberterm/notes/delme.txt", "x");
    run("shell");
    CHECK(execShellLine("cd /mnt/sd/cyberterm/notes").ok());
    CHECK(execShellLine("rm delme.txt").status == Status::Confirm && page == SdDeleteConfirm);
    key(28, 0, 'y');
    CHECK(page == LocalShellPage && CT::Storage::sim().files.count("cyberterm/notes/delme.txt") == 0);
  } else if (name == "mv") {
    sdSetupHome();
    CT::Storage::simPut("cyberterm/notes/a.txt", "content");
    run("shell");
    CHECK(execShellLine("cd /mnt/sd").ok());
    CHECK(execShellLine("mv /mnt/sd/cyberterm/notes/a.txt /mnt/sd/cyberterm/notes/b.txt").ok());
    CHECK(CT::Storage::sim().files.count("cyberterm/notes/a.txt") == 0);
    CHECK(CT::Storage::sim().files["cyberterm/notes/b.txt"] == "content");
    // Directory rename moves children too.
    CT::Storage::simMkdir("cyberterm/dir1");
    CT::Storage::simPut("cyberterm/dir1/x.txt", "1");
    CHECK(execShellLine("mv /mnt/sd/cyberterm/dir1 /mnt/sd/cyberterm/dir2").ok());
    CHECK(CT::Storage::sim().dirs.count("cyberterm/dir1") == 0);
    CHECK(CT::Storage::sim().files["cyberterm/dir2/x.txt"] == "1");
  } else if (name == "mv.guards") {
    sdSetupHome();
    CT::Storage::simPut("cyberterm/a.txt", "1");
    CT::Storage::simPut("cyberterm/b.txt", "2");
    CT::Storage::simMkdir("cyberterm/sub");
    run("shell");
    CHECK(execShellLine("cd /mnt/sd").ok());
    CHECK(execShellLine("mv").status == Status::Invalid);
    CHECK(execShellLine("mv /mnt/sd/cyberterm/a.txt").status == Status::Invalid);
    CHECK(execShellLine("mv /mnt/sd/cyberterm/a.txt /mnt/sd/cyberterm/b.txt /mnt/sd/cyberterm/c.txt").status == Status::Invalid);
    CHECK(execShellLine("mv /mnt/sd/cyberterm/missing.txt /mnt/sd/cyberterm/c.txt").status == Status::Failed);
    // Refuse overwrite.
    CHECK(execShellLine("mv /mnt/sd/cyberterm/a.txt /mnt/sd/cyberterm/b.txt").status == Status::Failed);
    CHECK(CT::Storage::sim().files["cyberterm/b.txt"] == "2");
    // Refuse moving directory into itself.
    CHECK(execShellLine("mv /mnt/sd/cyberterm/sub /mnt/sd/cyberterm/sub/inner").status == Status::Invalid);
  } else if (name == "view.search") {
    sdSetupHome();
    std::string text;
    for (int i = 1; i <= 40; ++i) {
      char line[48];
      snprintf(line, sizeof line, "line-%02d %s\n", i, (i == 15 || i == 32) ? "TARGET_KEY" : "normal");
      text += line;
    }
    CT::Storage::simPut("cyberterm/notes/log.txt", text.c_str());
    run("view notes/log.txt");
    CHECK(page == SdViewer && viewOffset == 0);
    // Press '/' and search for "target_key" (case-insensitive).
    key(56, 0, '/');
    CHECK(searching);
    const char *q = "target_key";
    for (const char *p = q; *p; ++p) key(0, 0, *p);
    key(40, 0, 0);
    CHECK(!searching && viewOffset > 0);
    size_t firstOff = viewOffset;
    // Press 'n' for second match.
    key(17, 0, 'n');
    CHECK(viewOffset > firstOff);
    // Press 'N' to jump back to first match.
    key(17, 0x02, 'N');
    CHECK(viewOffset == firstOff);
    // Missing pattern keeps offset and reports hint.
    key(56, 0, '/');
    const char *miss = "NO_SUCH_PATTERN";
    for (const char *p = miss; *p; ++p) key(0, 0, *p);
    key(40, 0, 0);
    CHECK(strstr(hint, "not found") != nullptr);
  } else if (name == "ssh.form.order") {
    page = Accounts;
    key(18, 0, 'o'); // New SSH connection -> Address page
    CHECK(page == Address && focus == 0);
    // Row 1: Alias (focus 0)
    for (const char *p = "box1"; *p; ++p) key(0, 0, *p);
    CHECK(!strcmp(alias.text, "box1"));
    // Tab -> Row 2: Server (focus 1)
    key(43, 0, 0);
    CHECK(focus == 1);
    for (const char *p = "10.0.0.9"; *p; ++p) key(0, 0, *p);
    CHECK(!strcmp(host.text, "10.0.0.9"));
    // Tab -> Row 3 left: Port (focus 2)
    key(43, 0, 0);
    CHECK(focus == 2);
    key(24, 0x01, 0); // Ctrl+U clear default "22"
    for (const char *p = "2222"; *p; ++p) key(0, 0, *p);
    CHECK(!strcmp(port.text, "2222"));
    // Tab -> Row 3 right: Username (focus 3)
    key(43, 0, 0);
    CHECK(focus == 3);
    for (const char *p = "ops"; *p; ++p) key(0, 0, *p);
    CHECK(!strcmp(user.text, "ops"));
    // Tab -> Row 4: Auth (focus 4) -> Tab wraps to Alias (focus 0)
    key(43, 0, 0);
    CHECK(focus == 4);
    key(43, 0, 0);
    CHECK(focus == 0);
    // Verify drawn order: Alias before Server before Port before Username
    U8G2 scr;
    draw(&scr);
    auto pAlias = scr.text.find("Alias");
    auto pServer = scr.text.find("Server");
    auto pPort = scr.text.find("Port");
    auto pUser = scr.text.find("Username");
    CHECK(pAlias != std::string::npos && pServer != std::string::npos &&
          pPort != std::string::npos && pUser != std::string::npos);
    CHECK(pAlias < pServer && pServer < pPort && pPort < pUser);
  } else if (name == "engine.abbrev") {
    // Unambiguous prefix resolves directly to the single matching command.
    auto r1 = execCommand("ver");
    CHECK(r1.ok() && r1.message && strstr(r1.message, CT_VERSION " ") == r1.message);
    auto r2 = execCommand("ve");
    CHECK(r2.ok() && r2.message && strstr(r2.message, CT_VERSION " ") == r2.message);
    // Exact match always wins over prefix collisions (e.g. 'h' -> help, not ambiguous with home; 'sd' -> sd, not sdrm).
    page = Home;
    run("h");
    CHECK(page == Help);
    page = Home;
    run("ho");
    CHECK(page == Home);
    run("in");
    CHECK(page == Info);
    // Ambiguous prefix returns Status::Invalid and lists candidate commands.
    auto ambSo = execCommand("so");
    CHECK(ambSo.status == Status::Invalid && ambSo.message);
    CHECK(strstr(ambSo.message, "Ambiguous:") != nullptr);
    CHECK(strstr(ambSo.message, "sound") != nullptr && strstr(ambSo.message, "source") != nullptr);
    for(const char *word:{"v","d 2","f","n","u","w","s","k","a","l","r","c","m","p","t"})
      run(word,Status::Unknown);
    run("i");CHECK(page==Info);
    run("inf");CHECK(page==Info);
    run("int");CHECK(page==Intro);
    key(41,0,0);CHECK(page==Info);
    run("intro bad",Status::Invalid);
    // LocalShell requires exact command name or explicit Shell alias (no prefix abbreviation).
    page = Home;
    run("shell");
    CHECK(execShellLine("ve").status == Status::Unknown);
    CHECK(execShellLine("version").ok());
    CHECK(shellScreenText().find(CT_VERSION " ") != std::string::npos);
    CHECK(execShellLine("intro").status == Status::Denied && page == LocalShellPage);
    CHECK(execShellLine("w").status == Status::Unknown);
    CHECK(execShellLine("so").status == Status::Unknown);
    // Scripts remain strict exact-match only.
    CHECK(execShellLine("exit").ok());
    sdSetupHome();
    CT::Storage::simPut("cyberterm/ctrc", "sou on\n");
    run("source ctrc", Status::Invalid);
  } else if (name == "uname") {
    run("uname", Status::Denied);
    page = Home;
    run("shell");
    CHECK(execShellLine("uname -x").status == Status::Invalid);
    CHECK(execShellLine("uname").ok());
    CHECK(shellScreenText().find("CyberTerm") != std::string::npos);
    CHECK(execShellLine("un -a").status == Status::Unknown);
    CHECK(execShellLine("uname -a").ok());
    std::string scr = shellScreenText();
    CHECK(scr.find("xtensa") != std::string::npos);
    CHECK(scr.find("Hello, time traveler.") != std::string::npos);
    CHECK(scr.find("Born in 2026. A soul from 1969.") != std::string::npos);
  } else {
    return false;
  }
  return true;
}
