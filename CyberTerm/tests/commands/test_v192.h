#pragma once

static void viText(const char *text){
  SerialKeys keys;
  for(;*text;++text)keys.feed(*text,++fakeTime,Launcher::key);
  keys.tick(fakeTime+50,Launcher::key);
}
static void checkLiveKeys(Terminal &term){
  const char *keys="10j50%ddgg:bn/?\x06\x02\x1b";
  viText(keys);
  char bytes[32]{};
  auto n=term.read(bytes,sizeof bytes);
  CHECK(n==strlen(keys) && !memcmp(bytes,keys,n));
}
static bool testV192(const std::string &name){
  if(name=="vi.accounts"){
    saveAccount("alpha","a");saveAccount("beta","b");saveAccount("alpha2","c");
    run("accounts");
    viText("Gg");CHECK(row==2);viText("\x1b");CHECK(page==Accounts && row==2);
    viText("gg");CHECK(row==0);
    viText("x");key(76,0,0);viText("dj");CHECK(page==Accounts && row==0);
    viText("k");CHECK(row==0);
    viText("/ALPHA\r");CHECK(row==1);
    viText("n");CHECK(row==0);
    viText("N");CHECK(row==1);
    viText("?alpha\r");CHECK(row==0);
    viText("/dd:?");CHECK(searching && !cmdMode && !strcmp(searchField.text,"dd:?"));
    viText("\x1b");CHECK(!searching && page==Accounts && row==0);
    viText("n");CHECK(row==1);
    viText("i");CHECK(page==Address && !strcmp(alias.text,"alpha2"));
    viText("dd:?\x1b");CHECK(page==Accounts && row==1);
    viText("o");CHECK(page==Address && !host.text[0] && !alias.text[0]);
    viText("\x1b");CHECK(page==Accounts && row==1);
    viText("dd");CHECK(page==Forget && Profiles::ssh.count==3);
    viText(":");CHECK(!cmdMode && page==Forget);
    viText("\r");CHECK(page==Accounts && Profiles::ssh.count==3 && row==1);
    viText("ddn");CHECK(page==Accounts && row==1);
    viText("ddy");CHECK(page==Accounts && row==1 && Profiles::ssh.count==2);
    CHECK(Profiles::accountByAlias("alpha2")==-1 && Profiles::accountByAlias("alpha")>=0);
    viText("ddyddy");CHECK(!Profiles::ssh.count && row==0);
    viText("ddig");CHECK(page==Accounts);
    viText("o");CHECK(page==Address);
  }else if(name=="vi.wifi"){
    Profiles::Wifi w{};
    strcpy(w.name,"guest");CHECK(Profiles::wifi.put(-1,w));
    strcpy(w.name,"office");CHECK(Profiles::wifi.put(-1,w));
    run("wifi saved");viText("/guest\r");CHECK(row==1);
    viText("d");
    strcpy(w.name,"lab");CHECK(Profiles::wifi.put(-1,w));
    viText("dy");CHECK(page==SavedWifi && Profiles::wifi.count==3);
    viText("Gdd");CHECK(page==ForgetWifi);
    viText("\r");CHECK(page==SavedWifi && row==2);
    viText("ddy");CHECK(page==SavedWifi && row==1 && Profiles::network("guest")==-1);
  }else if(name=="vi.tutor"){
    run("tutor");
    viText("\rjjGgg\rlhi\x1bodd\x1b");
    CHECK(Tutor::stage==2 && Tutor::edited && Tutor::added);
    viText("dd\x1b""ddy\r:i\r");
    CHECK(Tutor::stage==3 && !Tutor::t3Unlocked && page==TutorPage);
    viText(":int\r\r\x17\r\r?ALERT\r");
    CHECK(Tutor::stage==5 && Tutor::t5MatchRow==20);
    viText("n");CHECK(Tutor::t5MatchRow==13);
    viText("N");CHECK(Tutor::t5MatchRow==20);
    viText("G\rG\r");CHECK(Tutor::stage==1);
    viText("\x0e\x0e:abc\x0e\x0e/abc\x0e");
    CHECK(Tutor::stage==6 && !Tutor::t5Searching && !Tutor::t3CmdOpen);
    viText("j\r");CHECK(page==Wireless && !Profiles::ssh.count && !Remote::starts);
  }else if(name=="vi.repeat"){
    Terminal input;
    input.begin();
    saveAccount("first");saveAccount("second","b");saveAccount("third","c");
    run("accounts");
    auto hold=[&](uint8_t usage){
      uint8_t data[8]={0,0,usage};
      input.report(0,data,8,key);
      input.tickRepeat(100,key);input.tickRepeat(550,key);input.tickRepeat(600,key);
      data[2]=0;input.report(0,data,8,key);
    };
    hold(18);CHECK(page==Address && !*alias.text);viText("\x1b");
    hold(13);CHECK(row==2);
    hold(10);CHECK(row==2);viText("\x1b");
    hold(7);CHECK(page==Accounts);
    key(69,0,0);CHECK(page==Home);
    run("accounts");viText("d");keyboardLost();viText("d");CHECK(page==Accounts);
    viText("\x1b");CHECK(page==Accounts);
    viText("dd");CHECK(page==Forget);keyboardLost();CHECK(page==Accounts);
    viText("y");CHECK(Profiles::ssh.count==3);
    run("info");viText("ddggoi?");CHECK(page==Info);
    run("key");viText("ggG");CHECK(page==KeyInfo && !Profiles::hasKey());
  }else if(name=="vi.pc"){
    CHECK(setPcMode(true));
    SerialKeys sk;
    feedPc(sk,":intro\r");CHECK(page==Intro);
    feedPc(sk,"q:help\r\x06");CHECK(page==Help && helpScroll==9);
    feedPc(sk,"\x02");CHECK(helpScroll==0);
    feedPc(sk,"/:intro\r");CHECK(helpScroll>0 && page==Help);
    U8G2 scr;draw(&scr);CHECK(scr.text.find(":intro")!=string::npos);
    feedPc(sk,"gg");CHECK(helpScroll==0);
    feedPc(sk,"q:accounts\r");
    saveAccount("pc");
    feedPc(sk,"dddddd");CHECK(page==Forget && Profiles::ssh.count==1);
    feedPc(sk,"n");CHECK(page==Accounts && Profiles::ssh.count==1);
    feedPc(sk,"/pc\r");CHECK(page==Accounts && !searching && !cmdMode);
    CHECK(drainPc().find("/pc")!=std::string::npos);
  }else if(name=="vi.files"){
    sdSetupHome();
    CT::Storage::simPut("cyberterm/a.log","first");
    CT::Storage::simPut("cyberterm/b.log","second");
    run("sd ~");
    viText("/b.log\r");CHECK(!strcmp(sdEntries[sdRow].name,"b.log"));
    viText("dd");CHECK(page==SdDeleteConfirm);
    CT::Storage::simPut("cyberterm/b.log","replacement");
    viText("y");CHECK(page==SdBrowser && CT::Storage::sim().files.count("cyberterm/b.log")==1);
    std::string text(4093,'a');text+="\nHIT-here\nmore\nHIT-again\n";
    CT::Storage::simPut("cyberterm/test.log",text.c_str());
    run("view ~/test.log");
    viText("/hit-here\r");CHECK(viewSearchPos==4094);
    viText("gg?HIT\r");CHECK(viewSearchPos>4094);
    viText("n");CHECK(viewSearchPos==4094);
    viText("N");CHECK(viewSearchPos>4094);
    viText("dd");CHECK(page==SdViewer);
    viText("gg\x06");CHECK(viewOffset>0);
    viText("\x02");CHECK(viewOffset==0);
  }else if(name=="vi.backups"){
    sdSetupHome();
    for(const char *file:{"one","two"}){
      run(std::string("save ")+file,Status::Confirm);
      typePass("test1234");typePass("test1234");
    }
    run("sd ~");CHECK(page==SdBrowser && sdCount==1 && sdEntries[0].isDir);
    run("load");CHECK(page==BackupListPage && backupCount==2);
    viText("q");CHECK(page==SdBrowser && sdCount==1 && sdEntries[0].isDir);
    viText("q");CHECK(page==Home);
    run("load");CHECK(page==BackupListPage && backupCount==2);
    viText("?one\r");CHECK(!strcmp(sdEntries[backupRow].name,"one.ctbak"));
    viText("\r");CHECK(page==BackupLoadPage);
    viText("dd:?\x1b");CHECK(page==BackupListPage && !secret.text[0]);
    viText("ddn");CHECK(page==BackupListPage && backupCount==2);
    viText("ddy");CHECK(page==BackupListPage && backupCount==1);
    CHECK(!strcmp(sdEntries[backupRow].name,"two.ctbak"));
    viText("ddy");CHECK(page==Home && !backupCount);
  }else if(name=="vi.terminals"){
    Terminal tty;
    tty.begin();attachLocalTerminal(&tty);run("tty");
    // HID normally falls through to Terminal::press on the USB TTY.
    for(char c:std::string("10j50%ddgg:bn/?"))CHECK(!key(0,0,c));
    for(int i=0;i<60;i++)tty.receive(i%10?"line\r\n":"mark\r\n",6);
    key(75,2,0);viText("10G");CHECK(tty.scrollOffset()==tty.scrollTotal()-9);
    viText("50%");CHECK(tty.scrollOffset()==(tty.scrollTotal()+1)/2);
    viText("gg/mark\r");CHECK(tty.searchCount()==6);
    int first=tty.searchPos();viText("n");CHECK(tty.searchPos()==first+1);
    viText("N");CHECK(tty.searchPos()==first);
    viText("G?mark\r");CHECK(tty.searchPos()==6);
    viText("n");CHECK(tty.searchPos()==5);
    viText("q");CHECK(!tty.inScrollMode() && !tty.pending());
    page=Home;onlineWifi();saveAccount("live");
    int slot=openFakeSsh("live");checkLiveKeys(*remote);
    key(69,0,0);viText(":accounts\rdd");
    CHECK(page==Accounts && Profiles::ssh.count==1 && sshSlots[slot].sess.isLive());
    viText(":kill all\r");CHECK(page==SessionConfirm);
    viText("n");CHECK(page==Accounts && sshSlots[slot].sess.isLive());
    run("b 1");key(69,0,0);viText(":q!\r");CHECK(page==SessionConfirm);
    finishFakeSsh(slot);CHECK(page!=SessionConfirm && !remote);
  }else return false;
  return true;
}
