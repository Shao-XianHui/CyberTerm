#pragma once
// A fresh process for each primary name, locale and feature pair. Feed real PC bytes.
static bool testFeedback(const string &name){
  namespace S=CT::Storage;
  if(name.rfind("feedback.",0)!=0)return false;
  sdSetupHome();
  SerialKeys keys;
  auto send=[&](const string &s){
    feedPc(keys,s.c_str());
    return drainPc();
  };
  auto human=[](const string &out){
    for(auto token:{"\nOK\r","\nOK ","\nPENDING","\nCONFIRM ","\nERROR ","test-only"})
      CHECK(out.find(token)==string::npos);
  };
  auto result=[&](const string &cmd){
    string out=send(cmd+"\r");
    human(out);
    auto start=out.find("\r\n");
    CHECK(start!=string::npos);
    return out.substr(start+2);
  };
  const string ct="~> ",sd="/mnt/sd> ",connections="/connections> ";
  if(name=="feedback.machine" || name=="feedback.human"){
    bool api=name=="feedback.machine";
    CHECK(setPcMode(true,api?PcOutput::Protocol:PcOutput::Human));
    CHECK(pcFeedback.protocol()==api);
    CHECK(!setPcMode(true,api?PcOutput::Human:PcOutput::Protocol));
    CHECK(pcFeedback.protocol()==api);
    CHECK(send(":shell\r").find(ct)!=string::npos);
    const string ok=api?"OK\r\n":"";
    auto check=[&](const string &cmd,const string &expected){
      string out=send(cmd+"\r");
      if(out.substr(out.find("\r\n")+2)!=expected)
        fprintf(stderr,"%s: wanted '%s', received '%s'\n",cmd.c_str(),expected.c_str(),out.c_str());
      CHECK(out.find("\r\n")!=string::npos && out.substr(out.find("\r\n")+2)==expected);
    };
    check("cd /mnt/sd",ok+sd);
    string versionOut=send("version\r");human(versionOut);
    CHECK(versionOut.find(CT_VERSION)!=string::npos && versionOut.find(sd)!=string::npos);
    check("cd ~",ok+ct);
    check("exit",ok);
    CHECK(page==Home);
    check(":sound off",ok);
    check(":hostname Lab",ok);
    check(":hostname",ok.empty()?"Lab\r\n":"OK Lab\r\n");
    check(":set idle=10",api?"OK idle=10\r\n":"");
    check(":set idle?",api?"OK idle=10\r\n":"idle=10\r\n");
    CHECK(send(":tty\r").find(api?"ERROR ":"ERR: ")!=string::npos && page==Home);
    check(":shell",ct+ok);
    check("cd /connections",ok+connections);
    check("mkdir work",ok+connections);
    check("cd work",ok+".../work> ");
    check("touch draft",ok+".../work> ");
    check("cp draft clone",ok+".../work> ");
    check("mv clone spare",ok+".../work> ");
    check("rm spare",api?"Check item on device. y deletes, Esc cancels.\r\n":
                         string(CT_TEXT(ConfirmDeleteOnDevice))+"\r\n");
    CHECK(send("y")==ok+".../work> ");
    check("cd ~",ok+ct);
    check("cd /mnt/sd",ok+sd);
    check("touch text",ok+sd);
    check("ed text","ed> ");
    for(auto cmd:{"a","alpha",".","w","q"}){
      string out=send(string(cmd)+"\r");
      CHECK((out.find("OK\r\n")!=string::npos)==api);
    }
    CHECK(S::sim().files["text"].find("alpha")!=string::npos);
    check("cp text new",api?"PENDING\r\n":"");
    string copied;
    for(int i=0;i<5;++i){poll();copied+=drainPc();}
    CHECK(copied==ok+sd && S::sim().files["text"]==S::sim().files["new"]);
    check("cat new",api?"PENDING\r\n":"");
    string read;
    for(int i=0;i<5;++i){poll();read+=drainPc();}
    CHECK(read=="alpha\r\n"+ok+sd);
    send("rm new\r");CHECK(page==SdDeleteConfirm);
    CHECK(send("n")==string(CT_TEXT(Cancelled))+"\r\n"+sd);
    send("rm new\r");CHECK(send("y")==ok+sd);
    CHECK(send("cat missing\r").find("ERR: ")!=string::npos);
    check("cd ~",ok+ct);
    check("touch /connections/literal",ok+ct);
    CHECK(send("cat /connections/literal\r").find("CT-CONNECTION 1")!=string::npos);
    S::simPut("cyberterm/literal","OK\nPENDING\n");
    check("cd /mnt/sd",ok+sd);
    check("cat cyberterm/literal",api?"PENDING\r\n":"");
    string data;
    for(int i=0;i<5;++i){poll();data+=drainPc();}
    CHECK(data=="OK\r\nPENDING\r\n"+ok+sd);
    check("cd ~",ok+ct);
    if(!api){
      check("cd /mnt/sd",sd);
      for(int i=0;i<70;++i)S::sim().files["listing"+std::to_string(i)]="";
      CHECK(result("ls").find(CT_TEXT(SdTruncated))!=string::npos);
      S::sim().inserted=false;
      string error=result("ls");
      CHECK(error.find("ERR: ")==0 && error.find("/mnt> ")!=string::npos);
      S::sim().inserted=true;
      check("cd ~",ct);
      check("clear","\x1b[2J\x1b[H"+ct);
      check("cls","\x1b[2J\x1b[H"+ct);
      // Vi commands like q/quit/q!/shell are strictly rejected in Shell.
      for(auto cmd:{"q","quit","q!","shell"}){
        CHECK(result(cmd).find("ERR: ")==0 && page==LocalShellPage);
      }
      check("cd /mnt/sd",sd);
      human(send("\x04"));CHECK(page==Home);
    }else{
      check("exit",ok);
      CHECK(page==Home);
    }
    check(":alias literal renamed",api?string("OK ")+CT_TEXT(AliasUpdated)+"\r\n":"");
    CHECK(setPcMode(false) && !pcFeedback.protocol() && drainPc().empty());
    CHECK(Profiles::savePin("4821"));
    CHECK(setPcMode(true) && page==PinUnlock && drainPc()=="PIN: ");
    CHECK(send("4821\r")=="\r\n" && page==Home);
    CHECK(send(":sound on\r").find("OK")==string::npos);
    return true;
  }
  if(name=="feedback.local"){
    CT::PcFeedback queue;
    const string row(250,'x');
    for(int i=0;i<60;++i)queue.emitRaw((row+"\r\n").c_str());
    char buf[128]{};
    CHECK(queue.drain(buf,sizeof buf)==strlen(CT_TEXT(PcOutputLost)));
    CHECK(!strcmp(buf,CT_TEXT(PcOutputLost)));
    queue.begin(true);
    CHECK(!queue.pending() && queue.protocol());
    queue.emitRaw("OK\r\n");
    CHECK(queue.drain(buf,sizeof buf)==4 && !memcmp(buf,"OK\r\n",4));
    run("shell");
    viText("cd /mnt/sd\rversion\rcd /connections\r");
    CHECK(shellScreenText().find("OK")==string::npos);
    viText("mkdir work\rcd work\rtouch demo\rcp demo next\rmv next copy\r");
    string text=shellScreenText();
    CHECK(text.find("OK")==string::npos && text.find("ERR:")==string::npos);
    CHECK(text.find(".../work> .../work>")==string::npos);
    viText("exit\r");CHECK(page==Home && !pcMode());
    return true;
  }
  const bool zh=name.rfind("feedback.zh.",0)==0;
  string cmd=name.substr(12);
  const auto *spec=CT::commands.find(cmd.c_str());
  CHECK(spec);
  if(zh)run("language zh_CN");
  CHECK(setPcMode(true));
  saveAccount("prod");
  S::simPut("cyberterm/note","sample\n");S::simPut("cyberterm/run.ct","sound off\n");
  Remote::fakeKeyGenOk=true;
  if(cmd=="ssh-copy-id"){run("shell");CHECK(execShellLine("ssh-keygen").ok() && execShellLine("exit").ok());page=Home;}
  if(cmd=="fg" || cmd=="bg" || cmd=="kill" || cmd=="bn" || cmd=="bp" || cmd=="b#" || cmd=="ssh-copy-id"){
    onlineWifi();CHECK(openFakeSsh("prod")==0);key(69,0,0);
  }
  if(cmd=="lock")CHECK(Profiles::savePin("4821"));
  if(cmd=="load")CHECK(CT::Backup::save("cyberterm/backups/test.ctbak",version,0,"fixture")==CT::Backup::Status::Ok);

  const bool inShell=(spec->policy&CT::ShellEntry)!=0;
  if(inShell){
    run("shell");drainPc();
    string args,expected=ct,part;
    Page target=LocalShellPage;
    if(cmd=="mkdir" || cmd=="touch")args=" /connections/work";
    else if(cmd=="cd"){CHECK(result("mkdir /connections/work")==ct);args=" /connections/work";expected=".../work> ";}
    else if(cmd=="mv" || cmd=="cp")args=" /connections/prod /connections/lab";
    else if(cmd=="hostname")args=" Lab";
    else if(cmd=="pwd")expected="/home\r\n"+ct;
    else if(cmd=="man")part="man <";
    else if(cmd=="version")part=CT_VERSION;
    else if(cmd=="uname")expected="CyberTerm\r\n"+ct;
    else if(cmd=="help")part=CT_TEXT(ClearExitCtrlCShiftPgup);
    else if(cmd=="info")part="ESP32-S3";
    else if(cmd=="ls" || cmd=="ll")part="note";
    else if(cmd=="cat"){args=" /connections/prod";part="CT-CONNECTION 1";}
    else if(cmd=="tree"){args=" /connections";part="prod";}
    else if(cmd=="less"){args=" /connections/prod";part="CT-CONNECTION 1";}
    else if(cmd=="head" || cmd=="tail"){args=" /connections/prod";part="CT-CONNECTION 1";}
    else if(cmd=="df"){S::sim().inserted=true;part="/mnt/sd";}
    else if(cmd=="free")part="RAM";
    else if(cmd=="uptime")part="up ";
    else if(cmd=="date")part=CT_TEXT(DateUnsynced);
    else if(cmd=="sha256sum"){args=" /connections/prod";part="/connections/prod";}
    else if(cmd=="ip")part=CT_TEXT(WifiNotConnected);
    else if(cmd=="ps")part=CT_TEXT(NoSessions);
    else if(cmd=="bg")part="#1";
    else if(cmd=="ssh-keygen")part="SHA256:";
    else if(cmd=="ed"){args=" /connections/prod";expected="ed> ";}
    else if(cmd=="clear"){expected="\x1b[2J\x1b[H"+ct;}
    else if(cmd=="exit"){expected="";target=Home;}
    else if(cmd=="passwd"){expected=CT_TEXT(ShellPasswdNew);}
    else if(cmd=="ping"){
#if CT_FEATURE_PING
      onlineWifi();args=" -c 1 example.com";part="PING ";
#else
      part="ERR: ";
#endif
    }else if(cmd=="scp"){
#if CT_FEATURE_SCP
      CT::Scp::simReset();onlineWifi();CHECK(result("cd /mnt/sd")==sd);
      args=" cyberterm/note prod:/tmp/note";expected="";
#else
      part="ERR: ";
#endif
    }else if(cmd=="sshd"){
#if CT_FEATURE_SSHD
      part="sshd: Off";
#else
      part="ERR: ";
#endif
    }else if(cmd=="tunnel"){
#if CT_FEATURE_TUNNEL
      part="tunnel: Off";
#else
      part="ERR: ";
#endif
    }else{
      expected="";
      if(cmd=="fg")target=Shell;
      else if(cmd=="ssh"){onlineWifi();args=" prod";target=Connecting;part=CT_TEXT(PcWaiting);}
      else if(cmd=="kill" || cmd=="ssh-copy-id"){
        args=cmd=="kill"?" 1":" prod";target=SessionConfirm;part=CT_TEXT(ConfirmOnDevice);
      }else if(cmd=="rm"){
        args=" /connections/prod";target=Forget;
        expected=string(CT_TEXT(ConfirmDeleteOnDevice))+"\r\n";
      }else if(cmd=="history"){args=" -c";target=HistoryConfirm;part=CT_TEXT(ConfirmOnDevice);}
      else CHECK(false);
    }
    string out=result(cmd+args);
    if(page!=target || (part.empty()?out!=expected:out.find(part)==string::npos)){
      fprintf(stderr,"unexpected shell feedback for %s: '%s', page %d vs %d\n",cmd.c_str(),out.c_str(),int(page),int(target));
      CHECK(false);
    }
    if(cmd=="bg")CHECK(out.find(ct)==out.rfind(ct) && out.find(ct)!=string::npos);
    if(cmd=="help"){
      CHECK(out.find(CT_TEXT(ShellHelpHeader))==0);
      for(size_t i=0;i<CT::commands.count;++i){
        const auto &c=CT::commands.entries[i];
        if((c.policy&CT::ShellEntry) && !(c.policy&(CT::NotBuilt|CT::LegacyBlocked)))
          CHECK(out.find(c.name)!=string::npos);
      }
      CHECK(out.find(":accounts")==string::npos);
    }
#if CT_FEATURE_PING
    if(cmd=="ping"){CT::Ping::simStep();poll();out=drainPc();human(out);CHECK(out.find(ct)!=string::npos);}
#endif
#if CT_FEATURE_SCP
    if(cmd=="scp"){
      CT::Scp::simStep();poll();CHECK(drainPc()==sd);
      CT::Scp::sim().remoteExists=true;
      CHECK(result(cmd+args).empty());CT::Scp::simStep();poll();out=drainPc();
      human(out);CHECK(out.find("prod:/tmp/note")!=string::npos && out.find(sd)==string::npos);
      CHECK(send("y").empty());CT::Scp::simStep();poll();CHECK(drainPc()==sd);
      CT::Scp::sim().remoteExists=false;
      CHECK(result(cmd+args).empty());
      uint32_t last=fakeTime;
      auto progress=[&](int ms,int bytes){
        fakeTime+=ms;CT::Scp::simProgress(bytes,8192,last);poll();return drainPc();
      };
      CHECK(progress(499,100).empty() && progress(1,0).empty());
      {
        string p50=progress(0,4096);
        CHECK(p50.find("\r\x1b[KSCP 4.0K/8.0K 50%")==0 && p50.find("/s")!=string::npos);
      }
      CHECK(progress(349,5000).empty());
      {
        string p75=progress(1,6144);
        CHECK(p75.find("\r\x1b[KSCP 6.0K/8.0K 75%")==0 && p75.find("/s")!=string::npos);
      }
      CHECK(send("\x03").empty());
      CT::Scp::simStep();poll();out=drainPc();human(out);
      CHECK(out.find(CT_TEXT(ScpCancelled))!=string::npos && out.find(sd)==out.rfind(sd) && out.find(sd)!=string::npos);
    }
#endif
    return true;
  }

  // Vi-only command: verify Shell rejects it, then test Vi ':' invocation.
  run("shell");drainPc();
  CHECK(result(cmd).find("ERR: ")==0 && page==LocalShellPage);
  CHECK(execShellLine("exit").ok());
  if(page==Shell)key(69,0,0);
  drainPc();

  string args,expected="",part;
  Page target=Home;
  if(cmd=="q" || cmd=="home"){target=(cmd=="q" && fgSlot>=0)?SessionConfirm:Home;}
  else if(cmd=="shell"){target=LocalShellPage;part=ct;}
  else if(cmd=="accounts")target=Accounts;
  else if(cmd=="intro")target=Intro;
  else if(cmd=="key")target=KeyInfo;
  else if(cmd=="add")target=Address;
  else if(cmd=="tutor")target=TutorPage;
  else if(cmd=="clock")target=StandbyPage;
  else if(cmd=="lock"){target=PinUnlock;expected="PIN: ";}
  else if(cmd=="pin")target=PinSetup;
  else if(cmd=="bt")target=Bluetooth;
  else if(cmd=="wifi")target=Wireless;
  else if(cmd=="language"){args=zh?" en_US":" zh_CN";target=Home;}
  else if(cmd=="sound"){args=" off";target=Home;}
  else if(cmd=="set"){args=" idle=10";target=Home;}
  else if(cmd=="alias"){args=" prod lab";target=Home;}
  else if(cmd=="tty"){target=Home;part="ERR: ";}
  else if(cmd=="scroll"){target=Home;part="ERR: ";}
  else if(cmd=="view"){args=" /mnt/sd/cyberterm/note";target=SdViewer;}
  else if(cmd=="source"){args=" /mnt/sd/cyberterm/run.ct";target=ScriptConfirm;part=CT_TEXT(ConfirmOnDevice);}
  else if(cmd=="del"){args=" prod";target=Forget;expected=string(CT_TEXT(ConfirmDeleteOnDevice))+"\r\n";}
  else if(cmd=="save" || cmd=="load"){
    args=" test.ctbak";target=cmd=="save"?BackupSavePage:BackupLoadPage;
    part=CT_TEXT(EnterBackupPassphraseOnDevice);
  }else if(cmd=="reboot"){target=RebootConfirm;part=CT_TEXT(ConfirmOnDevice);}
  else if(cmd=="b"){target=Sessions;}
  else if(cmd=="bp")target=Shell;
  else if(cmd=="bn" || cmd=="b#"){target=LocalShellPage;part=ct;}
  else CHECK(false);

  string out=cmd=="lock"?send(":lock\r"):result(":"+cmd+args);
  if(page!=target || (part.empty()?out!=expected:out.find(part)==string::npos)){
    fprintf(stderr,"unexpected vi feedback for %s: '%s', page %d vs %d\n",cmd.c_str(),out.c_str(),int(page),int(target));
    CHECK(false);
  }
  return true;
}
