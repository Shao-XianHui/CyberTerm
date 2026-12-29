#pragma once
// V2.2 Interaction Refinement & passwd contract verification (I01..I16 + I08a).
static bool testV22(const string &name){
  namespace S=CT::Storage;
  namespace H=CT::History;
  auto sh=[](const char *s){return execShellLine(s);};

  if(name=="v22.isolation"){
    // Cross-mode execution is strictly rejected in both Vi and Shell.
    for(auto cmd:{"ls","cd /","pwd","mkdir /connections/a","touch /connections/a","cat /proc/version",
                  "cp /connections/a /connections/b","mv /connections/a /connections/b","rm /connections/a",
                  "ed /connections/a","ps","fg 1","kill 1","exit","clear","cls","passwd","uname",
                  "ssh-keygen","ssh-copy-id lab","ping 1.1.1.1","scp /mnt/sd/a lab:/tmp/a"}){
      CHECK(execCommand(cmd).status==Status::Denied);
    }
    // Legacy commands blocked in Vi with explicit migration hint.
    auto rCt=execCommand("ct");CHECK(rCt.status==Status::Denied && strstr(rCt.message,"cd /"));
    auto rSd=execCommand("sd");CHECK(rSd.status==Status::Denied && strstr(rSd.message,"cd /mnt/sd"));
    auto rSdrm=execCommand("sdrm x");CHECK(rSdrm.status==Status::Denied && strstr(rSdrm.message,"rm /mnt/sd/"));

    run("shell");
    // Leading colon rejected in Shell.
    CHECK(sh(":lock").status==Status::Denied);
    CHECK(sh(":help").status==Status::Denied);
    CHECK(sh(":q").status==Status::Denied);
    // Vi-only commands and Vi-only aliases rejected in Shell.
    for(auto cmd:{"q","quit","q!","home","ho","tty","shell","sh","accounts","intro",
                  "language","key","sound","set","view","source","save","backup","load","restore",
                  "scroll","bt","wifi","tutor","vimtutor","clock","sleep","reboot","lock","pin",
                  "alias","b","bn","bp","b#","add","new","del","connect","h","?","i","in"}){
      CHECK(sh(cmd).status==Status::Denied);
    }
    // Shell prefix abbreviations disabled (exact name or explicit Shell alias only).
    for(auto abbrev:{"ve","pw","ca","he","ex","pa","hi","un","in","ho"}){
      auto r=sh(abbrev);
      CHECK(r.status==Status::Unknown || r.status==Status::Denied);
      CHECK(!r.ok());
    }
    // Legacy commands blocked in Shell with explicit migration hint.
    CHECK(sh("ct").status==Status::Denied && strstr(sh("ct").message,"cd /"));
    CHECK(sh("sd").status==Status::Denied && strstr(sh("sd").message,"cd /mnt/sd"));
    CHECK(sh("sdrm x").status==Status::Denied && strstr(sh("sdrm x").message,"rm /mnt/sd/"));
    // Unknown command in Shell points to 'help' without leading ':'.
    auto unk=sh("nosuch");
    CHECK(unk.status==Status::Unknown && unk.message && !strstr(unk.message,":help"));
    CHECK(sh("exit").ok() && page==Home);
    return true;
  }

  if(name=="v22.help"){
    for(auto locale:{"language en_US","language zh_CN"}){
      run(locale);
      // Vi :help opens device Help Buffer; PC does NOT dump full help.
      CHECK(setPcMode(true));
      SerialKeys sk;
      feedPc(sk,":help\r");
      string pcOut=drainPc();
      CHECK(page==Help && pcOut.find(":accounts")==string::npos && pcOut.find("NORMAL")==string::npos);
      // Vi :help must NOT list Shell-only commands.
      U8G2 scr;
      bool sawAccounts=false,sawLs=false,sawPasswd=false,sawCat=false;
      for(int i=0;i<80;++i){
        scr.clearBuffer();draw(&scr);
        if(scr.text.find(":accounts")!=string::npos)sawAccounts=true;
        if(scr.text.find("ls [")!=string::npos)sawLs=true;
        if(scr.text.find("passwd")!=string::npos)sawPasswd=true;
        if(scr.text.find("cat <")!=string::npos)sawCat=true;
        key(81,0,0);
      }
      CHECK(sawAccounts && !sawLs && !sawPasswd && !sawCat);
      key(20,0,'q');CHECK(page==Home);

      // Shell help prints only Shell commands, no leading ':', no Vi-only commands, synced to PC.
      feedPc(sk,":shell\r");drainPc();
      CHECK(page==LocalShellPage);
      feedPc(sk,"help\r");
      string shPc=drainPc();
      CHECK(page==LocalShellPage); // Never opens Page::Help!
      CHECK(shPc.find(CT_TEXT(ShellHelpHeader))!=string::npos);
      CHECK(shPc.find("passwd")!=string::npos && shPc.find("exit")!=string::npos && shPc.find("ls [")!=string::npos);
      CHECK(shPc.find(":accounts")==string::npos && shPc.find(":pin")==string::npos && shPc.find(":set ")==string::npos);
      CHECK(shPc.find("\n:")==string::npos);
      // Unknown args to help return usage error (never silently ignored).
      CHECK(sh("help bogus").status==Status::Invalid);
      feedPc(sk,"exit\r");drainPc();
      CHECK(setPcMode(false));
    }
    return true;
  }

  if(name=="v22.man"){
    for(auto locale:{"language en_US","language zh_CN"}){
      run(locale);
      // Vi :man supports exact Vi command, Vi alias, and optional single leading ':'.
      CHECK(setPcMode(true));
      SerialKeys sk;
      feedPc(sk,":man :ssh\r");
      string pcVi=drainPc();
      CHECK(page==Help && pcVi.find("DESCRIPTION")==string::npos && pcVi.find("SYNOPSIS")==string::npos);
      key(20,0,'q');CHECK(page==Home);
      run("man :?");CHECK(page==Help);key(20,0,'q');
      run("man man");CHECK(page==Help);key(20,0,'q');
      run("man ::ssh",Status::Unknown);
      run("man he",Status::Unknown);
      run("man ls",Status::Denied);
      run("man passwd",Status::Denied);
      run("man sd",Status::Denied);

      // Shell man is an interactive terminal pager on LocalShellPage, synced on screen + PC.
      feedPc(sk,":shell\rcd /proc\r");drainPc();
      CHECK(sh("man").ok() && page==LocalShellPage && !shellPager.active());
      CHECK(sh("man lock").status==Status::Denied);
      CHECK(sh("man q").status==Status::Denied);
      CHECK(sh("man h").status==Status::Denied);
      CHECK(sh("man connect").status==Status::Denied);
      CHECK(sh("man :ssh").status==Status::Denied);
      CHECK(sh("man sd").status==Status::Denied);
      CHECK(sh("man he").status==Status::Unknown);
      drainPc();

      // Open man ssh in Shell pager -> stays on LocalShellPage, never switches to Page::Help!
      feedPc(sk,"man ssh\r");
      string pg=drainPc();
      CHECK(page==LocalShellPage && shellPager.active());
      CHECK(pg.find("ssh")!=string::npos && pg.find("-- man ssh")!=string::npos);
      CHECK(shellScreenText().find("-- man ssh")!=string::npos);
      // Navigate: Space/Enter/j/k/b/g/G, search '/', n/N, cancel search without executing!
      feedPc(sk," ");drainPc();
      feedPc(sk,"b");drainPc();
      feedPc(sk,"j");drainPc();
      feedPc(sk,"k");drainPc();
      feedPc(sk,"/ssh\r");
      string sr=drainPc();
      CHECK(shellPager.active() && sr.find("ssh")!=string::npos);
      feedPc(sk,"nN");drainPc();
      // Cancel search with Esc: must NOT execute search text as a shell command!
      feedPc(sk,"/exit\x1b");
      fakeTime+=50;sk.tick(fakeTime,Launcher::key);
      drainPc();
      CHECK(page==LocalShellPage && shellPager.active());
      // Exit pager with q -> restores cwd (/proc) and Shell prompt on both ends.
      feedPc(sk,"q");
      string ex=drainPc();
      CHECK(page==LocalShellPage && !shellPager.active() && ex.find("ct:/proc> ")!=string::npos);
      CHECK(!strcmp(sh("pwd").message,"/proc"));

      // man man & man passwd & man cls work and Ctrl+C exits cleanly.
      for(auto topic:{"man","passwd","clear","cls"}){
        CHECK(sh((string("man ")+topic).c_str()).ok() && shellPager.active() && page==LocalShellPage);
        key(6,0x01,0); // Ctrl+C
        CHECK(!shellPager.active() && page==LocalShellPage);
      }
      feedPc(sk,"exit\r");drainPc();
      CHECK(setPcMode(false));
    }
    // Machine protocol & script reject interactive man.
    CHECK(setPcMode(true,PcOutput::Protocol));
    run("man ssh",Status::Denied);
    CHECK(setPcMode(false));
    sdSetupHome();S::simPut("cyberterm/m.ct","man ssh\n");
    run("source /mnt/sd/cyberterm/m.ct",Status::Invalid);
    return true;
  }

  if(name=="v22.passwd" || name=="passwd"){
    // I08a: Full formal passwd contract.
    sdSetupHome();onlineWifi();saveAccount("lab");
    // 1. Vi, Script, Machine protocol all reject passwd.
    CHECK(execCommand("passwd").status==Status::Denied);
    S::simPut("cyberterm/p.ct","passwd\n");
    CHECK(execCommand("source /mnt/sd/cyberterm/p.ct").status==Status::Invalid);
    CHECK(setPcMode(true,PcOutput::Protocol));
    run("shell");
    CHECK(sh("passwd").status==Status::Denied && !shellPasswd.active());
    CHECK(sh("exit").ok());
    CHECK(setPcMode(false));

    // 2. First-time PIN setup via Shell passwd with PC human attached (masked on both ends).
    CHECK(setPcMode(true,PcOutput::Human));
    SerialKeys sk;
    feedPc(sk,":shell\rcd /connections\r");drainPc();
    // Passing argument is rejected, masked during edit, never echoed in plaintext, never recorded!
    feedPc(sk,"passwd 1234");
    string typed=drainPc();
    CHECK(typed.find("1234")==string::npos && typed.find("****")!=string::npos);
    feedPc(sk,"\r");
    string argErr=drainPc();
    CHECK(argErr.find("1234")==string::npos && argErr.find("ERR:")!=string::npos);
    CHECK(!Profiles::hasPin());

    // First-time set: New PIN -> Confirm -> silent success -> original cwd prompt!
    feedPc(sk,"passwd\r");
    string p1=drainPc();
    CHECK(shellPasswd.active() && p1.find(CT_TEXT(ShellPasswdNew))!=string::npos);
    feedPc(sk,"4821");
    string m1=drainPc();
    CHECK(m1.find("4821")==string::npos && m1.find("****")!=string::npos);
    CHECK(shellScreenText().find("4821")==string::npos);
    feedPc(sk,"\r");
    string p2=drainPc();
    CHECK(p2.find(CT_TEXT(ShellPasswdConfirm))!=string::npos);
    feedPc(sk,"4821\r");
    string done=drainPc();
    CHECK(!shellPasswd.active() && page==LocalShellPage);
    CHECK(done.find("4821")==string::npos && done.find("ERR:")==string::npos && done.find("OK")==string::npos);
    CHECK(done.find("ct:/connections> ")!=string::npos);
    CHECK(Profiles::hasPin() && Profiles::verifyPin("4821"));
    // Survives reboot!
    Profiles::begin();
    CHECK(Profiles::hasPin() && Profiles::verifyPin("4821"));

    // 3. Change PIN: wrong old PIN preserves old PIN and increments shared cooldown.
    for(int attempt=0;attempt<3;++attempt){
      feedPc(sk,"passwd\r");
      CHECK(drainPc().find(CT_TEXT(ShellPasswdCurrent))!=string::npos);
      feedPc(sk,"0000\r");
      string err=drainPc();
      CHECK(!shellPasswd.active() && err.find("0000")==string::npos && err.find("ERR:")!=string::npos);
      CHECK(Profiles::verifyPin("4821"));
    }
    // Cooldown now active across passwd AND PinUnlock!
    CHECK(pinLockUntil!=0);
    CHECK(sh("passwd").status==Status::Denied && !shellPasswd.active());
    fakeTime+=6000;poll();

    // 4. Invalid new PIN (empty / short / non-digit) & mismatch & cancel & save failure preserve old PIN.
    feedPc(sk,"passwd\r4821\r\r");drainPc(); // empty does NOT disable PIN!
    CHECK(!shellPasswd.active() && Profiles::hasPin() && Profiles::verifyPin("4821"));
    feedPc(sk,"passwd\r4821\r123\r");drainPc();
    CHECK(!shellPasswd.active() && Profiles::verifyPin("4821"));
    feedPc(sk,"passwd\r4821\r5678\r9999\r");drainPc();
    CHECK(!shellPasswd.active() && Profiles::verifyPin("4821"));
    feedPc(sk,"passwd\r4821\r5678\r56\x03");drainPc(); // Ctrl+C cancel
    CHECK(!shellPasswd.active() && Profiles::verifyPin("4821") && !*shellPasswd.draft);
    Profiles::db.failWrite=true;
    feedPc(sk,"passwd\r4821\r5678\r5678\r");
    string failOut=drainPc();
    Profiles::db.failWrite=false;
    CHECK(failOut.find("ERR:")!=string::npos && Profiles::verifyPin("4821"));

    // 5. Valid change with an active background SSH session: does NOT lock, exit Shell, or kill SSH!
    int slot=openFakeSsh("lab");
    key(69,0,0);run("bg");CHECK(page==LocalShellPage && sshSlots[slot].sess.isLive());
    drainPc();
    feedPc(sk,"passwd\r4821\r9012\r9012\r");
    string okOut=drainPc();
    CHECK(!shellPasswd.active() && page==LocalShellPage && sshSlots[slot].sess.isLive());
    CHECK(okOut.find("9012")==string::npos && okOut.find("4821")==string::npos && okOut.find("ERR:")==string::npos);
    CHECK(Profiles::verifyPin("9012") && !Profiles::verifyPin("4821"));
    Profiles::begin();
    CHECK(Profiles::verifyPin("9012") && !Profiles::verifyPin("4821"));

    // History never contains passwd or any PIN.
    for(int i=0;i<H::count();++i){
      const char *e=H::at(i);
      CHECK(!strstr(e,"passwd") && !strstr(e,"4821") && !strstr(e,"9012") && !strstr(e,"1234"));
    }

    // 6. Remote SSH passes 'passwd\r' verbatim without triggering local passwd!
    CHECK(sh("fg 1").ok() && page==Shell);
    feedPc(sk,"passwd\r");
    char rem[32]{};
    size_t got=remote->read(rem,sizeof rem);
    CHECK(got==7 && !memcmp(rem,"passwd\r",7) && !shellPasswd.active() && page==Shell);
    finishFakeSsh(slot);
    CHECK(setPcMode(false));
    return true;
  }

  if(name=="v22.ls" || name=="ls"){
    sdSetupHome();saveAccount("alpha");
    S::simPut("docs/readme.txt","hi");
    run("shell");
    CHECK(!strcmp(sh("pwd").message,"/"));
    CHECK(sh("ls").ok() && shellScreenText().find("connections/")!=string::npos);
    // ls [path] must NOT mutate cwd!
    CHECK(sh("ls /connections").ok() && shellScreenText().find("alpha")!=string::npos);
    CHECK(!strcmp(sh("pwd").message,"/"));
    CHECK(sh("ls /connections/alpha").ok() && !strcmp(sh("pwd").message,"/"));
    CHECK(sh("ls /mnt/sd/docs").ok() && shellScreenText().find("readme.txt")!=string::npos);
    CHECK(!strcmp(sh("pwd").message,"/"));
    CHECK(sh("ls /mnt/sd/docs/readme.txt").ok() && !strcmp(sh("pwd").message,"/"));
    CHECK(sh("ls /dev").ok() && shellScreenText().find("temperature")!=string::npos);
    CHECK(sh("ls /dev/temperature").ok());
    CHECK(sh("ls /proc/uptime").ok());
    CHECK(sh("ls /proc/missing").status==Status::Failed);
    CHECK(sh("ls /mnt/sd/docs/readme.txt/").status==Status::Failed);
    CHECK(!strcmp(sh("pwd").message,"/"));
    S::sim().inserted=false;S::unmount();
    CHECK(sh("ls /mnt/sd").status==Status::Failed);
    return true;
  }

  if(name=="v22.tab"){
    sdSetupHome();saveAccount("alpha");
    // Vi Tab only completes Vi commands & Vi :man targets.
    cmdMode=true;cmdField.set("acc");key(43,0,0);
    CHECK(!strcmp(cmdField.text,"accounts "));
    cmdField.set("passw");key(43,0,0);
    CHECK(!strcmp(cmdField.text,"passw")); // Shell-only not completed in Vi!
    cmdField.set("man passw");key(43,0,0);
    CHECK(!strcmp(cmdField.text,"man passw"));
    cmdField.set("man acc");key(43,0,0);
    CHECK(!strcmp(cmdField.text,"man accounts "));
    cmdField.set("sd");key(43,0,0);
    CHECK(!strcmp(cmdField.text,"sd")); // legacy blocked hidden
    key(41,0,0);

    // Shell Tab only completes Shell commands, Shell man targets, and ls [path].
    run("shell");
    auto tab=[](const char *s){shellField.set(s);key(43,0,0);return string(shellField.text);};
    CHECK(tab("passw")=="passwd ");
    CHECK(tab("man passw")=="man passwd ");
    CHECK(tab("acc")=="acc"); // Vi-only not completed in Shell!
    CHECK(tab("man acc")=="man acc");
    CHECK(tab(":ver")==":ver"); // No leading ':' completion in Shell!
    CHECK(tab("ls /con")=="ls /connections/");
    CHECK(tab("ls /connections/al")=="ls /connections/alpha ");
    CHECK(tab("passwd a")=="passwd a"); // No args completion for passwd
    return true;
  }

  if(name=="v22.history"){
    sdSetupHome();
    H::begin(fakeTime);
    // Record Vi and Shell entries independently.
    run("info");page=Home;run("version");page=Home;
    run("shell");
    CHECK(sh("pwd").ok() && sh("ls").ok());
    CHECK(H::count(H::Mode::Vi)==3 && H::count(H::Mode::Shell)==2);
    CHECK(!strcmp(H::at(H::Mode::Vi,0),"shell") && !strcmp(H::at(H::Mode::Vi,1),"version"));
    CHECK(!strcmp(H::at(H::Mode::Shell,0),"ls") && !strcmp(H::at(H::Mode::Shell,1),"pwd"));

    // Shell Up/Down recalls ONLY Shell entries!
    key(82,0,0);CHECK(!strcmp(shellField.text,"ls"));
    key(82,0,0);CHECK(!strcmp(shellField.text,"pwd"));
    key(82,0,0);CHECK(!strcmp(shellField.text,"pwd")); // does not cross into Vi!
    key(81,0,0);key(81,0,0);CHECK(!shellField.text[0]);

    // Persist CTH2 to SD and reload cleanly.
    fakeTime+=H::SaveDelay+H::ProbeDelay;poll();
    CHECK(S::sim().files.count("cyberterm/.history"));
    CHECK(!memcmp(S::sim().files["cyberterm/.history"].data(),"CTH2",4));
    H::begin(fakeTime);fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count(H::Mode::Vi)==3 && H::count(H::Mode::Shell)==2);

    // Clearing Shell history clears ONLY Shell (RAM + SD), preserving Vi history!
    CHECK(sh("history -c").status==Status::Confirm && page==HistoryConfirm);
    viText("y");
    CHECK(page==LocalShellPage && H::count(H::Mode::Shell)==0 && H::count(H::Mode::Vi)==3);
    H::begin(fakeTime);fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count(H::Mode::Shell)==0 && H::count(H::Mode::Vi)==3);

    // Vi Up/Down recalls ONLY Vi entries!
    CHECK(sh("exit").ok() && page==Home);
    key(0,0,':');key(82,0,0);CHECK(!strcmp(cmdField.text,"shell"));
    key(82,0,0);CHECK(!strcmp(cmdField.text,"version"));
    key(41,0,0);

    // Clearing Vi history clears ONLY Vi!
    run("history -c",Status::Confirm);viText("y");
    CHECK(page==Home && H::count(H::Mode::Vi)==0 && H::count(H::Mode::Shell)==1); // "exit" was recorded in Shell

    // Legacy CTH1 snapshot on SD is cleanly reset without guessing mode ownership!
    string payload("pwd\0info\0",9);
    string legacy=string("CTH1\0\0\0\0",8)+payload;
    uint32_t h=2166136261u;
    for(size_t i=8;i<legacy.size();++i)h=(h^uint8_t(legacy[i]))*16777619u;
    for(int i=0;i<4;++i)legacy[4+i]=char(h>>(8*i));
    S::sim().files["cyberterm/.history"]=legacy;
    H::begin(fakeTime);fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count()==0);
    return true;
  }

  if(name=="v22.pc.sync"){
    sdSetupHome();onlineWifi();
    for(auto s:{"s1","s2","s3","s4"})saveAccount(s,s);
    // 1. PC detach does NOT kill BLE-continuable Shell; active passwd is scrubbed on detach.
    CHECK(setPcMode(true));
    run("shell");drainPc();
    CHECK(sh("cd /proc").ok());
    CHECK(setPcMode(false));
    CHECK(page==LocalShellPage && !strcmp(sh("pwd").message,"/proc"));
    // Re-attach PC while in Shell: finite prompt sync without history replay; PIN gate enforced!
    CHECK(Profiles::savePin("4821"));
    CHECK(setPcMode(true));
    CHECK(page==PinUnlock && drainPc()=="PIN: ");
    SerialKeys sk;
    feedPc(sk,"4821\r");
    string synced=drainPc();
    CHECK(page==LocalShellPage && synced.find("ct:/proc> ")!=string::npos);
    // Mid-passwd PC detach cancels passwd and scrubs draft!
    CHECK(sh("passwd").ok() && shellPasswd.active());
    feedPc(sk,"4821");drainPc();
    CHECK(setPcMode(false));
    CHECK(page==LocalShellPage && !shellPasswd.active() && !*shellPasswd.draft);

    // 2. I15: 4 parallel SSH sessions + 100x help/man/exit without leaks or stuck input!
    CHECK(sh("exit").ok());
    int slots[4]{};
    int idx=0;
    for(auto s:{"s1","s2","s3","s4"})slots[idx++]=openFakeSsh(s);
    key(69,0,0);run("home");run("shell");CHECK(page==LocalShellPage);
    int buffers=liveBuffers;
    for(int r=0;r<100;++r){
      CHECK(sh("help").ok());
      CHECK(sh("man ssh").ok() && shellPager.active());
      key(20,0,'q');
      CHECK(!shellPager.active() && page==LocalShellPage);
      CHECK(sh("exit").ok() && page==Home);
      run("shell");CHECK(page==LocalShellPage);
    }
    CHECK(liveBuffers==buffers);
    for(int i=0;i<4;++i)CHECK(sshSlots[slots[i]].sess.isLive());
    return true;
  }

  if(name=="v22.cd"){
    auto pwd=[&](){return string(sh("pwd").message);};
    // 1. Default Local Shell session starts at "/": bare cd returns to initial dir, cd - fails before any move.
    run("shell");CHECK(page==LocalShellPage && pwd()=="/");
    auto noPrev=sh("cd -");
    CHECK(noPrev.status==Status::Failed && noPrev.message && !strcmp(noPrev.message,CT_TEXT(NoPreviousDir)));
    CHECK(pwd()=="/");
    auto bareAtInit=sh("cd");
    CHECK(bareAtInit.ok() && !bareAtInit.message && pwd()=="/");
    CHECK(sh("cd   ").ok() && pwd()=="/");
    // Bare cd to the same directory must not pollute previous directory.
    CHECK(sh("cd -").status==Status::Failed && pwd()=="/");

    // 2. Normal cd <path>, empty cd back to initial dir, cd - toggle, and error preservation.
    CHECK(sh("cd /connections").ok() && pwd()=="/connections");
    CHECK(sh("mkdir work").ok() && sh("cd work").ok() && pwd()=="/connections/work");
    CHECK(sh("cd").ok() && pwd()=="/");
    CHECK(sh("cd -").ok() && pwd()=="/connections/work");
    CHECK(sh("cd -").ok() && pwd()=="/");
    // Invalid paths and extra args must fail cleanly without changing cwd or prevDir.
    CHECK(sh("cd /missing").status==Status::Failed && pwd()=="/");
    CHECK(sh("cd /proc/version").status==Status::Failed && pwd()=="/");
    CHECK(sh("cd / /proc").status==Status::Invalid && pwd()=="/");
    CHECK(sh("cd -").ok() && pwd()=="/connections/work");

    // 3. cd ~ goes to /mnt/sd/cyberterm (fails cleanly without SD), literal "./-" works, stale prevDir fails cleanly.
    CHECK(sh("cd ~").status==Status::Failed && pwd()=="/connections/work");
    sdSetupHome();
    S::simMkdir("-");
    CHECK(sh("cd ~").ok() && pwd()=="/mnt/sd/cyberterm");
    CHECK(sh("cd -").ok() && pwd()=="/connections/work");
    CHECK(sh("cd /mnt/sd").ok() && pwd()=="/mnt/sd");
    CHECK(sh("cd ./-").ok() && pwd()=="/mnt/sd/-");
    CHECK(sh("cd -").ok() && pwd()=="/mnt/sd");
    // Unmounting SD makes prevDir (/mnt/sd/-) unavailable: cd - must fail explicitly without silent switch.
    CHECK(sh("cd /proc").ok() && pwd()=="/proc");
    CHECK(sh("cd /mnt/sd/-").ok() && sh("cd /proc").ok());
    S::sim().inserted=false;S::unmount();
    CHECK(sh("cd -").status==Status::Failed && pwd()=="/proc");
    CHECK(sh("cd").ok() && pwd()=="/");

    // 4. Vi mode strictly rejects :cd variants without touching Local Shell directory state.
    CHECK(sh("cd /connections/work").ok() && sh("exit").ok() && page==Home);
    for(auto cmd:{"cd","cd /","cd -","cd ~"}){
      CHECK(execCommand(cmd).status==Status::Denied);
    }
    run("shell");CHECK(pwd()=="/connections/work");

    // 5. Multiple SSH sessions + disconnect/reconnect: raw passthrough preserved, zero cross-session pollution.
    CHECK(sh("exit").ok());
    onlineWifi();
    saveAccount("s1","u1");saveAccount("s2","u2");
    int i1=openFakeSsh("s1");
    int i2=openFakeSsh("s2");
    CHECK(page==Shell && fgSlot==i2);
    int rid2=sshSlots[i2].sess.remoteId;
    Remote::fakeSlots[rid2].tx.clear();
    key(6,0,'c');key(7,0,'d');key(40,0,'\r');
    poll();
    string sent2(Remote::fakeSlots[rid2].tx.begin(),Remote::fakeSlots[rid2].tx.end());
    CHECK(sent2=="cd\r");
    run("b 1");CHECK(page==Shell && fgSlot==i1);
    int rid1=sshSlots[i1].sess.remoteId;
    Remote::fakeSlots[rid1].tx.clear();
    key(6,0,'c');key(7,0,'d');key(44,0,' ');key(45,0,'-');key(40,0,'\r');
    poll();
    string sent1(Remote::fakeSlots[rid1].tx.begin(),Remote::fakeSlots[rid1].tx.end());
    CHECK(sent1=="cd -\r");
    // Disconnect and reconnect s1 -> Local Shell cwd/init/prev stay intact.
    finishFakeSsh(i1);
    int i1b=openFakeSsh("s1");
    CHECK(sshSlots[i1b].sess.isLive() && sshSlots[i2].sess.isLive());
    key(69,0,0);run("bg");CHECK(page==LocalShellPage);
    CHECK(pwd()=="/connections/work");
    CHECK(sh("cd").ok() && pwd()=="/");
    CHECK(sh("cd -").ok() && pwd()=="/connections/work");
    // Clean up SSH sessions for next check.
    CHECK(sh("kill all").status==Status::Confirm);key(28,0,'y');
    finishFakeSsh(i1b);finishFakeSsh(i2);
    CHECK(!Remote::anyActive());

    // 6. Local TTY (page==Cable) preserves raw USB CDC passthrough (Launcher::key returns false).
    CHECK(sh("exit").ok() && page==Home);
    run("tty");CHECK(page==Cable);
    CHECK(!key(6,0,'c') && !key(7,0,'d') && !key(40,0,'\r'));
    key(69,0,0);run("home");CHECK(page==Home);

    // 7. Fresh Local Shell session launched from a non-root VFS directory records that directory as initial dir.
    run("accounts");CHECK(page==Accounts && ctDir==0);
    // Open "work" folder in Accounts (ctDir becomes work), then launch a fresh Local Shell session.
    viText("l");CHECK(ctDir>0);
    shellStarted=false;
    run("shell");CHECK(page==LocalShellPage && pwd()=="/connections/work");
    CHECK(sh("cd -").status==Status::Failed && pwd()=="/connections/work");
    CHECK(sh("cd /proc").ok() && pwd()=="/proc");
    CHECK(sh("cd").ok() && pwd()=="/connections/work");
    // Deleting the recorded initial dir causes empty cd to fail explicitly without silent switch.
    CHECK(sh("cd /").ok() && sh("rm /connections/work").status==Status::Confirm);
    viText("y");CHECK(page==LocalShellPage && pwd()=="/");
    CHECK(sh("cd").status==Status::Failed && pwd()=="/");

    // 8. Bilingual PC human terminal prompt sync + manual coverage.
    CHECK(sh("exit").ok() && page==Home);
    for(auto locale:{"language en_US","language zh_CN"}){
      run(locale);
      CHECK(setPcMode(true));
      SerialKeys sk;
      shellStarted=false;
      feedPc(sk,":shell\r");drainPc();
      feedPc(sk,"cd -\r");
      string errOut=drainPc();
      CHECK(errOut.find("ERR: ")!=string::npos && errOut.find(CT_TEXT(NoPreviousDir))!=string::npos);
      feedPc(sk,"cd /proc\r");
      CHECK(drainPc().find("ct:/proc> ")!=string::npos);
      feedPc(sk,"cd\r");
      string out=drainPc();
      CHECK(out.find("ct:/> ")!=string::npos && out.find("OK")==string::npos);
      feedPc(sk,"cd -\r");
      string backOut=drainPc();
      CHECK(backOut.find("ct:/proc> ")!=string::npos && backOut.find("OK")==string::npos);
      CHECK(sh("man cd").ok() && shellPager.active());
      key(20,0,'q');CHECK(!shellPager.active());
      feedPc(sk,"cd /\r");drainPc();
      feedPc(sk,"exit\r");drainPc();
      CHECK(setPcMode(false));
    }
    return true;
  }

  if(name=="exit" || name=="clear" || name=="cls"){
    run("shell");CHECK(page==LocalShellPage);
    if(name=="exit"){
      CHECK(sh("exit").ok() && page==Home);
    }else{
      CHECK(sh(name.c_str()).ok() && page==LocalShellPage);
      CHECK(sh("exit").ok() && page==Home);
    }
    return true;
  }

  return false;
}
