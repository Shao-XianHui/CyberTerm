#pragma once
static bool testObjects(const string &name){
  namespace T=CT::Tree;
  namespace S=CT::Storage;
  using Domain=CT::Namespace;
  if(name=="ct" || name=="cd" || name=="pwd"){
    run("ct");CHECK(page==Accounts);
    run("mkdir work");run("cd WORK");
    CHECK(!strcmp(execCommand("pwd").message,"/work"));
    run("cd missing",Status::Failed);CHECK(ctDir==1);
    run("cd /");CHECK(!ctDir);
  }else if(name=="objects.shell"){
    sdSetupHome();saveAccount("box");run("shell");
    auto sh=[](const char *s){return execShellLine(s);};
    CHECK(sh("mkdir work").ok() && sh("mv box work").ok());
    CHECK(sh("rm box").status==Status::Failed);
    CHECK(sh("cd work").ok() && !strcmp(sh("pwd").message,"/work"));
    CHECK(sh("ls").ok() && shellScreenText().find("box")!=string::npos);
    CHECK(sh("sd").ok() && shellDomain==Domain::SD && sh("mkdir work").ok());
    CHECK(sh("cd work").ok() && sh("touch box").ok());
    CHECK(sh("mv box \"file one\"").ok() && sh("mv \"file one\" box").ok());
    CHECK(!sh("mv \"box broken").ok() && !sh("rm box/").ok());
    CHECK(sh("add denied").status==Status::Denied);
    CHECK(sh("rm box").status==Status::Confirm && page==SdDeleteConfirm);
    S::unmount();viText("y");CHECK(S::sim().files.count("work/box"));
    CHECK(shellDomain==Domain::CT);
    CHECK(sh("sd").ok() && sh("rm box").status==Status::Confirm);viText("y");
    CHECK(!S::sim().files.count("work/box") && Profiles::ssh.count==1);
    CHECK(sh("exit").ok() && page==LocalShellPage && shellDomain==Domain::CT);
    CHECK(!strcmp(sh("pwd").message,"/work"));
    CHECK(sh("sd").ok() && !strcmp(sh("pwd").message,"/work"));
    viText("\x04");CHECK(page==LocalShellPage && shellDomain==Domain::CT);
    CHECK(sh("rm box").status==Status::Confirm);viText("n");CHECK(Profiles::ssh.count==1);
    CHECK(sh("rm box").status==Status::Confirm);
    CHECK(T::remove(17)==T::Error::Ok);saveAccount("new");viText("y");
    CHECK(Profiles::accountByAlias("new")==0);
  }else if(name=="objects.count"){
    for(int i=0;i<12;i++)run("mkdir g"+std::to_string(i));
    run("ct");viText("10j");CHECK(row==10);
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
    viText("10");key(69,0,0);run("ct");viText("o");CHECK(page==Address);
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
    sdSetupHome();saveAccount("1");run("rm 1",Status::Invalid);
    run("rm ./1",Status::Confirm);run("clock");wakeKey();viText("y");
    CHECK(page==Home && Profiles::ssh.count==1);
    run("ct");viText("10");keyboardLost();viText("dd");CHECK(page==Forget);
    key(69,0,0);viText("y");CHECK(Profiles::ssh.count==1);
    run("mkdir team");run("cd team");run("mkdir same");
    run("mv /1 same");run("rm same",Status::Denied);
    run("rm ..",Status::Invalid);run("rm /",Status::Invalid);
    run("sd");run("mkdir -p bad",Status::Invalid);
    run("mkdir team");run("cd team");run("touch same");
    run("rm same",Status::Confirm);run("clock");wakeKey();viText("y");
    CHECK(S::sim().files.count("team/same")==1 && Profiles::ssh.count==1);
    run("rm same",Status::Confirm);S::sim().inserted=false;fakeTime+=500;poll();
    CHECK(page==Accounts && S::sim().files.count("team/same"));
    run("cd /");run("mkdir a12345678901234567890123");
    string path;
    for(int i=0;i<4;i++){
      path+="/a12345678901234567890123";
      if(i)run("mkdir "+path);
    }
    run("cd "+path);CHECK(execCommand("pwd").message==path);
    CHECK(execCommand(("cd /"+string(128,'/')).c_str()).status!=Status::Ok);
    CHECK(execCommand("pwd").message==path);
    S::sim().inserted=true;S::simMkdir("目录");S::simPut("目录/中文.txt","ok");
    run("sd /目录");U8G2 screen;draw(&screen);
    CHECK(screen.text.find("SD  /目录")!=string::npos && screen.text.find("中文.txt")!=string::npos);
    viText("dd");draw(&screen);CHECK(screen.text.find("目录/中文.txt")!=string::npos);
    viText("n");S::sim().dirs.erase("目录");
    run("ct");run("sd");CHECK(!*sdDir && *hint);
  }else if(name=="objects.repeat"){
    run("sd",Status::Failed);run("mkdir team");run("mkdir team/servers");
    for(auto s:{"one","two","three","four"})saveAccount(s,s);
    run("mv one team/servers");onlineWifi();
    int i=0;Terminal *tabs[4]{};
    for(auto s:{"/team/servers/one","two","three","four"}){
      CHECK(openFakeSsh(s)==i);
      tabs[i]=sshSlots[i].term;++i;
    }
    key(69,0,0);run("ct");sdSetupHome();S::simPut("cyberterm/demo","hello");
    const auto saved=Profiles::db.bytes;
    int count=liveBuffers,starts=Remote::starts;
    for(int round=0;round<100;round++){
      viText("ggll");CHECK(ctDir==2);
      viText("hh");CHECK(ctDir==0 && row==0);
      run("sd ~");viText("l");CHECK(page==SdViewer);viText("q");run("ct");
      CHECK(page==Accounts && !ctDir && !shellTerm);
      CHECK(Profiles::db.bytes==saved && liveBuffers==count && Remote::starts==starts);
      for(int j=0;j<4;j++)CHECK(sshSlots[j].term==tabs[j] && sshSlots[j].sess.isLive());
    }
    run("b 1");CHECK(fgSlot==0);checkLiveKeys(*remote);
  }else if(name=="objects.pc"){
    CHECK(setPcMode(true));SerialKeys sk;
    feedPc(sk,":shell\rmkdir team\rcd team\rpwd\r");
    CHECK(page==LocalShellPage && ctDir==1 && drainPc().find("ct:/team> ")!=string::npos);
    feedPc(sk,"exit\r:ct\r10dd");
    CHECK(page==Accounts && T::groups()==1);
    feedPc(sk,"hdd");CHECK(page==Forget);
    CHECK(setPcMode(false));viText("y");CHECK(T::groups()==1);
    run("tutor");viText("\r3G");CHECK(Tutor::t1HitMid && Tutor::t1Row==2);
  }else if(name=="objects.ssh"){
    sdSetupHome();onlineWifi();saveAccount("prod");
    run("mkdir work");run("mv prod work");run("cd work");
    run("ssh /missing",Status::Failed);
    run("shell");CHECK(execShellLine("sd").ok());
    CHECK(execShellLine("ssh ./prod").status==Status::Pending && !strcmp(alias.text,"prod"));
    run("mkdir denied",Status::Busy);run("add wrong",Status::Busy);
  }else return false;
  return true;
}
