#pragma once
static bool testObjects(const string &name){
  namespace T=CT::Tree;
  namespace S=CT::Storage;
  if(name=="ct" || name=="cd" || name=="pwd"){
    run("ct");CHECK(!strcmp(execCommand("pwd").message,"/"));run("cd /connections");CHECK(page==Accounts);
    run("mkdir work");run("cd WORK");
    CHECK(!strcmp(execCommand("pwd").message,"/connections/work"));
    run("cd missing",Status::Failed);CHECK(ctDir==1);
    run("cd /");CHECK(!ctDir);
  }else if(name=="objects.shell"){
    sdSetupHome();saveAccount("box");run("shell");CHECK(execShellLine("cd /connections").ok());
    auto sh=[](const char *s){return execShellLine(s);};
    CHECK(sh("mkdir work").ok() && sh("mv box work").ok());
    CHECK(sh("rm box").status==Status::Failed);
    CHECK(sh("cd work").ok() && !strcmp(sh("pwd").message,"/connections/work"));
    CHECK(sh("ls").ok() && shellScreenText().find("box")!=string::npos);
    CHECK(sh("sd").ok() && !strcmp(sh("pwd").message,"/mnt/sd") && sh("mkdir work").ok());
    CHECK(sh("cd work").ok() && sh("touch box").ok());
    CHECK(sh("mv box \"file one\"").ok() && sh("mv \"file one\" box").ok());
    CHECK(!sh("mv \"box broken").ok() && !sh("rm box/").ok());
    CHECK(sh("add denied").status==Status::Denied);
    CHECK(sh("rm box").status==Status::Confirm && page==SdDeleteConfirm);
    S::unmount();viText("y");CHECK(S::sim().files.count("work/box"));
    CHECK(!strcmp(sh("pwd").message,"/mnt"));
    CHECK(sh("cd /mnt/sd/work").ok() && sh("rm box").status==Status::Confirm);viText("y");
    CHECK(!S::sim().files.count("work/box") && Profiles::ssh.count==1);
    CHECK(sh("exit").ok() && page==Home);
    run("shell");CHECK(!strcmp(sh("pwd").message,"/mnt/sd/work"));
    viText("\x04");CHECK(page==Home);run("shell");
    CHECK(sh("cd /connections/work").ok());
    CHECK(sh("rm box").status==Status::Confirm);viText("n");CHECK(Profiles::ssh.count==1);
    CHECK(sh("rm box").status==Status::Confirm);
    CHECK(T::remove(17)==T::Error::Ok);saveAccount("new");viText("y");
    CHECK(Profiles::accountByAlias("new")==0);
  }else if(name=="objects.count"){
    run("cd /connections");for(int i=0;i<12;i++)run("mkdir g"+std::to_string(i));
    run("cd /connections");viText("10j");CHECK(row==10);
    viText("10k");CHECK(row==0);
    viText("10G");CHECK(row==9);
    viText("50%");CHECK(row==5);
    viText("9999j");CHECK(row==11);
    viText("101%");CHECK(row==11);
    viText("99999");CHECK(strstr(hint,"9999"));
    viText("10dd");CHECK(page==Accounts && T::groups()==12);
    viText("10i3o");CHECK(page==Accounts);
    viText("23");U8G2 screen;draw(&screen);CHECK(screen.text.find("23")!=string::npos);
    viText("\x1b");CHECK(page==Accounts);
    viText("ggl");CHECK(ctDir==1);
    viText("dd");CHECK(page==Accounts && T::groups()==12);
    viText("h");CHECK(!ctDir && row==0);
    viText("i\x15work\r");CHECK(T::resolve(0,"work")==1 && row==11);
    viText("l");run("add demo");CHECK(page==Address && !strcmp(alias.text,"demo"));
    viText("\x1b");run("mkdir sub");viText("G");
    viText("l");CHECK(ctDir!=1);viText("h");CHECK(ctDir==1 && row==1);
    viText("dd");CHECK(page==Forget);viText("y");CHECK(T::groups()==12);
    viText("10");key(69,0,0);run("cd /connections");viText("o");CHECK(page==Address);
  }else if(name=="objects.viewer"){
    sdSetupHome();S::simPut("cyberterm/f","a\nb\nc\nd\ne\nf\ng\nh\ni\nj\n");
    run("sd ~");viText("gg");CHECK(sdRow==-1);
    viText("dd");CHECK(page==SdBrowser);
    viText("2Gl");CHECK(page==SdViewer);
    viText("10G");CHECK(viewOffset==18);viText("50%");CHECK(viewOffset==8);
    viText("10k");CHECK(!viewOffset);viText("10j");CHECK(viewOffset==18);
    viText("q");S::simPut("cyberterm/large",string(5000,'X').c_str());
    run("view large");viText("50%");CHECK(!viewOffset && strstr(hint,"NG"));
    viText("100G");CHECK(viewOffset==32*46);for(int i=0;i<4;i++)poll();
    CHECK(viewOffset==99*46);
  }else if(name=="objects.sessions"){
    onlineWifi();saveAccount("a","a");saveAccount("b","b");
    openFakeSsh("a");openFakeSsh("b");key(69,0,0);run("ps");CHECK(page==Sessions);
    viText("2G50%\r");CHECK(page==Shell && fgSlot==0);
  }else if(name=="objects.safety"){
    sdSetupHome();saveAccount("1");run("cd /connections");run("rm 1",Status::Invalid);
    run("rm ./1",Status::Confirm);run("clock");wakeKey();viText("y");
    CHECK(page==Accounts && Profiles::ssh.count==1);
    run("cd /connections");viText("10");keyboardLost();viText("dd");CHECK(page==Forget);
    key(69,0,0);viText("y");CHECK(Profiles::ssh.count==1);
    run("mkdir team");run("cd team");run("mkdir same");
    run("mv /connections/1 same");run("rm same",Status::Denied);
    run("rm ..",Status::Invalid);run("rm /",Status::Denied);
    run("sd");run("mkdir -p bad",Status::Invalid);
    run("mkdir team");run("cd team");run("touch same");
    run("rm same",Status::Confirm);run("clock");wakeKey();viText("y");
    CHECK(S::sim().files.count("team/same")==1 && Profiles::ssh.count==1);
    run("rm same",Status::Confirm);S::sim().inserted=false;fakeTime+=500;poll();
    CHECK(page==Home && S::sim().files.count("team/same"));
    run("cd /connections");run("mkdir a12345678901234567890123");
    string path="/connections";
    for(int i=0;i<4;i++){
      path+="/a12345678901234567890123";
      if(i)run("mkdir "+path);
    }
    run("cd "+path);CHECK(execCommand("pwd").message==path);
    CHECK(execCommand(("cd /"+string(200,'/')).c_str()).status!=Status::Ok);
    CHECK(execCommand("pwd").message==path);
    S::sim().inserted=true;S::simMkdir("目录");S::simPut("目录/中文.txt","ok");
    run("cd /mnt/sd/目录");U8G2 screen;draw(&screen);
    CHECK(screen.text.find("SD  /mnt/sd/目录")!=string::npos && screen.text.find("中文.txt")!=string::npos);
    viText("dd");draw(&screen);CHECK(screen.text.find("目录/中文.txt")!=string::npos);
    viText("n");S::sim().dirs.erase("目录");
    run("ct");run("sd");CHECK(!*sdDir);
  }else if(name=="objects.repeat"){
    run("sd",Status::Failed);run("cd /connections");run("mkdir team");run("mkdir team/servers");
    for(auto s:{"one","two","three","four"})saveAccount(s,s);
    run("mv one team/servers");onlineWifi();
    int i=0;Terminal *tabs[4]{};
    for(auto s:{"/connections/team/servers/one","two","three","four"}){
      CHECK(openFakeSsh(s)==i);
      tabs[i]=sshSlots[i].term;++i;
    }
    key(69,0,0);run("cd /connections");sdSetupHome();S::simPut("cyberterm/demo","hello");
    const auto saved=Profiles::db.bytes;
    int count=liveBuffers,starts=Remote::starts;
    for(int round=0;round<100;round++){
      viText(":cat /proc/up");key(43,0,0);CHECK(!strcmp(cmdField.text,"cat /proc/uptime "));
      key(41,0,0);run("man ssh");viText("Gggq");CHECK(page==Accounts);
      CT::Vfs::Target target;
      CHECK(target.resolve("/","/proc/meminfo") && CT::Vfs::snapshot(target).ok());
      viText("ggll");CHECK(ctDir==2);
      viText("hh");CHECK(ctDir==0 && row==0);
      run("sd ~");viText("l");CHECK(page==SdViewer);viText("q");run("cd /connections");
      CHECK(page==Accounts && !ctDir && !shellTerm);
      CHECK(Profiles::db.bytes==saved && liveBuffers==count && Remote::starts==starts);
      for(int j=0;j<4;j++)CHECK(sshSlots[j].term==tabs[j] && sshSlots[j].sess.isLive());
    }
    run("b 1");CHECK(fgSlot==0);checkLiveKeys(*remote);
  }else if(name=="objects.pc"){
    CHECK(setPcMode(true));SerialKeys sk;
    feedPc(sk,":shell\rcd /connections\rmkdir team\rcd team\rpwd\r");
    CHECK(page==LocalShellPage && ctDir==1 && drainPc().find("ct:/connections/team> ")!=string::npos);
    feedPc(sk,"exit\r:cd /connections/team\r10dd");
    CHECK(page==Accounts && T::groups()==1);
    feedPc(sk,"hdd");CHECK(page==Forget);
    CHECK(setPcMode(false));viText("y");CHECK(T::groups()==1);
    run("tutor");viText("\r3G");CHECK(Tutor::t1HitMid && Tutor::t1Row==2);
  }else if(name=="objects.ssh"){
    sdSetupHome();onlineWifi();saveAccount("prod");run("cd /connections");
    run("mkdir work");run("mv prod work");run("cd work");
    run("ssh /missing",Status::Failed);
    run("shell");CHECK(execShellLine("sd").ok());
    CHECK(!execShellLine("ssh ./prod").ok());
    CHECK(execShellLine("ssh /connections/work/prod").status==Status::Pending && !strcmp(alias.text,"prod"));
    run("mkdir /connections/denied",Status::Busy);run("add wrong",Status::Denied);
  }else return false;
  return true;
}
