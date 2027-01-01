#pragma once

static int openFakeSsh(const char *aliasName) {
  auto r = execCommand((std::string("ssh ") + aliasName).c_str());
  CHECK(r.status == Status::Pending && pendingSlot >= 0);
  int slot = pendingSlot;
  int rid = sshSlots[slot].sess.remoteId;
  CHECK(rid >= 0);
  Remote::fakeSlots[rid].state = Remote::CheckKey;
  if (rid == 0) Remote::current = Remote::CheckKey;
  poll();
  CHECK(page == Login && Remote::phase(rid) == Remote::SigningIn);
  Remote::fakeSlots[rid].state = Remote::Online;
  if (rid == 0) Remote::current = Remote::Online;
  poll();
  CHECK(page == Shell && fgSlot == slot && sshSlots[slot].sess.isLive() && sshSlots[slot].term != nullptr);
  return slot;
}

static void finishFakeSsh(int slot) {
  int rid = sshSlots[slot].sess.remoteId;
  CHECK(rid >= 0);
  Remote::fakeSlots[rid].state = Remote::Finished;
  if (rid == 0) Remote::current = Remote::Finished;
  poll();
}

static std::string termScreenText(Terminal *t) {
  std::string out;
  if (!t) return out;
  for (int r = 0; r < Terminal::rows; ++r) {
    for (int c = 0; c < Terminal::cols; ++c) {
      uint32_t cell = t->viewCell(r, c);
      uint32_t cp = cell & Terminal::Glyph;
      out.push_back((cp >= 32 && cp <= 126) ? char(cp) : ' ');
    }
    out.push_back('\n');
  }
  return out;
}

static bool testV18(const std::string &name) {
  if (name == "ps" || name == "b") {
    onlineWifi();
    saveAccount("box1", "u1");
    saveAccount("box2", "u2");
    if (name == "b") {
      auto r0 = execCommand("b");
      CHECK(r0.ok() && page==Sessions);
    } else {
      run("ps", Status::Denied);
      run("shell");
      auto r0 = execShellLine("ps");
      CHECK(r0.ok() && shellScreenText().find("no SSH sessions") != std::string::npos);
      CHECK(execShellLine("exit").ok());
    }
    int s1 = openFakeSsh("box1");
    int s2 = openFakeSsh("box2");
    CHECK(s1 == 0 && s2 == 1 && fgSlot == 1);
    if (name == "ps") {
      run("shell");
      CHECK(execShellLine("ps").ok());
      std::string scr = shellScreenText();
      CHECK(scr.find("box1") != std::string::npos && scr.find("box2") != std::string::npos);
    } else {
      run("b 1");
      CHECK(page == Shell && fgSlot == 0);
      run("b #");
      CHECK(page == Shell && fgSlot == 1);
      run("b 9", Status::Invalid);
      run("b 4", Status::Failed);
    }
  } else if (name == "fg" || name == "bg") {
    onlineWifi();
    saveAccount("box1", "u1");
    run("fg", Status::Denied);
    run("bg", Status::Denied);
    run("shell");
    CHECK(execShellLine("fg").status == Status::Failed);
    CHECK(execShellLine("exit").ok());
    int s1 = openFakeSsh("box1");
    CHECK(fgSlot == s1);
    key(69, 0, 0); // F12 -> Settings
    run("bg");
    CHECK(page == LocalShellPage && sshSlots[s1].sess.isLive());
    CHECK(shellScreenText().find("in background") != std::string::npos);
    CHECK(execShellLine("fg 1").ok());
    CHECK(page == Shell && fgSlot == s1);
    key(69, 0, 0);run("bg");
    CHECK(execShellLine("fg 9").status == Status::Invalid);
  } else if (name == "bn" || name == "bp" || name == "b#") {
    onlineWifi();
    saveAccount("box1", "u1");
    saveAccount("box2", "u2");
    saveAccount("box3", "u3");
    run(name, name=="b#"?Status::Failed:Status::Ok);
    int s1 = openFakeSsh("box1");
    int s2 = openFakeSsh("box2");
    int s3 = openFakeSsh("box3");
    CHECK(fgSlot == s3 && prevSlot == s2);
    if (name == "bn") {
      run("bn");CHECK(page==Home);
      run("bn");
      CHECK(page == Shell && fgSlot == s1);
      run("bn");
      CHECK(page == Shell && fgSlot == s2);
    } else if (name == "bp") {
      run("bp");
      CHECK(page == Shell && fgSlot == s2);
      run("bp");
      CHECK(page == Shell && fgSlot == s1);
    } else {
      run("b#");
      CHECK(page == Shell && fgSlot == s2);
      run("b#");
      CHECK(page == Shell && fgSlot == s3);
    }
  } else if (name == "kill") {
    onlineWifi();
    saveAccount("box1", "u1");
    saveAccount("box2", "u2");
    run("kill 1", Status::Denied);
    run("shell");
    CHECK(execShellLine("kill 1").status == Status::Failed);
    CHECK(execShellLine("kill 9").status == Status::Invalid);
    CHECK(execShellLine("exit").ok());
    int s1 = openFakeSsh("box1");
    int s2 = openFakeSsh("box2");
    run("shell");
    CHECK(execShellLine("kill 1").status==Status::Confirm);
    key(40,0,0);CHECK(page==LocalShellPage && sshSlots[s1].sess.isLive());
    CHECK(execShellLine("kill 1").status==Status::Confirm);
    key(28,0,'y');
    finishFakeSsh(s1);
    CHECK(sshSlots[s1].sess.isIdle() && sshSlots[s1].term == nullptr);
    CHECK(sshSlots[s2].sess.isLive() && sshSlots[s2].term != nullptr);
    CHECK(execShellLine("kill all").status==Status::Confirm);
    key(28,0,'y');
    finishFakeSsh(s2);
    CHECK(sshSlots[s2].sess.isIdle() && !Remote::anyActive());
  } else if (name == "ssh.multi.4") {
    onlineWifi();
    saveAccount("s1", "u1");
    saveAccount("s2", "u2");
    saveAccount("s3", "u3");
    saveAccount("s4", "u4");
    saveAccount("s5", "u5");
    int i1 = openFakeSsh("s1");
    int i2 = openFakeSsh("s2");
    int i3 = openFakeSsh("s3");
    int i4 = openFakeSsh("s4");
    CHECK(i1 == 0 && i2 == 1 && i3 == 2 && i4 == 3);
    CHECK(strstr(sshBarLabel(), "SSH4/4") != nullptr);
    // 5th session must be rejected cleanly.
    run("ssh s5", Status::Busy);
    // Cycle through all 4 without re-login.
    int startsBefore = Remote::starts;
    run("bn"); CHECK(page==Home);
    run("bn"); CHECK(fgSlot == 0 && strstr(sshBarLabel(), "SSH1/4") != nullptr);
    run("bn"); CHECK(fgSlot == 1 && strstr(sshBarLabel(), "SSH2/4") != nullptr);
    run("bp"); CHECK(fgSlot == 0);
    run("b#"); CHECK(fgSlot == 1);
    CHECK(Remote::starts == startsBefore);
  } else if (name == "ssh.multi.altscreen") {
    onlineWifi();
    saveAccount("s1", "u1");
    saveAccount("s2", "u2");
    int i1 = openFakeSsh("s1");
    Remote::pushRx(sshSlots[i1].sess.remoteId, "\x1b[?1049hVIM-SESSION-1");
    poll();
    CHECK(sshSlots[i1].term->inAltScreen());
    CHECK(termScreenText(sshSlots[i1].term).find("VIM-SESSION-1") != std::string::npos);

    int i2 = openFakeSsh("s2");
    Remote::pushRx(sshSlots[i2].sess.remoteId, "\x1b[?1049hTOP-SESSION-2");
    poll();
    CHECK(sshSlots[i2].term->inAltScreen());
    CHECK(termScreenText(sshSlots[i2].term).find("TOP-SESSION-2") != std::string::npos);

    // Switch back to #1 and verify alt-screen content is completely intact.
    run("b#");
    CHECK(fgSlot == i1 && remote == sshSlots[i1].term && remote->inAltScreen());
    CHECK(termScreenText(remote).find("VIM-SESSION-1") != std::string::npos);
    // Switch back to #2 and verify alt-screen content is completely intact.
    run("b#");
    CHECK(fgSlot == i2 && remote == sshSlots[i2].term && remote->inAltScreen());
    CHECK(termScreenText(remote).find("TOP-SESSION-2") != std::string::npos);
  } else if (name == "ssh.multi.bgflood") {
    onlineWifi();
    saveAccount("s1", "u1");
    saveAccount("s2", "u2");
    int i1 = openFakeSsh("s1");
    int i2 = openFakeSsh("s2");
    // Switch foreground to s1, flood 4096 bytes into background s2.
    run("b 1");
    CHECK(fgSlot == i1);
    needsDraw(); // clear redraw flag
    std::string flood(4096, 'X');
    Remote::pushRx(sshSlots[i2].sess.remoteId, flood.c_str());
    int bgRid = sshSlots[i2].sess.remoteId;
    size_t beforeBg = Remote::fakeSlots[bgRid].rx.size();
    poll();
    size_t afterBg = Remote::fakeSlots[bgRid].rx.size();
    // Background session throttled (<= 512 B per tick) and did NOT trigger foreground redraw!
    CHECK(beforeBg - afterBg <= 512 && afterBg > 0);
    CHECK(!needsDraw());
    // Meanwhile foreground input goes immediately to s1.
    key(4, 0, 'a');
    poll();
    CHECK(!Remote::fakeSlots[sshSlots[i1].sess.remoteId].tx.empty());
  } else if (name == "ssh.multi.isolate") {
    onlineWifi();
    saveAccount("s1", "u1");
    saveAccount("s2", "u2");
    saveAccount("s3", "u3");
    int i1 = openFakeSsh("s1");
    int i2 = openFakeSsh("s2");
    int i3 = openFakeSsh("s3");
    CHECK(fgSlot == i3);
    // Background s2 drops unexpectedly -> s1 and s3 remain live, foreground undisturbed!
    finishFakeSsh(i2);
    CHECK(page == Shell && fgSlot == i3);
    CHECK(sshSlots[i1].sess.isLive() && sshSlots[i3].sess.isLive());
    CHECK(sshSlots[i2].sess.isIdle() && sshSlots[i2].term == nullptr && sshSlots[i2].disconnected);
    run("shell");
    CHECK(execShellLine("ps").ok());
    CHECK(shellScreenText().find("X ") != std::string::npos);
  } else if (name == "ssh.multi.churn") {
    onlineWifi();
    saveAccount("s1", "u1");
    for (int round = 0; round < 8; ++round) {
      int idx = openFakeSsh("s1");
      run("shell");
      CHECK(execShellLine(("kill " + std::to_string(idx + 1)).c_str()).status==Status::Confirm);
      key(28,0,'y');
      finishFakeSsh(idx);
      CHECK(sshSlots[idx].sess.isIdle() && sshSlots[idx].term == nullptr);
      CHECK(execShellLine("exit").ok());
    }
    CHECK(!Remote::anyActive() && remote == nullptr);
  } else if (name == "ssh.multi.pin") {
    onlineWifi();
    saveAccount("s1", "u1");
    saveAccount("s2", "u2");
    int i1 = openFakeSsh("s1");
    int i2 = openFakeSsh("s2");
    CHECK(Profiles::savePin("4821"));
    key(69, 0, 0);
    run("lock");
    CHECK(page == PinUnlock);
    // All session commands blocked while PIN locked.
    run("ps", Status::Denied);
    run("bn", Status::Denied);
    run("bp", Status::Denied);
    run("b#", Status::Denied);
    run("fg 1", Status::Denied);
    run("kill 1", Status::Denied);
    // Disconnecting a session while locked never exposes terminal.
    finishFakeSsh(i2);
    CHECK(page == PinUnlock);
    finishFakeSsh(i1);
    CHECK(page == PinUnlock);
  } else if (name == "ssh.multi.f12bg") {
    onlineWifi();
    saveAccount("s1", "u1");
    int i1 = openFakeSsh("s1");
    key(69, 0, 0); // F12 -> Settings
    CHECK(page == Settings);
    U8G2 scr;
    draw(&scr);
    CHECK(scr.text.find(":bg") != std::string::npos);
    CHECK(scr.text.find("(1/4)") != std::string::npos);
    key(5,0,'b');key(7,0,'d');
    CHECK(page==Settings && sshSlots[i1].sess.isLive());
    run("q",Status::Confirm);key(41,0,0);
    CHECK(page==Settings && sshSlots[i1].sess.isLive());
    run("bg");
    CHECK(page == LocalShellPage && sshSlots[i1].sess.isLive());
  } else {
    return false;
  }
  return true;
}
