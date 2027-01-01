#pragma once
#include "src/services/Buffers.h"
#include "src/command/LocalFeedback.h"
#include <memory>

// Fixture only: no driver or terminal is created by the real window table.
// The launcher must unwind in reverse acquisition order before aborting.
struct PreparedApplication {
  struct Resource {
    int &live;
    int order;
    explicit Resource(int &counter):live(counter),order(++counter){}
    ~Resource(){CHECK(live==order);--live;}
  };
  static CT::Status attempt(CT::Buffers::Window &window,CT::Buffers::Ref ticket,
                            int failAt,int &live){
    using CT::Status;
    auto source=window.front();
    std::unique_ptr<Resource> display,channel;
    if(failAt==0)return Status::Failed;
    display.reset(new Resource(live));
    if(failAt==1)return Status::Failed;
    channel.reset(new Resource(live));
    return window.commit(ticket,source,{true,false,0}); // locked during preparation
  }
};

static void testV30(){
  namespace A=CT::Apps;
  namespace B=CT::Buffers;
  using Kind=A::Type;
  constexpr B::Access open{false,false,0}, locked{true,false,0}, busy{false,true,0};
  CHECK(A::count==5 && A::menuCount==4 && !A::item(4) && !A::find(Kind::Count));
  unsigned owners[9]{};
  for(const auto &d:A::definitions){
    CHECK(A::find(d.type)==&d);
    for(auto lang:{CT::I18n::Language::English,CT::I18n::Language::SimplifiedChinese}){
      CHECK(CT::I18n::setLanguage(lang,false));
      CHECK(*CT::I18n::tr(d.title));
    }
    for(unsigned i=1;i<=8;++i)if(d.contains(i))++owners[i];
  }
  for(int i=1;i<=8;++i)CHECK(owners[i]==1);
  for(unsigned i=0;i<A::menuCount;++i){
    auto app=A::item(i);
    CHECK(app && app->badge);
    if(!app->menuCommand){CHECK(app->type==Kind::Settings);continue;}
    for(auto origin:{CT::Origin::Vi,CT::Origin::Menu,CT::Origin::Script}){
      CT::Context ctx{};
      ctx.locked=true;
      CT::Request req{app->menuCommand,"",origin};
      CHECK(CT::commands.submit(req,ctx).status==Status::Denied);
      ctx.locked=false;
      ctx.session=true;
      if(origin==CT::Origin::Script)CHECK(CT::commands.submit(req,ctx).status==Status::Denied);
      else if(app->type==Kind::Tty)CHECK(CT::commands.submit(req,ctx).status==Status::Busy);
    }
  }
  char output[48]{};
  CT::Result result{Status::Ok,"unused",0,42,"ms"};
  CHECK(!strcmp(CT::LocalFeedback::message(result,output),"42 ms"));
  CHECK(!CT::LocalFeedback::message({},output));
  CHECK(CT::LocalFeedback::errorTone(Status::Busy));
  CHECK(!CT::LocalFeedback::errorTone(Status::Cancelled));
  CHECK(page==Home && !shellTerm);

  B::Window w;
  auto root=w.front();
  CHECK(root.id==5 && w.cycle(-1,open)==Status::Ok && w.front()==root);
  CHECK(w.toggle(open)==Status::Failed && w.close(root,{},open)==Status::Denied);
  B::Ref ticket;
  CHECK(w.reserve(Kind::Ssh,5,open,ticket)==Status::Invalid);
  CHECK(w.reserve(Kind::Shell,6,locked,ticket)==Status::Denied);
  CHECK(w.reserve(Kind::Shell,6,busy,ticket)==Status::Busy);

  // Simulate a terminal and a second allocation. The application unwinds
  // resources before releasing the ticket, even if policy changed mid-start.
  int held=0;
  for(int failAt=0;failAt<=2;failAt++){
    CHECK(w.reserve(Kind::Shell,6,open,ticket)==Status::Pending);
    CHECK(!w.lookup(6).id);
    auto status=PreparedApplication::attempt(w,ticket,failAt,held);
    CHECK(status==(failAt==2?Status::Denied:Status::Failed));
    CHECK(!held && w.matches(ticket,B::Phase::Preparing));
    CHECK(w.abort(ticket) && !w.abort(ticket));
    CHECK(!held && w.front()==root && !w.alternate().id);
  }
  auto start=[&](Kind t,unsigned id){
    B::Ref r;
    CHECK(w.reserve(t,id,open,r)==Status::Pending);
    CHECK(w.commit(r,w.front(),open)==Status::Ok);
    CHECK(w.front()==r && w.lookup(id)==r);
    return r;
  };
  auto one=start(Kind::Ssh,1);
  auto three=start(Kind::Ssh,3);
  auto local=start(Kind::Shell,6);
  CHECK(!w.abort(ticket) && w.commit(ticket,local,open)==Status::Failed);
  CHECK(w.cycle(1,open)==Status::Ok && w.front()==one);
  CHECK(w.cycle(-1,open)==Status::Ok && w.front()==local);
  CHECK(w.toggle(open)==Status::Ok && w.front()==one);
  CHECK(w.toggle(open)==Status::Ok && w.front()==local);
  CHECK(w.select(local,open)==Status::Ok && w.alternate()==one);
  CHECK(w.select(one,locked)==Status::Denied && w.cycle(1,busy)==Status::Busy);
  CHECK(w.select(one,{false,false,1})==Status::Denied && w.front()==local);
  CHECK(w.cycle(1,{false,false,1})==Status::Ok && w.front()==three);
  CHECK(w.reserve(Kind::Ssh,2,open,ticket)==Status::Pending);
  CHECK(w.select(one,open)==Status::Ok);
  CHECK(w.commit(ticket,three,open)==Status::Failed && w.abort(ticket));

  auto two=start(Kind::Ssh,2);
  CHECK(w.disconnected(two)==Status::Pending && w.front()==root);
  CHECK(w.reserve(Kind::Ssh,2,open,ticket)==Status::Busy);
  CHECK(w.disconnected(two)==Status::Failed && w.released(two) && !w.released(two));
  auto replacement=start(Kind::Ssh,2);
  CHECK(w.close(two,root,open)==Status::Failed && !w.released(two));
  CHECK(w.front()==replacement && replacement.generation!=two.generation);
  start(Kind::Ssh,4);
  auto settings=start(Kind::Settings,7);
  auto tty=start(Kind::Tty,8);
  CHECK(w.reserve(Kind::Tty,8,open,ticket)==Status::Busy);
  for(int i=0;i<1000;++i){
    CHECK(w.cycle(1,open)==Status::Ok && w.front().id==i%8+1);
    for(int id=1;id<=8;++id)CHECK(w.lookup(id).id==id);
  }
  CHECK(w.close(settings,root,open)==Status::Pending && w.front()==tty);
  CHECK(!w.alternate().id && w.released(settings));
  CHECK(w.close(tty,three,open)==Status::Pending && w.front()==root);
  CHECK(w.released(tty));
  CHECK(w.select(three,open)==Status::Ok && w.close(three,local,open)==Status::Pending);
  CHECK(w.front()==local && w.released(three));
  printf("Window=%zu Ref=%zu Definitions=%zu\n",sizeof w,sizeof ticket,sizeof A::definitions);
}

static void testM3(const string &name){
  namespace S=CT::Storage;
  auto sh=[](const char *s){return execShellLine(s);};
  auto pwd=[&](){return string(sh("pwd").message);};
  auto vi=[](const char *s){key(69,0,0);viText(":");viText(s);viText("\r");};
  if(name=="v30.review"){
    sdSetupHome();run("shell");
    CHECK(sh("mkdir work").ok() && sh("cd work").ok());
    auto error=sh("cd missing").status;
    CHECK(error!=Status::Ok);
    viText("pwd");key(80,0,0);
    for(auto language:{"language zh_CN","language en_US"}){
      vi("home");run(language);run("b 6");
      CHECK(page==LocalShellPage && shellField.pos==2 && !strcmp(shellField.text,"pwd"));
      CHECK(pwd()=="/home/work" && sh("cd missing").status==error);
      CHECK(pwd()=="/home/work");
    }
    key(6,1,0);vi("home");
    onlineWifi();saveAccount("first");saveAccount("second");
    int first=openFakeSsh("first"),second=openFakeSsh("second");
    vi("b 6");CHECK(sh("kill 1").status==Status::Confirm);
    finishFakeSsh(first);CHECK(page==LocalShellPage);
    // The allocator preserves the disconnected notice until the other IDs are busy.
    saveAccount("third");saveAccount("fourth");
    openFakeSsh("third");openFakeSsh("fourth");
    int replacement=openFakeSsh("first");CHECK(replacement==first);
    vi("b 6");key(28,0,'y');poll();
    CHECK(sshSlots[replacement].sess.isLive() && sshSlots[second].sess.isLive());
    CHECK(!strcmp(shellField.text,"y"));
    return;
  }
  if(name=="v30.home"){
    run("shell");
    CHECK(pwd()=="/home" && !sh("ls").ok() && !sh("touch new").ok());
    CHECK(sh("cd /home/..").ok() && pwd()=="/" && sh("cd").ok());
    S::sim().inserted=true;S::sim().dirs.clear();
    CHECK(!sh("ls").ok() && !sh("mkdir -p ~/one/two").ok() && S::sim().dirs.empty());
    S::simPut("cyberterm","keep");
    CHECK(!sh("ls").ok() && !sh("touch child").ok() && S::sim().files.at("cyberterm")=="keep");
    S::simReset();S::sim().inserted=true;S::sim().dirs.clear();
    CHECK(sh("mkdir /mnt/sd/cyberterm").ok() && sh("mkdir ~/work").ok());
    CHECK(sh("cd ~/work").ok() && pwd()=="/home/work" && sh("cd -").ok() && pwd()=="/home");
    CHECK(sh("cd -").ok() && pwd()=="/home/work" && sh("cd /mnt/sd/cyberterm/..").ok() && pwd()=="/mnt/sd");
    CHECK(sh("cd -").ok() && pwd()=="/home/work");
    S::simPut("cyberterm/work/a","unchanged");
    CHECK(!sh("cat a > /mnt/sd/CYBERTERM/work/A").ok());
    CHECK(!sh("cp /mnt/sd/cyberterm/work/a ~/work/a").ok());
    CHECK(!sh("rm ~/.HISTORY").ok() && !sh("mv /mnt/sd/cyberterm /mnt/sd/new").ok());
    CHECK(S::sim().files.at("cyberterm/work/a")=="unchanged");
    viText("cat ~/wo");key(43,0,0);CHECK(!strcmp(shellField.text,"cat ~/work/"));key(6,1,0);
    vi("home");S::unmount();++S::sim().serial;run("b 6");
    CHECK(pwd()=="/home" && !sh("cd -").ok());
    return;
  }
  sdSetupHome();
  if(name=="v30.window"){
    run("b 6",Status::Failed);run("b 7",Status::Failed);run("b 8",Status::Failed);
    auto free=ESP.freePsram;ESP.freePsram=0;
    run("sh",Status::Failed);CHECK(!shellTerm && page==Home);ESP.freePsram=free;
    run("sh");auto term=shellTerm;
    for(unsigned cols:{49u,50u,51u,unsigned(CT::CommandLimit)+3u}){
      string line(cols-3,'a');
      viText(line.c_str());
      CHECK(shellField.pos==line.size() && shellCursorRow==cols/Terminal::cols);
      key(74,0,0);CHECK(shellField.pos==0 && shellCursorRow==0);
      key(77,0,0);CHECK(shellField.pos==line.size());
      key(42,0,0);CHECK(shellField.pos==line.size()-1);
      key(24,1,0);
    }
    CHECK(sh("mkdir work").ok() && sh("cd work").ok());
    viText("passwd secret");vi("home");run("sh");CHECK(!*shellField.text);
    vi("accounts");CHECK(page==Accounts);run("b 6");CHECK(pwd()=="/home/work");
    viText("pwd");key(80,0,0);
    vi("home");CHECK(page==Home);run("accounts");run("b 6");
    CHECK(page==LocalShellPage && !strcmp(shellField.text,"pwd") && shellField.pos==2);
    key(40,0,0);CHECK(!*shellField.text && shellScreenText().find("/home/work")!=string::npos);
    CHECK(sh("cd -").ok() && pwd()=="/home" && sh("cd -").ok() && pwd()=="/home/work");
    for(int i=0;i<10;++i){
      viText("exit\r");CHECK(page==(i?Home:Accounts));
      run("home");run("sh");CHECK(shellTerm==term && pwd()=="/home/work");
    }
    auto text=shellScreenText();CHECK(text.find("CyberTerm ")==text.rfind("CyberTerm "));
    vi("home");viText("4");CHECK(page==Settings);viText("j");int pos=option;
    run("b 6");vi("b 7");CHECK(page==Settings && option==pos);
    viText("q");CHECK(page==Home);run("b 7",Status::Failed);
    run("tty");vi("home");run("b 8");CHECK(page==Cable);
    vi("home");CHECK(setPcMode(true));run("b 8",Status::Failed);
    CHECK(setPcMode(false));run("sh");viText("unknown-private");
    CHECK(Profiles::savePin("4821"));vi("lock");CHECK(page==PinUnlock && !shellTerm && !*shellField.text);
    return;
  }
  CHECK(name=="v30.route");
  onlineWifi();saveAccount("one");saveAccount("two","second");
  run("tty");vi("home");run("shell");
  Remote::fakeKeyGenOk=true;CHECK(sh("ssh-keygen").ok());
  CHECK(sh("cd /proc").ok());viText("pwd");key(80,0,0);vi("home");
  int one=openFakeSsh("one"),two=openFakeSsh("two");
  vi("b 1");vi("bn");CHECK(page==Shell && fgSlot==two);
  vi("b#");CHECK(page==Shell && fgSlot==one);
  key(69,0,0);run("b 8",Status::Busy);run("tty",Status::Busy);
  run("home");viText("4");run("q");CHECK(page==Home && sshSlots[one].sess.isLive());
  run("b 6");CHECK(!strcmp(shellField.text,"pwd") && shellField.pos==2 && pwd()=="/proc");
  finishFakeSsh(two);CHECK(page==LocalShellPage && !strcmp(shellField.text,"pwd"));
  key(6,1,0);CHECK(sh("kill 5").status==Status::Invalid);
  CHECK(sh("kill all").status==Status::Confirm);finishFakeSsh(one);
  CHECK(page==LocalShellPage && !Remote::anyActive());
  vi("b 8");CHECK(page==Cable);
  vi("home");
  one=openFakeSsh("one");two=openFakeSsh("two");
  vi("b 6");
  CHECK(sh("ssh-copy-id one").status==Status::Confirm);
  key(28,0,'y');CHECK(page==Shell && fgSlot==one && keyCmdLen);
  auto &dest=Remote::fakeSlots[sshSlots[one].sess.remoteId].tx;
  auto &other=Remote::fakeSlots[sshSlots[two].sess.remoteId].tx;
  dest.clear();other.clear();
  string pending(keyCmd,keyCmdLen);
  run("b "+std::to_string(two+1));CHECK(fgSlot==two);poll();poll();
  CHECK(string(dest.begin(),dest.end())==pending && other.empty());
}
