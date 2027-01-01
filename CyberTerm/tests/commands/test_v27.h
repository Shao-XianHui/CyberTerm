#pragma once
// V2.7 Usability Refinement (UX-01 through UX-07) behavioral tests.
static bool testV27(const std::string &name) {
  namespace S = CT::Storage;
  namespace T = CT::Tree;
  namespace H = CT::History;
  auto sh = [](const char *s) { return execShellLine(s); };

  if (name == "v27.prompt") {
    // UX-07: Short prompt without ct: prefix, <=14 col path, <=16 col total.
    sdSetupHome();
    CHECK(setPcMode(true));
    SerialKeys sk;
    auto cdPrompt = [&](const char *cmd) -> std::string {
      drainPc();
      feedPc(sk, (std::string(cmd) + "\r").c_str());
      std::string out = drainPc();
      size_t nl = out.rfind('\n');
      return nl == std::string::npos ? out : out.substr(nl + 1);
    };
    run("shell");
    CHECK(shellScreenText().find("~> ") != std::string::npos);
    CHECK(cdPrompt("cd /connections") == "/connections> ");
    CHECK(sh("mkdir lab").ok() && cdPrompt("cd lab") == ".../lab> ");
    CHECK(cdPrompt("cd /proc") == "/proc> ");
    CHECK(cdPrompt("cd /mnt/sd") == "/mnt/sd> ");
    CHECK(sh("mkdir -p cyberterm/backup").ok() && cdPrompt("cd cyberterm/backup") == ".../backup> ");
    CHECK(!strcmp(sh("pwd").message, "/mnt/sd/cyberterm/backup"));
    CHECK(sh("cd /mnt/sd").ok() && sh("mkdir -p projects/production").ok());
    std::string prodP = cdPrompt("cd projects/production");
    CHECK(prodP == ".../production> " && prodP.size() <= 16);
    CHECK(sh("cd /mnt/sd").ok() && sh("mkdir -p deep/verylongdirectoryname").ok());
    std::string longP = cdPrompt("cd deep/verylongdirectoryname");
    CHECK(longP.size() <= 16 && longP.rfind(".../", 0) == 0 && longP.substr(longP.size() - 2) == "> ");
    CHECK(!strcmp(sh("pwd").message, "/mnt/sd/deep/verylongdirectoryname"));
    CHECK(setPcMode(false));
    return true;
  }

  if (name == "v27.wrap") {
    // UX-01: Long command auto-wrap, cross-line edit, shrink cleanup, PC serial sync.
    sdSetupHome();
    CHECK(setPcMode(true));
    run("shell");
    drainPc();
    // Type a 95-char command (wraps onto 2 lines on 50-col terminal).
    std::string longCmd = "echo ";
    for (int i = 0; i < 90; ++i) longCmd.push_back(char('a' + (i % 26)));
    for (char c : longCmd) key(0, 0, c);
    CHECK(shellVisRows >= 2);
    CHECK(shellField.pos == longCmd.size());
    std::string scr = shellScreenText();
    // Both the start ("echo abcdef") and end of the command must be visible simultaneously.
    CHECK(scr.find("echo abcdef") != std::string::npos);
    CHECK(scr.find(longCmd.substr(longCmd.size() - 10)) != std::string::npos);
    // Home (key 74) moves to row 0, insert 'X', End (key 77) moves back to end.
    key(74, 0, 0);
    CHECK(shellField.pos == 0 && shellCursorRow == 0);
    key(0, 0, 'X');
    CHECK(shellField.text[0] == 'X' && shellField.pos == 1);
    key(77, 0, 0);
    CHECK(shellField.pos == longCmd.size() + 1 && shellCursorRow == shellVisRows - 1);
    // Ctrl+U clears the entire multi-line input and cleans extra display rows.
    key(24, 0x01, 0);
    CHECK(shellField.text[0] == 0 && shellVisRows == 1 && shellCursorRow == 0);
    // Verify PC serial drains full long line without truncation drop under 64B TinyUSB chunks.
    std::string pcLine = "ls /mnt/sd/";
    pcLine.append(160, 'z');
    for (char c : pcLine) key(0, 0, c);
    std::string drained;
    char chunk[64];
    for (int i = 0; i < 20; ++i) {
      size_t n = readPcFeedback(chunk, sizeof chunk);
      if (!n) break;
      drained.append(chunk, n);
    }
    CHECK(drained.find("ls /mnt/sd/") != std::string::npos);
    CHECK(drained.find(std::string(40, 'z')) != std::string::npos);
    // Submitting from middle of a multi-line command does not overwrite wrapped lines.
    key(74, 0, 0); // Home -> row 0
    key(40, 0, 0); // Enter
    CHECK(shellVisRows == 1 && shellCursorRow == 0);
    CHECK(setPcMode(false));
    return true;
  }

  if (name == "v27.history") {
    // UX-02: Failed known commands recorded & persisted; unknown commands RAM-only & cleared on PIN lock.
    sdSetupHome();
    CHECK(Profiles::savePin("4821"));
    run("shell");
    // Known command failing with NotFound / Invalid is recorded and recallable.
    CHECK(sh("cat /mnt/sd/does_not_exist.txt").status == Status::Failed);
    CHECK(sh("ls -z").status == Status::Invalid);
    CHECK(H::count(H::Mode::Shell) == 2);
    CHECK(!strcmp(H::at(H::Mode::Shell, 0), "ls -z"));
    CHECK(!strcmp(H::at(H::Mode::Shell, 1), "cat /mnt/sd/does_not_exist.txt"));
    // Unknown typo command is recorded in RAM-only session history.
    CHECK(sh("lss /mnt/sd").status == Status::Unknown);
    CHECK(H::count(H::Mode::Shell) == 3);
    CHECK(!strcmp(H::at(H::Mode::Shell, 0), "lss /mnt/sd"));
    // Sensitive unknown/case-variant commands are NEVER recorded even in RAM.
    CHECK(sh("PASSWD 1234").status == Status::Unknown);
    CHECK(sh("PIN 9999").status == Status::Unknown);
    CHECK(sh("secret foo").status == Status::Unknown);
    CHECK(H::count(H::Mode::Shell) == 3);
    // Flush to SD: known error commands persist, unknown command NEVER written to SD!
    page = Home;
    fakeTime += H::SaveDelay + H::ProbeDelay;
    poll();
    const std::string &raw = S::sim().files["cyberterm/.history"];
    CHECK(!raw.empty());
    CHECK(raw.find("cat /mnt/sd/does_not_exist.txt") != std::string::npos);
    CHECK(raw.find("ls -z") != std::string::npos);
    CHECK(raw.find("lss /mnt/sd") == std::string::npos);
    // PIN lock clears volatile unknown entries immediately while keeping persisted ones.
    run("lock");
    CHECK(page == PinUnlock);
    CHECK(H::count(H::Mode::Shell) == 2);
    CHECK(!strcmp(H::at(H::Mode::Shell, 0), "ls -z"));
    return true;
  }

  if (name == "ll" || name == "v27.ll") {
    // UX-03: Shell ll shortcut equivalent to ls -l.
    sdSetupHome();
    saveAccount("lab");
    S::simPut("hello.txt", "abcde");
    S::simPut(".hidden", "secret");
    // Vi mode rejects :ll.
    CHECK(execCommand("ll").status == Status::Denied);
    run("shell");
    CHECK(sh("cd /mnt/sd").ok());
    CHECK(sh("ll").ok());
    std::string scr = shellScreenText();
    CHECK(scr.find("-        5 hello.txt") != std::string::npos);
    CHECK(scr.find(".hidden") == std::string::npos);
    CHECK(sh("ll -a").ok());
    CHECK(shellScreenText().find(".hidden") != std::string::npos);
    CHECK(sh("ll /connections").ok());
    CHECK(shellScreenText().find("lab") != std::string::npos);
    // Redirection works with ll.
    CHECK(sh("ll /mnt/sd > /mnt/sd/list.txt").ok());
    CHECK(S::sim().files["list.txt"].find("hello.txt") != std::string::npos);
    // man ll works.
    CHECK(sh("man ll").ok() && shellPager.active());
    key(20, 0, 'q');
    CHECK(!shellPager.active());
    return true;
  }

  if (name == "v27.case") {
    // UX-06: Case-sensitive commands, /connections, /mnt/sd FAT32 exact lookup, collision & case-only rename.
    sdSetupHome();
    saveAccount("Lab");
    run("shell");
    // Command layer: LS is unknown.
    CHECK(sh("LS").status == Status::Unknown);
    // /connections: exact case required.
    CHECK(sh("cd /connections").ok());
    CHECK(sh("cat Lab").ok());
    CHECK(sh("cat lab").status == Status::Failed);
    CHECK(sh("mkdir Work").ok());
    CHECK(sh("cd work").status == Status::Failed);
    CHECK(sh("cd Work").ok());
    // /mnt/sd: exact case lookup, FAT32 collision reporting, safe case-only rename.
    CHECK(sh("cd /mnt/sd").ok());
    S::simPut("Test.txt", "hello");
    {
      auto cr = sh("cat Test.txt");
      CHECK(cr.ok() || cr.status == Status::Pending);
      for (int i = 0; i < 4; ++i) poll();
    }
    CHECK(sh("cat test.txt").status == Status::Failed);
    CHECK(sh("mv test.txt Other.txt").status == Status::Failed);
    CHECK(sh("rm TEST.TXT").status == Status::Failed);
    CHECK(S::sim().files.count("Test.txt") == 1);
    // FAT32 cannot hold both Test.txt and test.txt simultaneously.
    CHECK(sh("touch test.txt").status == Status::Failed);
    // Case-only rename succeeds!
    CHECK(sh("mv Test.txt test.txt").ok());
    CHECK(!S::sim().files.count("Test.txt") && S::sim().files["test.txt"] == "hello");
    // Protected internal paths remain case-insensitive guarded against bypass.
    S::simPut("cyberterm/.history", "CTH2");
    CHECK(sh("rm CYBERTERM/.HISTORY").status == Status::Denied);
    CHECK(sh("cat /mnt/sd/CYBERTERM/.HISTORY").status == Status::Denied);
    return true;
  }

  if (name == "v27.scp") {
    // UX-04: SCP directory targets (., /mnt/sd/backup/, prod:/tmp/, prod:.) and alias completion.
#if CT_FEATURE_SCP
    sdSetupHome();
    onlineWifi();
    saveAccount("prod");
    S::simPut("report.zip", "ZIPDATA");
    S::simMkdir("backup");
    run("shell");
    CHECK(sh("cd /mnt/sd").ok());
    // Download to '.' -> /mnt/sd/remote.zip
    CT::Scp::simReset();
    CT::Scp::sim().remoteExists = true;
    CT::Scp::sim().remoteContent = "REMOTE_OK";
    CHECK(sh("scp prod:/tmp/remote.zip .").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(S::sim().files["remote.zip"] == "REMOTE_OK");
    // Download to directory with trailing slash -> /mnt/sd/backup/remote.zip
    CHECK(sh("scp prod:/tmp/remote.zip /mnt/sd/backup/").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(S::sim().files["backup/remote.zip"] == "REMOTE_OK");
    // Upload to remote directory -> prod:/tmp/report.zip
    CT::Scp::simReset();
    CT::Scp::sim().remoteExists = true;
    CT::Scp::sim().remoteIsDir = true;
    CHECK(sh("scp report.zip prod:/tmp/").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(CT::Scp::sim().lastRemotePath == "/tmp/report.zip" && CT::Scp::sim().lastUploaded == "ZIPDATA");
    // Upload to remote '.' -> prod:report.zip
    CT::Scp::simReset();
    CT::Scp::sim().remoteExists = true;
    CT::Scp::sim().remoteIsDir = true;
    CHECK(sh("scp report.zip prod:.").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(CT::Scp::sim().lastRemotePath == "report.zip" && CT::Scp::sim().lastUploaded == "ZIPDATA");
    // Nonexistent remote directory with trailing slash fails clearly.
    CHECK(sh("clear").ok());
    CT::Scp::simReset();
    CT::Scp::sim().remoteExists = false;
    CHECK(sh("scp report.zip prod:/no_such_dir/").status == Status::Pending);
    CT::Scp::simStep();
    poll();
    CHECK(shellScreenText().find(CT_TEXT(FileOrFolderNotFound)) != std::string::npos);
    // Tab completion completes SSH alias with trailing ':' without trailing space.
    shellField.set("scp report.zip pr");
    key(43, 0, 0);
    CHECK(!strcmp(shellField.text, "scp report.zip prod:"));
#endif
    return true;
  }

  return false;
}
