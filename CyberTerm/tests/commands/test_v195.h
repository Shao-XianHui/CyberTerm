#pragma once
static bool testV195(const string &name){
  namespace S=CT::Storage;
  namespace B=CT::Backup;
  namespace T=CT::Tree;
  auto sh=[](const char *s){return execShellLine(s);};
  auto get=[](const char *s,Profiles::Login &t){
    return Profiles::ssh.read(Profiles::accountByAlias(s),t);
  };
  if(name=="ssh.temporary"){
    sdSetupHome();onlineWifi();
    SerialKeys keys;CHECK(setPcMode(true));
    auto before=Profiles::db.bytes;
    feedPc(keys,":shell\rssh -p 2222 root@vimer.top\r");
    auto &sl=sshSlots[0];
    CHECK(page==Connecting && sl.sess.temporary() && sl.meta.port==2222);
    CHECK(!strcmp(sl.meta.host,"vimer.top") && !strcmp(sl.meta.user,"root") && !*sl.meta.alias);
    Remote::current=Remote::CheckKey;poll();CHECK(page==Verify);
    U8G2 screen;draw(&screen);
    CHECK(screen.text.find("vimer.top:2222")!=string::npos && screen.text.find("Temporary")!=string::npos);
    feedPc(keys,"\r");CHECK(page==Verify);
    feedPc(keys,"y");CHECK(page==Password && !canSave);
    feedPc(keys,"never-cache\r");CHECK(page==Login && !*secret.text && !*sl.sess.pending.password);
    Remote::current=Remote::Online;poll();
    CHECK(page==Shell && sl.sess.login.result.status==Status::Ok && !saveFailed);
    CHECK(!Profiles::ssh.count && Profiles::db.bytes==before);
    auto out=drainPc();
    CHECK(out.find("never-cache")==string::npos && out.find("UNSAVED")==string::npos);
    for(int i=0;i<CT::History::count();i++)CHECK(!strchr(CT::History::at(i),'@') && !strstr(CT::History::at(i),"never-cache"));
    run("bg");CHECK(sh("ps").ok() && shellScreenText().find("root@vimer.top:2222")!=string::npos);
    CHECK(sh("fg 1").ok() && page==Shell);run("bg");
    CHECK(sh("kill 1").status==Status::Confirm);viText("n");CHECK(sl.sess.isLive());
    CHECK(sh("kill 1").status==Status::Confirm);viText("y");finishFakeSsh(0);
    CHECK(sl.sess.isIdle() && !sl.term && !sl.disconnected && !*sl.meta.user && !*sl.meta.host && !sl.meta.port);
    CHECK(!*sl.sess.pending.host && !*sl.sess.pending.password && Profiles::db.bytes==before);
  }else if(name=="ssh.port"){
    sdSetupHome();onlineWifi();run("shell");
    for(auto cmd:{"ssh -p 0 u@h","ssh -p 65536 u@h","ssh -p 22a u@h","ssh -p +22 u@h",
                  "ssh -p 22 u@h:22","ssh -p 22 -p 23 u@h","ssh -p 22","ssh -p 22 Vimer",
                  "ssh @h","ssh u@","ssh u@@h","ssh u:pw@h","ssh u@h extra","ssh -k -k u@h",
                  "ssh -a Vimer u@h","ssh -p 22 /work/Vimer","ssh -k u@h"})
      CHECK(sh(cmd).status==Status::Invalid);
    CHECK(!Remote::starts && !Profiles::ssh.count);
    S::simPut("cyberterm/temp.ct","ssh -p 2222 root@vimer.top\n");
    CHECK(sh("exit").ok());
    CHECK(!execCommand("source /mnt/sd/cyberterm/temp.ct").ok() && !Remote::starts);
    run("shell");
    for(auto cmd:{"ssh root@192.168.10.1","ssh root@vimer.top","ssh root@vimer.top:65535",
                  "ssh -p 1 root@192.168.10.1","ssh -p 2222 root@192.168.10.1"}){
      auto r=sh(cmd);CHECK(r.status==Status::Pending);
      auto &s=sshSlots[pendingSlot].sess;
      CHECK(s.temporary() && s.pending.port==(strstr(cmd,":65535")?65535:strstr(cmd,"-p 1 ")?1:strstr(cmd,"-p 2222")?2222:22));
      Remote::current=Remote::CheckKey;poll();CHECK(page==Verify);
      viText("n");Remote::current=Remote::Finished;poll();
      CHECK(operationResult(r.operation).status==Status::Cancelled && !Profiles::ssh.count);
      run("shell");
    }
  }else if(name=="ssh.pinned"){
    sdSetupHome();saveAccount("lab.local");onlineWifi();
    auto before=Profiles::db.bytes;
    auto r=execCommand("ssh demo@lab.local");CHECK(r.status==Status::Pending);
    Remote::current=Remote::CheckKey;poll();CHECK(page==Password && !canSave);
    viText("one-time\r");CHECK(page==Login);
    Remote::current=Remote::Online;poll();CHECK(page==Shell && Profiles::db.bytes==before);
    Remote::current=Remote::Finished;poll();CHECK(page==Notice && !*sshSlots[0].meta.user);
    run("ssh guest@lab.local",Status::Pending);
    Remote::fakeSlots[0].finger[10]='X';Remote::current=Remote::CheckKey;poll();
    CHECK(page==Closing && Remote::cancels==1);Remote::current=Remote::Finished;poll();
    CHECK(sshSlots[0].sess.login.result.status==Status::Denied && Profiles::db.bytes==before);
    run("ssh lab.local",Status::Pending);Remote::current=Remote::CheckKey;poll();
    CHECK(page==Login && !sshSlots[0].sess.temporary() && !strcmp(sshSlots[0].sess.pending.password,"test-only"));
  }else if(name=="ssh.tempkey"){
    sdSetupHome();saveAccount("lab");onlineWifi();run("shell");CHECK(sh("ssh-keygen").ok() && sh("exit").ok());page=Home;
    auto before=Profiles::db.bytes;
    run("ssh -p 2222 -k demo@lab.local",Status::Pending);
    Remote::current=Remote::CheckKey;poll();CHECK(page==Verify);
    viText("y");CHECK(page==Login && sshSlots[0].sess.key);
    Remote::current=Remote::Online;poll();CHECK(page==Shell);
    run("bg");CHECK(sh("ssh -k -p 22 demo@lab.local").status==Status::Pending);
    Remote::fakeSlots[1].state=Remote::CheckKey;poll();
    CHECK(page==Login && sshSlots[1].sess.key && sshSlots[1].sess.temporary());
    Remote::fakeSlots[1].state=Remote::Online;poll();CHECK(page==Shell && fgSlot==1);
    finishFakeSsh(0);CHECK(!*sshSlots[0].meta.host && !sshSlots[0].disconnected);
    CHECK(sshSlots[1].sess.isLive() && Profiles::db.bytes==before);
  }else if(name=="alias.dots"){
    sdSetupHome();saveAccount("Vimer");
    SerialKeys keys;
    CHECK(setPcMode(true));
    feedPc(keys,":shell\rcd /connections\rcp Vimer Vimer.top\r");
    string out=drainPc();
    CHECK(out.find("ERR:")==string::npos && out.find("\nOK")==string::npos);
    CHECK(Profiles::accountByAlias("Vimer.top")>=0 && Profiles::accountByAlias("vimer.TOP")==-1);
    feedPc(keys,"exit\r");drainPc();
    CHECK(setPcMode(false));
    run("add -a my.lab ops@lab.local:2222");
    CHECK(page==Address && !strcmp(alias.text,"my.lab") && !strcmp(host.text,"lab.local"));
    viText("\x1b");
    run("shell");CHECK(sh("cd /connections").ok());
    viText("cp Vimer Vimer_top\rls\r");
    out=shellScreenText();
    CHECK(out.find("Vimer.top")!=string::npos && out.find("Vimer_top")!=string::npos);
    CHECK(!sh("cp Vimer Vimer.top").ok() && Profiles::ssh.count==3);
    CHECK(sh("exit").ok());
    CHECK(!execCommand("alias Vimer.top .").ok() && !execCommand("alias Vimer.top ..").ok());
    run("shell");
    CHECK(!sh("mkdir bad.group").ok() && !Profiles::validDeviceName("bad.name"));
    CHECK(sh("mkdir work").ok() && !sh("mv work bad.group").ok());
    CHECK(sh("touch work/a.b.c").ok() && sh("mv work/a.b.c work/d.e").ok());
    CHECK(sh("exit").ok() && execCommand("alias d.e x.y").ok());
    run("shell");CHECK(sh("cat ./work/../work/x.y").ok());
    CHECK(!sh("ssh work/x.y").ok() && !sh("touch work/..").ok());
    CHECK(Profiles::validAlias("1234567890.1234567890123"));
    CHECK(!Profiles::validAlias("1234567890.12345678901234"));
    CHECK(!Profiles::validAlias("a/b.c") && !Profiles::validAlias("a.b:c"));
    const char *path="cyberterm/backups/dots.ctbak";
    CHECK(B::save(path,version,0,"fixture")==B::Status::Ok);
    CHECK(Profiles::factoryReset() && B::load(path,"fixture")==B::Status::Ok);
    Profiles::begin();
    Profiles::Login a{},b{};
    CHECK(!T::damaged && get("Vimer",a) && get("Vimer.top",b) && a.order!=b.order);
    CHECK(!strcmp(a.finger,b.finger) && !strcmp(a.password,b.password));
#if CT_FEATURE_SCP
    CT::Scp::Spec spec{};
    CHECK(CT::Scp::parseArgs("Vimer.top:/tmp/a a", "/mnt/sd", spec).ok());
    CHECK(spec.accountIndex==Profiles::accountByAlias("Vimer.top"));
#endif
    CHECK(sh("cat work/x.y").ok() && sh("ed Vimer.top").ok());viText("q\r");
    onlineWifi();
    S::simPut("cyberterm/dots.ct","ssh Vimer.top\n");
    CHECK(sh("exit").ok());
    CHECK(execCommand("source /mnt/sd/cyberterm/dots.ct").status==Status::Confirm);
    CHECK(!strcmp(scriptPlan.target.alias,"Vimer.top"));viText("n");
    run("shell");
    CHECK(sh("ssh ./Vimer.top").status==Status::Pending && !strcmp(alias.text,"Vimer.top"));
  }else if(name=="cat"){
    sdSetupHome();run("shell");CHECK(sh("cd /connections").ok());
    viText("touch development\rmkdir work\rmv development work\rcd work\rls\rcat development\r");
    auto text=shellScreenText();
    CHECK(text.find("CT-CONNECTION 1")!=string::npos && text.find("auth=password")!=string::npos);
    CHECK(text.find("OK")==string::npos);
    CHECK(sh("touch development").ok() && Profiles::ssh.count==1);
    CHECK(sh("ssh development").status==Status::Denied);
    CHECK(sh("ssh-copy-id development").status==Status::Denied);
    CHECK(!sh("touch /work").ok() && !sh("cat /work").ok());
    CHECK(!sh("touch /development").ok() && !sh("cp development /").ok());
    CHECK(sh("cp development stage").ok() && sh("mv stage /connections").ok());
    Profiles::begin();CHECK(Profiles::ssh.count==2 && !T::damaged);
    CHECK(sh("rm /connections/stage").status==Status::Confirm);viText("y");
    CHECK(Profiles::ssh.count==1 && shellScreenText().find("Deleted")==string::npos);
    CHECK(sh("cd /mnt/sd").ok());
    S::sim().files["text"]=string(191,'x')+"中文\nend\x1b[2J";
    auto r=sh("cat text");CHECK(r.status==Status::Pending);poll();poll();
    CHECK(operationResult(r.operation).ok() && shellScreenText().find("end?[2J")!=string::npos);
    S::sim().files["bin"]=string("a\0b",3);
    r=sh("cat bin");poll();CHECK(operationResult(r.operation).status==Status::Invalid);
    S::sim().files["big"]=string(65537,'x');CHECK(!sh("cat big").ok());
    CHECK(sh("exit").ok());
    for(auto cmd:{"cat text","ed text","cp text new","touch p"}){
      S::simPut("cyberterm/bad.ct",cmd);
      CHECK(execCommand("source /mnt/sd/cyberterm/bad.ct").status==Status::Invalid);
    }
  }else if(name=="cp"){
    sdSetupHome();saveAccount("production");run("shell");CHECK(sh("cd /connections").ok());
    CHECK(sh("touch draft").ok() && sh("cp production testing").ok());
    CHECK(!sh("cp production testing").ok() && !sh("cp production sd:/bad").ok());
    CHECK(sh("cat testing").ok() && shellScreenText().find("test-only")==string::npos);
    const char *path="cyberterm/backups/safe.ctbak";
    CHECK(B::save(path,version,0,"fixture")==B::Status::Ok);
    CHECK(Profiles::factoryReset() && B::load(path,"fixture")==B::Status::Ok);
    Profiles::begin();
    Profiles::Login a{},b{};
    CHECK(get("draft",a) && !a.configured() && get("testing",a) && get("production",b));
    CHECK(a.order!=b.order && !strcmp(a.password,b.password) && !strcmp(a.finger,b.finger));
    Profiles::db.failWrite=true;CHECK(!sh("cp testing bad").ok());Profiles::db.failWrite=false;
    Profiles::begin();CHECK(Profiles::ssh.count==3 && !T::damaged);
    CHECK(sh("ed testing").ok());viText("1c\rHostName new.local\r.\rw\rq\r");
    CHECK(get("testing",a) && !*a.finger && !strcmp(a.password,b.password));
    CHECK(get("production",b) && *b.finger && !strcmp(b.host,"lab.local"));
    CHECK(sh("cd /mnt/sd").ok() && sh("mkdir dir").ok());
    auto &f=S::sim().files;f["bytes"]=string(9000,'\0');f["bytes"][5000]='\xFF';
    auto r=sh("cp bytes dir");CHECK(r.status==Status::Pending);poll();poll();poll();
    CHECK(operationResult(r.operation).ok() && f["bytes"]==f["dir/bytes"]);
    CHECK(!sh("cp bytes dir").ok());
    r=sh("cp bytes two");poll();viText("\x03");CHECK(!f.count("two") && operationResult(r.operation).status==Status::Cancelled);
    r=sh("cp bytes two");poll();f["two"]="keep";poll();poll();
    CHECK(!operationResult(r.operation).ok() && f["two"]=="keep");
    CHECK(sh("touch empty").ok());r=sh("cp empty zero");poll();
    CHECK(operationResult(r.operation).ok() && f.count("zero") && f["zero"].empty());
    // Two logins share host, port and user. Make the other alias most recent.
    CHECK(sh("cd /connections").ok() && sh("cp production mirror").ok());
    CHECK(sh("ed mirror").ok());viText("passwd\rsecond-value\rw\rq\r");
    CHECK(sh("mv production primary").ok());
    onlineWifi();CHECK(sh("ssh mirror").status==Status::Pending);
    Remote::current=Remote::CheckKey;poll();CHECK(page==Login);
    CHECK(!strcmp(sshSlots[0].sess.pending.password,"second-value"));
    Remote::current=Remote::Online;poll();CHECK(page==Shell);
    CHECK(get("primary",a) && get("mirror",b) && !strcmp(a.password,"test-only"));
    CHECK(!strcmp(b.password,"second-value") && !strcmp(a.finger,b.finger));
  }else if(name=="ed"){
    sdSetupHome();run("shell");CHECK(sh("cd /connections").ok());CHECK(!sh("ed dev").ok());
    CHECK(sh("touch dev").ok() && sh("ed dev").ok());
    viText("1,$n\r1c\rHostName example.org\r.\r3c\rUser dev\r.\rpasswd\rhidden-value\rq\r");
    CHECK(shellScreenText().find("hidden-value")==string::npos);
    Profiles::Login t{};
    CHECK(get("dev",t) && !t.configured());
    Profiles::db.failWrite=true;viText("w\r");Profiles::db.failWrite=false;
    CHECK(get("dev",t) && !t.configured());viText("w\rq\r");
    CHECK(get("dev",t) && t.configured() && !strcmp(t.password,"hidden-value") && !*t.finger);
    for(int i=0;i<CT::History::count();i++)CHECK(!strstr(CT::History::at(i),"hidden-value"));
    for(auto bad:{"Port 0","User duplicate","Unknown value","Port 65536"}){
      CHECK(sh("ed dev").ok());viText("2c\r");viText(bad);viText("\r.\rw\rQ\r");
      CHECK(get("dev",t) && t.port==22);
    }
    CHECK(sh("ed dev").ok());viText("6c\rHostKey trusted\r.\rw\rQ\r");
    CHECK(get("dev",t) && !*t.finger);
    CHECK(sh("cd /mnt/sd").ok() && sh("touch f").ok());
    auto &f=S::sim().files;
    CHECK(sh("ed f").ok());viText("0a\rone\r..\rthree\r.\r2i\rno\r\x03" "2p\r1,2d\rw\rq\r");
    CHECK(f["f"]=="three");
    f["f"]="一\r\ntwo\r\n";CHECK(sh("ed f").ok());viText("$c\rnew\r.\rw\rq\r");
    CHECK(f["f"]=="一\r\nnew\r\n");
    CHECK(sh("ed f").ok());viText("1d\r");f["f"]="external";viText("w\rq\rQ\r");CHECK(f["f"]=="external");
    for(string bad:{string(513,'x'),string(257,'\n'),string("a\r\nb\n"),string(1,0)}){
      f["f"]=bad;CHECK(!sh("ed f").ok());
    }
    f["f"]="keep";
    for(int n=0;n<100;n++){
      CHECK(sh("ed f").ok());viText("1d\rQ\r");
    }
    CHECK(f["f"]=="keep" && sh("cd /connections").ok());
    onlineWifi();CHECK(sh("ssh dev").status==Status::Pending);
    Remote::current=Remote::CheckKey;poll();CHECK(page==Verify);
    viText("\r");CHECK(page==Verify && Remote::current==Remote::CheckKey);
    viText("y");CHECK(page==Login && Remote::current==Remote::SigningIn);
    Remote::current=Remote::Online;poll();CHECK(page==Shell);
    CHECK(get("dev",t) && !strcmp(t.finger,Remote::fingerprint()) && !strcmp(t.password,"hidden-value"));
  }else if(name=="ed.copylogin"){
    sdSetupHome();saveAccount("production");
    CHECK(setPcMode(true));SerialKeys keys;onlineWifi();
    feedPc(keys,":shell\rcd /connections\rcp production testing\rcat testing\red testing\r");
    string out=drainPc();
    CHECK(out.find("CT-CONNECTION 1")!=string::npos && out.find("host=lab.local")!=string::npos && out.find("test-only")==string::npos);
    CHECK(out.find("OK\r\n")==string::npos && out.find("ed> ")!=string::npos);
    feedPc(keys,"2c\rPort 2201\r.\rw\rq\r");
    Profiles::Login src{},dst{};
    Profiles::begin();
    CHECK(get("production",src) && get("testing",dst) && src.port==22 && dst.port==2201);
    CHECK(*src.finger && !*dst.finger && !strcmp(src.password,dst.password));
    feedPc(keys,"mkdir lab\rmv testing lab\rcd lab\rls\rcat testing\rssh testing\r");
    out=drainPc();CHECK(out.find("port=2201")!=string::npos && out.find("OK\r\n")==string::npos);
    CHECK(page==Connecting && pendingSlot>=0);
    Remote::current=Remote::CheckKey;poll();CHECK(page==Verify);
    feedPc(keys,"\r");CHECK(page==Verify);
    feedPc(keys,"y");CHECK(page==Login);
    Remote::current=Remote::Online;poll();CHECK(page==Shell);
    CHECK(get("testing",dst) && !strcmp(dst.finger,Remote::fingerprint()));
    CHECK(get("production",src) && src.port==22 && !strcmp(src.finger,Remote::fingerprint()));
    out=drainPc();CHECK(out.find("test-only")==string::npos && out.find("OK\r\n")==string::npos);
  }else if(name=="ed.sessions"){
    sdSetupHome();onlineWifi();
    for(auto s:{"one","two","three","four"})saveAccount(s,s);
    for(auto s:{"one","two","three","four"})openFakeSsh(s);
    key(69,0,0);run("shell");CHECK(sh("cd /connections").ok());
    CHECK(sh("ed one").status==Status::Busy && sh("cp one other").status==Status::Busy);
    CHECK(sh("touch extra").status==Status::Busy && sh("cat one").ok());
    CHECK(sh("cd /mnt/sd").ok());auto &files=S::sim().files;
    files["file"]=string(40,'x');int buffers=liveBuffers;
    for(int i=0;i<100;i++){
      CHECK(sh("ed file").ok());viText("1d\rQ\r");
      auto r=sh("cp file dst");CHECK(r.status==Status::Pending);
      for(auto &slot:Remote::fakeSlots)slot.rx.push_back('x');
      poll();CHECK(operationResult(r.operation).ok() && files.at("dst")==files.at("file"));
      files.erase("dst");
      for(auto &slot:sshSlots)CHECK(slot.sess.isLive() && slot.term && Remote::fakeSlots[slot.sess.remoteId].rx.empty());
      CHECK(liveBuffers==buffers);
    }
    run("b 1");checkLiveKeys(*remote);
  }else if(name=="ed.guards"){
    sdSetupHome();CHECK(setPcMode(true));run("shell");CHECK(sh("cd /connections").ok());
    auto &f=S::sim().files;
    CHECK(sh("touch draft").ok() && sh("ed draft").ok());
    viText("passwd\rtest-private\r");key(69,0,0);
    CHECK(page==LocalShellPage && sh("q").status==Status::Busy);
    CHECK(drainPc().find("test-private")==string::npos);
    keyboardLost();Profiles::Login t{};CHECK(get("draft",t) && !*t.password);
    CHECK(sh("ed draft").ok());viText("3c\rUser late\r.\r");
    CHECK(T::rename(T::resolve(0,"draft"),"new")==T::Error::Ok);
    viText("w\rQ\r");CHECK(get("new",t) && !*t.user);
    CHECK(sh("ed new").ok());viText("passwd\rsecret\r");
    fakeTime+=uint32_t(idleMin)*60000+5;poll();CHECK(page==StandbyPage);
    wakeKey();CHECK(get("new",t) && !*t.password);
    CHECK(sh("cd /mnt/sd").ok());f["file"]="old";
    CHECK(sh("ed file").ok());viText("1c\rnew\r.\r");
    S::sim().diskFull=true;viText("w\r");CHECK(f["file"]=="old");
    S::sim().diskFull=false;S::sim().failCommit=true;
    viText("w\r");CHECK(f["file"]=="old" && f.size()==1);
    S::sim().failCommit=false;viText("w\rq\r");CHECK(f["file"]=="new");
    CHECK(sh("ed file").ok());viText("1d\r");S::unmount();viText("w\rQ\r");CHECK(f["file"]=="new");
    CHECK(!sh("ed file").ok() && !strcmp(sh("pwd").message,"/mnt"));
    CHECK(sh("cd sd").ok() && sh("ed file").ok());viText("1d\r");
    S::sim().failCommit=S::sim().failRollback=true;
    viText("w\rQ\r");CHECK(!f.count("file") && f.size()==1 && f.begin()->second=="new");
    CHECK(drainPc().find(f.begin()->first)!=string::npos);
    S::sim().failCommit=S::sim().failRollback=false;
    S::sim().failCleanup=true;f["file"]="orig";
    CHECK(sh("ed file").ok());viText("1d\rw\rq\rQ\r");
    CHECK(f["file"].empty() && f.size()==3 && drainPc().find(".old")!=string::npos);
  }else if(name=="cp.guards"){
    sdSetupHome();run("shell");CHECK(sh("cd /connections").ok());
    for(int i=0;i<16;i++)CHECK(sh(("touch a"+std::to_string(i)).c_str()).ok());
    CHECK(!sh("touch overflow").ok() && !sh("cp a0 overflow").ok() && sh("touch a0").ok());
    CHECK(sh("cd /mnt/sd").ok());auto &f=S::sim().files;
    f["src"]=string(5000,'x');
    for(int i=0;i<100;i++){
      auto r=sh("cp src dst");CHECK(r.status==Status::Pending);
      S::sim().diskFull=i%3==0;S::sim().shortRead=i%3==1;
      poll();if(i%3==2)viText("\x03");
      CHECK(!operationResult(r.operation).ok() && f.size()==1 && f.count("src"));
    }
    auto r=sh("cp src dst");poll();S::sim().inserted=false;poll();
    CHECK(!operationResult(r.operation).ok() && !f.count("dst"));
  }else if(name=="scp.limits"){
#if CT_FEATURE_SCP
    namespace X=CT::Scp;
    using R=X::Outcome;
    sdSetupHome();saveAccount("prod");onlineWifi();X::simReset();
    auto &sim=X::sim();auto &files=S::sim().files;
    X::Spec spec;X::Summary summary;
    auto begin=[&](const char *args){
      CHECK(X::parseArgs(args, "/mnt/sd", spec).ok());
      return X::start(spec,false,true,0,200000,65536).status;
    };
    auto finish=[&](){
      X::simStep();CHECK(X::finish(summary) && X::secretsCleared() && !sim.activeWorkers);
      return summary.outcome;
    };
    static_assert(X::Limit == 104857600ULL, "V2.4 SCP limit is 100 MiB");
    for(size_t n:{0,1,1048575,1048576}){
      files["src"]=string(n,'A');sim.remoteExists=false;
      auto status=begin("src prod:/out");
      CHECK(status==Status::Pending && finish()==R::Ok && sim.lastUploaded==files["src"]);
      sim.remoteContent=files["src"];sim.remoteExists=true;
      files.erase("dst");CHECK(begin("prod:/out dst")==Status::Pending);
      CHECK(finish()==R::Ok && files.at("dst")==sim.remoteContent);
    }
    // Over-limit (>100 MiB) upload and download must be rejected without allocating 100 MiB in host tests.
    CHECK(X::parseArgs("src prod:/out", "/mnt/sd", spec).ok());
    spec.localSize = X::Limit + 1;
    CHECK(X::start(spec,false,true,0,200000,65536).status==Status::Denied);
    sim.remoteContent="sample";sim.remoteExists=true;sim.declaredSize=int64_t(X::Limit + 1);
    files.erase("dst");CHECK(begin("prod:/out dst")==Status::Pending && finish()==R::Failed && !files.count("dst"));
    sim.declaredSize=-1;
    sim.unknownSize=true;CHECK(begin("prod:/out dst")==Status::Pending && finish()==R::Ok && files.at("dst")=="sample");
    files.erase("dst");
    sim.unknownSize=false;sim.remoteContent="sample";
    for(int i=0;i<4;i++){
      sim.failClose=i==0;sim.zeroData=i==1;sim.declaredSize=i==2?7:i==3?5:6;
      CHECK(begin("prod:/out dst")==Status::Pending && finish()==R::Failed && !files.count("dst"));
    }
    sim.declaredSize=-1;files["dst"]="before";
    CHECK(begin("prod:/out dst")==Status::Confirm);files["dst"]="after!";
    CHECK(X::start(spec,true,true,0,200000,65536).status==Status::Denied && files["dst"]=="after!");
    CHECK(begin("prod:/out dst")==Status::Confirm);
    CHECK(X::start(spec,true,true,0,200000,65536).status==Status::Pending);
    CHECK(finish()==R::Ok && files["dst"]=="sample");
    // T32: failed installation, rollback, old file and temporary file cleanup.
    auto overwrite=[&](){
      CHECK(begin("prod:/out dst")==Status::Confirm);
      CHECK(X::start(spec,true,true,0,200000,65536).status==Status::Pending);
      CHECK(finish()==R::Failed);
    };
    files["dst"]="original";
    S::sim().failCommit=true;overwrite();
    CHECK(files["dst"]=="original" && !*summary.cleanupNote);
    S::sim().failRollback=true;overwrite();
    CHECK(!files.count("dst") && strstr(summary.cleanupNote,".old"));
    CHECK(files.at(string(summary.cleanupNote).substr(strlen("Recovery: ")))=="original");
    S::sim().failCommit=S::sim().failRollback=false;
    files["dst"]="older";S::sim().failCleanup=true;overwrite();
    CHECK(files["dst"]=="sample" && strstr(summary.cleanupNote,".old"));
    S::sim().failCleanup=false;S::sim().failTempCleanup=true;sim.failClose=true;
    overwrite();CHECK(files["dst"]=="sample" && strstr(summary.cleanupNote,".tmp"));
    S::sim().failTempCleanup=sim.failClose=false;
    files["src"]="123";
    CHECK(begin("src prod:/out")==Status::Pending && finish()==R::NeedOverwrite);
    sim.remoteContent="change";
    CHECK(X::start(spec,true,true,0,200000,65536).status==Status::Pending && finish()==R::Failed);
    sim.remoteExists=false;
    for(auto s:{"1234","12"}){
      CHECK(begin("src prod:/out")==Status::Pending);files["src"]=s;CHECK(finish()==R::Failed);
    }
    CHECK(X::start(spec,false,true,4,200000,65536).status==Status::Busy);
    Remote::fakeKeyGenOk=true;run("shell");CHECK(sh("ssh-keygen").ok() && sh("exit").ok());
    Profiles::Login t{};CHECK(get("prod",t));strcpy(t.password,Profiles::Login::KeyMarker);
    CHECK(Profiles::ssh.put(0,t));
    sim.failStart=true;CHECK(begin("src prod:/out")==Status::Failed);
    CHECK(X::secretsCleared() && X::state()==X::State::Idle);
    sim.failStart=false;CHECK(begin("src prod:/out")==Status::Pending);X::cancel();
    CHECK(finish()==R::Cancelled);
#endif
  }else if(name=="history"){
    namespace H=CT::History;
    // Bare history lists current-mode visible history (or NoHistory); invalid flags still rejected.
    CHECK(execCommand("history").ok());
    CHECK(execCommand("history -x").status==Status::Invalid);
    CHECK(execCommand("history -c extra").status==Status::Invalid);
    sdSetupHome();
    S::simPut("cyberterm/clear.ct","history -c\n");
    CHECK(execCommand("source /mnt/sd/cyberterm/clear.ct").status==Status::Invalid);
    CHECK(Profiles::savePin("4821"));
    run("lock");CHECK(page==PinUnlock);
    CHECK(execCommand("history -c").status==Status::Denied);
    viText("4821\r");CHECK(page==Home);
    // Record commands (including failed known commands per V2.7 UX-02), save to SD, cancel clear preserves everything, confirm clears RAM + SD.
    run("info");page=Home;run("version");page=Home;
    CHECK(H::count()==4 && !strcmp(H::at(0),"version") && !strcmp(H::at(1),"info") && !strcmp(H::at(2),"lock") &&
          !strcmp(H::at(3),"source /mnt/sd/cyberterm/clear.ct"));
    fakeTime+=H::SaveDelay+H::ProbeDelay+100;poll();
    CHECK(S::sim().files.count("cyberterm/.history"));
    CHECK(execCommand("history -c").status==Status::Confirm && page==HistoryConfirm);
    U8G2 screen;draw(&screen);
    CHECK(screen.text.find("/cyberterm/.history")!=string::npos);
    viText("n");CHECK(page==Home && H::count()==4 && S::sim().files.count("cyberterm/.history"));
    // PC Human & Protocol modes (PIN is active, so entering PC mode prompts for PIN).
    SerialKeys keys;
    CHECK(setPcMode(true,PcOutput::Human));
    feedPc(keys,"4821\r");drainPc();
    feedPc(keys,":shell\rpwd\rhistory -c\r");
    string out=drainPc();
    CHECK(page==HistoryConfirm && out.find(CT_TEXT(ConfirmOnDevice))!=string::npos && out.find("CONFIRM")==string::npos);
    feedPc(keys,"y");out=drainPc();
    // Shell history cleared while Vi history remains intact!
    CHECK(page==LocalShellPage && out=="~> " && H::count(H::Mode::Shell)==0 && H::count(H::Mode::Vi)==5);
    feedPc(keys,"exit\r");drainPc();
    // Now clear Vi history too -> SD file removed!
    feedPc(keys,":history -c\r");drainPc();
    feedPc(keys,"y");drainPc();
    CHECK(H::count(H::Mode::Vi)==0);
    // Protocol mode with no SD card -> CONFIRM then ERROR HistoryRamOnly.
    CHECK(setPcMode(false));
    CHECK(setPcMode(true,PcOutput::Protocol));
    feedPc(keys,"4821\r");drainPc();
    S::sim().inserted=false;S::unmount();
    feedPc(keys,":shell\rpwd\r");drainPc();
    CHECK(H::count(H::Mode::Shell)>=1);
    feedPc(keys,"history -c\r");out=drainPc();
    CHECK(page==HistoryConfirm && out.find("CONFIRM on device\r\n")!=string::npos);
    feedPc(keys,"y");out=drainPc();
    CHECK(page==LocalShellPage && H::count(H::Mode::Shell)==0 && out.find("ERROR ")!=string::npos &&
          out.find(CT_TEXT(HistoryRamOnly))!=string::npos);
  }else if(name=="history.ram"){
    namespace H=CT::History;
    // No SD card at all: 100-entry ring buffer, eviction, dedup, >128B, mode-tagged isolation.
    CHECK(!S::isMounted() && H::bufferBytes()<=16*1024);
    run("shell");
    // Consecutive dedup & non-consecutive kept, leading/trailing spaces trimmed.
    CHECK(sh("  pwd  ").ok() && sh("pwd").ok() && sh("ls /").ok() && sh("pwd").ok());
    CHECK(H::count(H::Mode::Shell)==3 && !strcmp(H::at(H::Mode::Shell,0),"pwd") &&
          !strcmp(H::at(H::Mode::Shell,1),"ls /") && !strcmp(H::at(H::Mode::Shell,2),"pwd"));
    // >128B command still executes normally (up to CommandLimit), never truncated into history.
    string longCmd="hostname"+string(120,' ')+"LabA";
    CHECK(longCmd.size()>H::MaxLine && sh(longCmd.c_str()).ok() && H::count(H::Mode::Shell)==3);
    // Exact 128B command is accepted into history.
    string exact128="hostname"+string(116,' ')+"LabB";
    CHECK(exact128.size()==H::MaxLine && sh(exact128.c_str()).ok() && !strcmp(H::at(H::Mode::Shell,0),exact128.c_str()));
    // Push 105 distinct valid commands -> capacity capped at 100, oldest evicted.
    for(int i=0;i<105;++i){
      char cmd[32];snprintf(cmd,sizeof cmd,"hostname node_%03d",i);
      CHECK(sh(cmd).ok());
    }
    CHECK(H::count()==int(H::Capacity));
    CHECK(!strcmp(H::at(H::Mode::Shell,0),"hostname node_104") && !strcmp(H::at(H::Mode::Shell,99),"hostname node_005"));
    // Shell Up/Down recalls newest first and clears on Down past 0.
    key(82,0,0);CHECK(!strcmp(shellField.text,"hostname node_104"));
    key(82,0,0);CHECK(!strcmp(shellField.text,"hostname node_103"));
    key(81,0,0);CHECK(!strcmp(shellField.text,"hostname node_104"));
    key(81,0,0);CHECK(!shellField.text[0]);
    // Vi command mode maintains isolated Vi history (does not pull Shell commands).
    CHECK(sh("exit").ok() && page==Home);
    run("info");page=Home;run("version");page=Home;
    key(0,0,':');key(82,0,0);CHECK(!strcmp(cmdField.text,"version"));
    key(82,0,0);CHECK(!strcmp(cmdField.text,"info"));
    key(81,0,0);CHECK(!strcmp(cmdField.text,"version"));
    key(81,0,0);CHECK(!cmdField.text[0]);
    key(41,0,0);
  }else if(name=="history.sd"){
    namespace H=CT::History;
    sdSetupHome();
    // Boot does not mount SD.
    H::begin(fakeTime);
    CHECK(!S::isMounted() && H::count()==0);
    run("shell");
    CHECK(sh("pwd").ok() && sh("ls").ok() && sh("uname -a").ok());
    // Not written before SaveDelay.
    fakeTime+=H::ProbeDelay;poll();
    CHECK(!S::sim().files.count("cyberterm/.history"));
    // Written in one batch after SaveDelay.
    fakeTime+=H::SaveDelay+H::ProbeDelay;poll();
    CHECK(S::sim().files.count("cyberterm/.history") && !S::sim().files.count("cyberterm/.history.tmp") &&
          !S::sim().files.count("cyberterm/.history.old"));
    // Simulated reboot restores all 4 commands (1 Vi + 3 Shell) in newest-first order.
    H::begin(fakeTime);
    CHECK(H::count()==0);
    fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count()==4 && H::count(H::Mode::Shell)==3 && H::count(H::Mode::Vi)==1);
    CHECK(!strcmp(H::at(H::Mode::Shell,0),"uname -a") && !strcmp(H::at(H::Mode::Shell,1),"ls") &&
          !strcmp(H::at(H::Mode::Shell,2),"pwd") && !strcmp(H::at(H::Mode::Vi,0),"shell"));
    // Clear Vi history preserves Shell history; clearing Shell too removes all files!
    S::simPut("cyberterm/.history.tmp","stale");
    S::simPut("cyberterm/.history.old","stale");
    run("history -c",Status::Confirm);viText("y");
    CHECK(H::count(H::Mode::Vi)==0 && H::count(H::Mode::Shell)==3);
    CHECK(sh("history -c").status==Status::Confirm && page==HistoryConfirm);
    viText("y");
    CHECK(page==LocalShellPage && H::count()==0);
    CHECK(!S::sim().files.count("cyberterm/.history") && !S::sim().files.count("cyberterm/.history.tmp") &&
          !S::sim().files.count("cyberterm/.history.old"));
    H::begin(fakeTime);fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count()==0);
  }else if(name=="history.faults"){
    namespace H=CT::History;
    sdSetupHome();
    // 1. Corrupt .history must not crash, must degrade to RAM, must not overwrite corrupt file.
    for(string bad:{string("short"),string("BAD11234"),string("CTH2\x00\x00\x00\x00Sls\0",12),
                    string("CTH2\x00\x00\x00\x00S",9)+string(130,'a')+string(1,'\0')}){
      S::sim().files["cyberterm/.history"]=bad;
      H::begin(fakeTime);
      run("info");page=Home;
      fakeTime+=H::SaveDelay+H::RetryDelay;poll();
      CHECK(H::count()==1 && !strcmp(H::at(0),"info"));
      CHECK(S::sim().files["cyberterm/.history"]==bad);
    }
    S::sim().files.erase("cyberterm/.history");
    // 2. Write failure (diskFull / failCommit) degrades to RAM and recovers when writable.
    H::begin(fakeTime);
    run("info");page=Home;
    S::sim().diskFull=true;
    fakeTime+=H::SaveDelay+H::RetryDelay;poll();
    CHECK(H::count()==1 && !S::sim().files.count("cyberterm/.history"));
    S::sim().diskFull=false;S::sim().failCommit=true;
    fakeTime+=H::RetryDelay;poll();
    CHECK(H::count()==1 && !S::sim().files.count("cyberterm/.history"));
    S::sim().failCommit=false;
    fakeTime+=H::RetryDelay;poll();
    CHECK(S::sim().files.count("cyberterm/.history"));
    // 3. Recovery from .old when power lost between FAT renames.
    S::sim().files["cyberterm/.history.old"]=S::sim().files["cyberterm/.history"];
    S::sim().files.erase("cyberterm/.history");
    H::begin(fakeTime);
    fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count()==1 && !strcmp(H::at(0),"info") && S::sim().files.count("cyberterm/.history"));
    // 4. Power loss before SaveDelay loses uncommitted command, preserves committed snapshot.
    run("version");page=Home;
    CHECK(H::count()==2);
    H::begin(fakeTime);
    fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count()==1 && !strcmp(H::at(0),"info"));
  }else if(name=="history.swap"){
    namespace H=CT::History;
    // 1. Commands typed before card insert merge into card once attached.
    run("info");page=Home;
    CHECK(H::count()==1);
    sdSetupHome();S::sim().serial=10;
    fakeTime+=H::SaveDelay+H::RetryDelay;poll();
    CHECK(S::sim().files.count("cyberterm/.history"));
    string cardA=S::sim().files["cyberterm/.history"];
    // 2. Card A has an uncommitted command; swap to Card B -> Card A's pending does NOT leak to Card B.
    run("version");page=Home;
    S::unmount();S::sim().serial=20;S::sim().files.clear();S::sim().dirs.clear();S::simMkdir("cyberterm");
    fakeTime+=H::SaveDelay+H::RetryDelay;poll();
    CHECK(!S::sim().files.count("cyberterm/.history"));
    run("home");page=Home;
    fakeTime+=H::SaveDelay+H::RetryDelay;poll();
    CHECK(S::sim().files.count("cyberterm/.history"));
    // Verify Card B only has "home", not "version" or "info".
    H::begin(fakeTime);fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count()==1 && !strcmp(H::at(0),"home"));
    // 3. Swap card during history -c confirmation -> rejected with TargetChanged.
    CHECK(execCommand("history -c").status==Status::Confirm && page==HistoryConfirm);
    S::unmount();S::sim().serial=10;S::sim().files["cyberterm/.history"]=cardA;
    viText("y");
    CHECK(page==Home && H::count()==1 && strstr(hint,"Target changed"));
    CHECK(S::sim().files["cyberterm/.history"]==cardA);
    // 4. Remove card during history -c confirmation -> RAM cleared, HistoryRamOnly, old card won't silently reload.
    CHECK(execCommand("history -c").status==Status::Confirm && page==HistoryConfirm);
    S::sim().inserted=false;S::unmount();
    viText("y");
    CHECK(page==Home && H::count()==0 && !strcmp(hint,CT_TEXT(HistoryRamOnly)));
    S::sim().inserted=true;S::sim().serial=10;S::sim().files["cyberterm/.history"]=cardA;
    fakeTime+=H::RetryDelay;poll();
    CHECK(H::count()==0 && S::sim().files["cyberterm/.history"]==cardA);
    // 5. Inserting a fresh empty card after offline clear allows normal saving again.
    S::unmount();S::sim().serial=30;S::sim().files.clear();S::sim().dirs.clear();S::simMkdir("cyberterm");
    run("info");page=Home;
    fakeTime+=H::SaveDelay+H::RetryDelay;poll();
    CHECK(S::sim().files.count("cyberterm/.history"));
    run("version");page=Home;
    fakeTime+=H::SaveDelay+H::RetryDelay;poll();
    H::begin(fakeTime);fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count()==2 && !strcmp(H::at(0),"version") && !strcmp(H::at(1),"info"));
  }else if(name=="history.security"){
    namespace H=CT::History;
    sdSetupHome();onlineWifi();saveAccount("lab");run("shell");
    // Sensitive commands, unknown commands, invalid commands, @ addresses, PEM markers excluded.
    for(auto cmd:{"pin","passwd","passwd 1234","key","ssh-keygen","save bak","load","add","new",
                  "ssh root@10.0.0.1","connect root@10.0.0.1:22","alias lab bad@x",
                  "del demo@lab.local","boguspass123","pwd extra_invalid","-----BEGIN KEY-----"}){
      sh(cmd);
      if(page==Connecting){
        Remote::current=Remote::CheckKey;poll();
        if(page==Verify)viText("n");
        Remote::current=Remote::Finished;poll();
      }
      if(shellPasswd.active())key(6,0x01,0);
      if(page!=LocalShellPage)page=LocalShellPage;
    }
    // ed text & passwd never recorded.
    CHECK(sh("touch /connections/sec").ok() && sh("ed /connections/sec").ok());
    viText("1c\rHostName h.local\r.\rpasswd\rtop-secret-pw\rw\rq\r");
    CHECK(sh("exit").ok());
    // Script steps never recorded.
    S::simPut("cyberterm/s.ct","sound on\n");
    CHECK(execCommand("source /mnt/sd/cyberterm/s.ct").status==Status::Confirm);
    viText("y");
    for(int i=0;i<H::count();++i){
      const char *e=H::at(i);
      CHECK(!strstr(e,"top-secret-pw") && !strchr(e,'@') &&
            !strstr(e,"pin") && !strstr(e,"passwd") && !strstr(e,"key") && !strstr(e,"save") &&
            !strstr(e,"load") && !strstr(e,"add") && !strstr(e,"sound on") && !strstr(e,"-----"));
    }
    // Flush to SD and verify file contents contain zero secrets and zero unknown commands.
    fakeTime+=H::SaveDelay+H::ProbeDelay;poll();
    const string &raw=S::sim().files["cyberterm/.history"];
    CHECK(!raw.empty() && raw.find("top-secret-pw")==string::npos && raw.find("boguspass123")==string::npos &&
          raw.find('@')==string::npos && raw.find("sound on")==string::npos);
    // Tampered CTH2 card file with disallowed commands: restore filters them out and never executes them.
    string payload("Sssh root@evil\0Sbogus\0Spwd\0",27);
    string img=string("CTH2\0\0\0\0",8)+payload;
    uint32_t h=2166136261u;
    for(size_t i=8;i<img.size();++i)h=(h^uint8_t(img[i]))*16777619u;
    for(int i=0;i<4;++i)img[4+i]=char(h>>(8*i));
    int startsBefore=Remote::starts;
    S::sim().files["cyberterm/.history"]=img;
    H::begin(fakeTime);fakeTime+=H::ProbeDelay;poll();
    CHECK(H::count()==1 && !strcmp(H::at(H::Mode::Shell,0),"pwd") && Remote::starts==startsBefore);
  }else if(name=="reboot"){
    namespace H=CT::History;
    // Verify Chinese Wi-Fi translation uses "无线网络".
    run("language zh_CN");
    CHECK(!strcmp(CT_TEXT(WiFi),"无线网络") && !strcmp(CT_TEXT(SettingsWifi),"2   无线网络") &&
          !strcmp(CT_TEXT(WiFiOnline),"无线网络已连接"));
    run("language en_US");
    // Arguments rejected; script rejected; locked rejected; active SSH rejected.
    CHECK(execCommand("reboot now").status==Status::Invalid && !ESP.restarts);
    sdSetupHome();
    S::simPut("cyberterm/rb.ct","reboot\n");
    CHECK(execCommand("source /mnt/sd/cyberterm/rb.ct").status==Status::Invalid && !ESP.restarts);
    CHECK(Profiles::savePin("4821"));
    run("lock");CHECK(page==PinUnlock && execCommand("reboot").status==Status::Denied);
    viText("4821\r");CHECK(page==Home);
    onlineWifi();saveAccount("lab");openFakeSsh("lab");key(69,0,0);
    CHECK(execCommand("reboot").status==Status::Busy && !ESP.restarts);
    finishFakeSsh(0);page=Home;
    // Ambiguous 're' rejected; 'reb' resolves uniquely to reboot.
    CHECK(execCommand("re").status==Status::Invalid);
    CHECK(execCommand("reb").status==Status::Confirm && page==RebootConfirm);
    U8G2 screen;draw(&screen);
    CHECK(screen.text.find("Reboot device now?")!=string::npos);
    // Enter, n, Esc cancel without restarting.
    key(40,0,0);CHECK(page==Home && !ESP.restarts);
    CHECK(execCommand("reboot").status==Status::Confirm && page==RebootConfirm);
    viText("n");CHECK(page==Home && !ESP.restarts);
    // Confirm with y unmounts SD, calls ESP.restart(), and does not enter command history.
    CHECK(S::ensureMounted()==S::Error::Ok && S::isMounted());
    CHECK(execCommand("reboot").status==Status::Confirm && page==RebootConfirm);
    viText("y");
    CHECK(ESP.restarts==1 && !S::isMounted() && page==Home);
    for(int i=0;i<H::count();++i)CHECK(!strstr(H::at(i),"reboot") && strcmp(H::at(i),"reb")!=0);
    // PC Protocol mode emits CONFIRM then OK on y (from Vi :reboot).
    SerialKeys keys;
    CHECK(setPcMode(true,PcOutput::Protocol));
    feedPc(keys,"4821\r");drainPc();
    feedPc(keys,":reboot\r");
    string out=drainPc();
    CHECK(page==RebootConfirm && out.find("CONFIRM on device\r\n")!=string::npos);
    feedPc(keys,"y");out=drainPc();
    CHECK(ESP.restarts==2 && out.find("OK\r\n")!=string::npos);
  }else return false;
  return true;
}
