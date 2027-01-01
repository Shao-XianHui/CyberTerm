#pragma once
static bool testObjects(const string &name){
  namespace T=CT::Tree;
  namespace S=CT::Storage;
  auto sh=[](const char *s){return execShellLine(s);};
  auto browseSd=[](const char *path){
    return CT::commands.submit({"cd",path,CT::Origin::Menu},
      {page==PinUnlock || page==PinResetConfirm || page==StandbyPage,false,pc,keyboardReady(),nullptr,nullptr,false});
  };
  (void)browseSd;
  if(name=="cd" || name=="pwd"){
    run("shell");
    CHECK(!strcmp(sh("pwd").message,"/home"));CHECK(sh("cd /connections").ok());
    CHECK(sh("mkdir work").ok() && sh("cd WORK").status==Status::Failed && sh("cd work").ok());
    CHECK(!strcmp(sh("pwd").message,"/connections/work"));
    CHECK(sh("cd missing").status==Status::Failed && ctDir==1);
    CHECK(sh("cd /").ok() && !ctDir);
    CHECK(sh("exit").ok());
  }else if(name=="objects.shell"){
    sdSetupHome();saveAccount("box");run("shell");CHECK(sh("cd /connections").ok());
    CHECK(sh("mkdir work").ok() && sh("mv box work").ok());
    CHECK(sh("rm box").status==Status::Failed);
    CHECK(sh("cd work").ok() && !strcmp(sh("pwd").message,"/connections/work"));
    CHECK(sh("ls").ok() && shellScreenText().find("box")!=string::npos);
    CHECK(sh("cd /mnt/sd").ok() && !strcmp(sh("pwd").message,"/mnt/sd") && sh("mkdir work").ok());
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
    run("shell");CHECK(sh("cd /connections").ok());
    for(int i=0;i<12;i++)CHECK(sh(("mkdir g"+std::to_string(i)).c_str()).ok());
    CHECK(sh("exit").ok());
    run("accounts");viText("10j");CHECK(row==10);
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
    viText("\x1b");run("shell");CHECK(sh("cd /connections/work").ok() && sh("mkdir sub").ok() && sh("exit").ok());
    viText("G");viText("l");CHECK(ctDir!=1);viText("h");CHECK(ctDir==1 && row==1);
    viText("dd");CHECK(page==Forget);viText("y");CHECK(T::groups()==12);
    viText("10");key(69,0,0);run("accounts");viText("o");CHECK(page==Address);
  }else if(name=="objects.viewer"){
    sdSetupHome();S::simPut("cyberterm/f","a\nb\nc\nd\ne\nf\ng\nh\ni\nj\n");
    run("view /mnt/sd/cyberterm/f");CHECK(page==SdViewer);
    viText("10G");CHECK(viewOffset==18);viText("50%");CHECK(viewOffset==8);
    viText("10k");CHECK(!viewOffset);viText("10j");CHECK(viewOffset==18);
    viText("q");S::simPut("cyberterm/large",string(5000,'X').c_str());
    run("view /mnt/sd/cyberterm/large");viText("50%");CHECK(!viewOffset && strstr(hint,"NG"));
    viText("100G");CHECK(viewOffset==32*46);for(int i=0;i<4;i++)poll();
    CHECK(viewOffset==99*46);
  }else if(name=="objects.sessions"){
    onlineWifi();saveAccount("a","a");saveAccount("b","b");
    openFakeSsh("a");openFakeSsh("b");key(69,0,0);run("b");CHECK(page==Sessions);
    viText("2G50%gg\r");CHECK(page==Shell && fgSlot==0);
  }else if(name=="objects.safety"){
    sdSetupHome();saveAccount("1");run("shell");CHECK(sh("cd /connections").ok());
    CHECK(sh("rm 1").status==Status::Invalid);
    CHECK(sh("rm ./1").status==Status::Confirm);run("clock");wakeKey();viText("y");
    CHECK(page==LocalShellPage && Profiles::ssh.count==1);
    CHECK(sh("exit").ok());
    run("accounts");viText("10");keyboardLost();viText("dd");CHECK(page==Forget);
    key(69,0,0);viText("y");CHECK(Profiles::ssh.count==1);
    run("shell");CHECK(sh("cd /connections").ok() && sh("mkdir team").ok() && sh("cd team").ok() && sh("mkdir same").ok());
    CHECK(sh("mv /connections/1 same").ok() && sh("rm same").status==Status::Denied);
    CHECK(sh("rm ..").status==Status::Invalid && sh("rm /").status==Status::Denied);
    CHECK(sh("cd /mnt/sd").ok() && sh("mkdir -z bad").status==Status::Invalid);
    CHECK(sh("mkdir team").ok() && sh("cd team").ok() && sh("touch same").ok());
    CHECK(sh("rm same").status==Status::Confirm);run("clock");wakeKey();viText("y");
    CHECK(S::sim().files.count("team/same")==1 && Profiles::ssh.count==1);
    CHECK(sh("rm same").status==Status::Confirm);S::sim().inserted=false;fakeTime+=500;poll();
    CHECK(page==LocalShellPage && S::sim().files.count("team/same"));
    CHECK(sh("cd /connections").ok() && sh("mkdir a12345678901234567890123").ok());
    string path="/connections";
    for(int i=0;i<4;i++){
      path+="/a12345678901234567890123";
      if(i)CHECK(sh(("mkdir "+path).c_str()).ok());
    }
    CHECK(sh(("cd "+path).c_str()).ok() && sh("pwd").message==path);
    CHECK(sh(("cd /"+string(200,'/')).c_str()).status!=Status::Ok);
    CHECK(sh("pwd").message==path);
    S::sim().inserted=true;S::simMkdir("目录");S::simPut("目录/中文.txt","ok");
    CHECK(sh("cd /mnt/sd/目录").ok() && sh("ls").ok());
    CHECK(sh("cd /").ok() && sh("exit").ok());
  }else if(name=="objects.repeat"){
    run("shell");CHECK(sh("cd /mnt/sd").status==Status::Failed);
    CHECK(sh("cd /connections").ok() && sh("mkdir team").ok() && sh("mkdir team/servers").ok());
    for(auto s:{"one","two","three","four"})saveAccount(s,s);
    CHECK(sh("mv one team/servers").ok() && sh("exit").ok());
    onlineWifi();
    int i=0;Terminal *tabs[4]{};
    for(auto s:{"/connections/team/servers/one","two","three","four"}){
      CHECK(openFakeSsh(s)==i);
      tabs[i]=sshSlots[i].term;++i;
    }
    key(69,0,0);run("accounts");sdSetupHome();S::simPut("cyberterm/demo","hello");
    const auto saved=Profiles::db.bytes;
    int count=liveBuffers,starts=Remote::starts;
    for(int round=0;round<100;round++){
      viText(":man ss");key(43,0,0);CHECK(!strcmp(cmdField.text,CT_FEATURE_SSHD?"man ssh":"man ssh "));
      key(41,0,0);run("man ssh");viText("Gggq");CHECK(page==Accounts);
      CT::Vfs::Target target;
      CHECK(target.resolve("/","/proc/meminfo") && CT::Vfs::snapshot(target).ok());
      viText("ggll");CHECK(ctDir==2);
      viText("hh");CHECK(ctDir==0 && row==0);
      run("view /mnt/sd/cyberterm/demo");CHECK(page==SdViewer);viText("q");run("accounts");
      CHECK(page==Accounts && !ctDir);
      CHECK(Profiles::db.bytes==saved && liveBuffers==count && Remote::starts==starts);
      for(int j=0;j<4;j++)CHECK(sshSlots[j].term==tabs[j] && sshSlots[j].sess.isLive());
    }
    run("b 1");CHECK(fgSlot==0);checkLiveKeys(*remote);
  }else if(name=="objects.pc"){
    CHECK(setPcMode(true));SerialKeys sk;
    feedPc(sk,":shell\rcd /connections\rmkdir team\rcd team\rpwd\r");
    CHECK(page==LocalShellPage && ctDir==1 && drainPc().find(".../team> ")!=string::npos);
    feedPc(sk,"exit\r:accounts\r10dd");
    CHECK(page==Accounts && T::groups()==1);
    feedPc(sk,"dd");CHECK(page==Forget);
    CHECK(setPcMode(false));viText("y");CHECK(T::groups()==1);
    run("tutor");viText("\r3G");CHECK(Tutor::t1HitMid && Tutor::t1Row==2);
  }else if(name=="objects.ssh"){
    sdSetupHome();onlineWifi();saveAccount("prod");
    run("shell");CHECK(sh("cd /connections").ok() && sh("mkdir work").ok() && sh("mv prod work").ok() && sh("cd work").ok());
    CHECK(sh("ssh /missing").status==Status::Failed);
    CHECK(sh("cd /mnt/sd").ok());
    CHECK(!sh("ssh ./prod").ok());
    CHECK(sh("ssh /connections/work/prod").status==Status::Pending && !strcmp(alias.text,"prod"));
    run("add wrong",Status::Denied);
  }else return false;
  return true;
}
