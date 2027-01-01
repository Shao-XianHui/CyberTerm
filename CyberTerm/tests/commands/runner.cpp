// One process per case. Link the same Launcher and registry as the board.
#include "LauncherState.h"
#if CT_RLCD_42C
#include "Display.h"
#endif
#include "src/services/Operation.h"
#include "fake_remote.h"
#include <vector>
using namespace Launcher;
using CT::Status;
#define CHECK(condition) do {if(!(condition)){ \
  fprintf(stderr,"%s:%d expected %s; actual page=%d, SSH=%d, WiFi=%d\n", \
          __FILE__,__LINE__,#condition,int(page),int(Remote::current),int(Net::state)); \
  exit(1);}}while(false)
static void saveAccount(const char *name,const char *login="demo"){
  Profiles::Login account{};
  strcpy(account.host,"lab.local");
  strcpy(account.user,login);
  strcpy(account.alias,name);
  strcpy(account.password,"test-only");
  strcpy(account.finger,Remote::fingerprint());
  account.port=22;
  CHECK(Profiles::ssh.put(-1,account));
}
static void onlineWifi(){
  WiFi.on=true;
  Net::set(Net::Online);
}
static void run(const std::string &line,Status expected=Status::Ok){
  auto result=execCommand(line.c_str());
  if(result.status!=expected){
    fprintf(stderr,"expected status=%d, actual=%d\n",int(expected),int(result.status));
    exit(1);
  }
}
#include "test_settings.h"
#include "test_network.h"
#include "test_accounts.h"
#include "test_engine.h"
#include "test_v15.h"
#include "test_v16.h"
#include "test_v18.h"
#include "test_v19.h"
#include "test_v192.h"
#include "test_identity.h"
#include "test_language.h"
#include "test_options.h"
#include "test_tree.h"
#include "test_restore.h"
#include "src/services/Nodes.h"
#include "test_objects.h"
#include "test_v194.h"
#include "test_v195.h"
#include "test_feedback.h"
#include "test_v197.h"
#include "test_v22.h"
#include "test_v23.h"
#include "test_v27.h"
#include "test_v30.h"
#include "test_devices.h"

int main(int argc,char **argv){
#if CT_RLCD_42C
  static CT::ST7306::Ink mask;
  CT::ST7306::ink=&mask;
#endif
  CHECK(argc==2);
  std::string name=argv[1];
  CHECK(CT::commands.valid());
  if(name=="--resolve"){
    // Replace only the handler and policy. Exercise the production resolver
    // for every spelling without triggering UI, storage or network actions.
    auto &r=CT::commands;
    std::vector<CT::CommandSpec> entries(r.entries,r.entries+r.count);
    for(auto &spec:entries){
      spec.policy=(spec.policy&(CT::ViEntry|CT::ShellEntry|CT::LegacyBlocked))|CT::ScriptAllowed;
      spec.execute=[](const CT::Request &req,const CT::Context &)->CT::Result{
        return {Status::Ok,req.name};
      };
    }
    CT::Registry probe{entries.data(),entries.size()};
    char input[32];
    while(scanf("%31s",input)==1){
      for(auto origin:{CT::Origin::Vi,CT::Origin::Shell,CT::Origin::Menu,CT::Origin::Script}){
        auto result=probe.parse(input,{},origin);
        printf("%s ",result.ok()?result.message:result.status==Status::Unknown?"-":"!");
      }
      puts("");
    }
    return 0;
  }
  if(name=="--list"){
    for(size_t i=0;i<CT::commands.count;i++){
      auto &spec=CT::commands.entries[i];
      if(spec.policy&(CT::NotBuilt|CT::LegacyBlocked))continue;
      printf("%s %s\n",spec.name,spec.name);
      std::string words=spec.aliases;
      while(!words.empty()){
        auto cut=words.find(' ');
        printf("%s %s\n",words.substr(0,cut).c_str(),spec.name);
        if(cut==string::npos)break;
        words.erase(0,cut+1);
      }
    }
    return 0;
  }
  if(name=="hostname.unavailable")testMacStatus=-1;
  Launcher::begin(nullptr);
  if(name=="boot.pin" || name=="boot.first"){
    U8G2 panel;
    page=Splash;splashShown=false;
    if(name=="boot.pin")CHECK(Profiles::savePin("4821"));
    draw(&panel);
#if CT_RLCD_42C
    CHECK(panel.text.find('>')==string::npos);
    CHECK(panel.text.find("CyberTerm")!=string::npos);
    for(int x=0;x<400;x++)for(int y=0;y<300;y++){
      bool red=CT::ST7306::ink->bits[x/8*304+299-y] & (1u<<(x%8));
      int distance=y<93 ? 93-y : y-93;
      bool chevron=distance<=6 && x+distance>=192 && x+distance<=194;
      CHECK(red==(chevron || (x>=195 && x<205 && y>=102 && y<104) ||
                  (x>=141 && x<259 && y==192)));
    }
    CT::Display::clear(&panel);
    for(auto byte:CT::ST7306::ink->bits)CHECK(byte==0);
#else
    CHECK(panel.text.find(">_CyberTerm")!=string::npos);
#endif
    fakeTime+=2999;poll();CHECK(page==Splash);
    fakeTime++;poll();
    if(name=="boot.pin"){
      CHECK(page==PinUnlock);
      run("version",Status::Denied);
      for(char c:string("4821"))key(0,0,c);
      key(40,0,0);
    }
#if CT_RLCD_42C
    CHECK(page==Home && !Profiles::tutorSeen());
    run("tutor");
#endif
    CHECK(page==TutorPage);
    key(20,0,'q');CHECK(page==Home && Profiles::tutorSeen());
    return 0;
  }
  page=Home;
  if(name.rfind("m4.",0)==0){testDevices(name);return 0;}
  if(name.rfind("v30.",0)==0 && name!="v30.core"){testM3(name);return 0;}
  if(name=="v30.core"){testV30();return 0;}
  if(testV27(name))return 0;
  if(testV23(name))return 0;
  if(testV22(name))return 0;
  if(testV197(name))return 0;
  if(testFeedback(name))return 0;
  if(testV195(name))return 0;
  if(testIdentity(name))return 0;
  if(testLanguage(name))return 0;
  if(testV194(name))return 0;
  if(testRestore(name) || testObjects(name) || testTree(name) || testOptions(name))return 0;
  if(testSettings(name) || testNetwork(name) || testAccounts(name) || testEngine(name) || testV15(name) || testV16(name) || testV18(name) || testV19(name) || testV192(name))return 0;
  struct Case {const char *name;Page from,to;};
  static const Case navigation[]={
    {"help",Home,Help},{"?",Home,Help},{"h",Home,Help},
    {"q",Info,Settings},{"quit",Info,Settings},{"q!",Info,Settings},
    {"home",Settings,Home},{"ho",Settings,Home},{"tty",Home,Cable},{"accounts",Home,Accounts},
    {"info",Home,Info},{"i",Home,Info},{"in",Home,Info},{"intro",Home,Intro},{"key",Accounts,KeyInfo},{"bt",Home,Bluetooth},{"wifi",Home,Wireless},
    {"tutor",Home,TutorPage},{"vimtutor",Home,TutorPage},
    {"sleep",Settings,StandbyPage},{"clock",Settings,StandbyPage},{"pin",Home,PinSetup}
  };
  for(auto &c:navigation)if(c.name==name){
    page=c.from;
    run(name);
    CHECK(page==c.to);
    return 0;
  }
  if(name=="scroll"){
    Terminal terminal;
    terminal.begin();
    attachLocalTerminal(&terminal);
    resume=Cable;page=Settings;
    run(name);
    CHECK(page==Cable && terminal.inScrollMode());
    return 0;
  }
  fprintf(stderr,"no behavior test for %s\n",argv[1]);
  return 1;
}
