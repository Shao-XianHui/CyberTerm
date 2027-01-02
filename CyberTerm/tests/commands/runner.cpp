// One process per case. Link the same Launcher and registry as the board.
#include "LauncherState.h"
#include "HomeGrid.h"
#if CT_RLCD_42C
#include "Display.h"
#include "MenuTouch.h"
namespace Launcher {void touchSample(CT::MenuTouch::Sample,uint32_t);}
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
#include "test_v31.h"
#include "test_v32.h"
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
  if(name=="home.grid"){
    namespace Grid=CT::HomeGrid;
    U8G2 screen;
    page=Home;selected=0;
    CHECK(Grid::count==5 && Grid::pages==1);
    for(auto lang:{CT::I18n::Language::English,CT::I18n::Language::SimplifiedChinese}){
      CHECK(CT::I18n::setLanguage(lang,false));
      for(int i=0;i<Grid::count;i++){
        selected=i;draw(&screen);
        CHECK(screen.text.find("KEY:")==string::npos && screen.text.find("j/k")==string::npos);
        string labels;
        for(int j=0;j<Grid::count;j++){
          labels+=CT::I18n::tr(Grid::tiles[j].title);
          CHECK(Grid::hit(i,Grid::cx(j),Grid::top(j)+80)==j);
        }
        CHECK(screen.text.find(labels)!=string::npos);
      }
    }
    CHECK(Grid::hit(0,100,80)==-1 && Grid::hit(0,50,277)==-1);
    for(int empty=Grid::count;empty<Grid::perPage;empty++)
      CHECK(Grid::hit(0,Grid::cx(empty),Grid::top(empty)+80)==-1);
    selected=0;key(79,0,0);CHECK(selected==1 && page==Home);
    key(13,0,'j');CHECK(selected==2);key(14,0,'k');CHECK(selected==1);
    key(81,0,0);CHECK(selected==1); // slot 5 is empty on row 2
    selected=0;key(7,1,0);CHECK(selected==4);key(24,1,0);CHECK(selected==0);
    key(81,0,0);CHECK(selected==4);key(82,0,0);CHECK(selected==0);
    key(9,1,0);CHECK(selected==0);key(5,1,0);CHECK(selected==0); // single page
    key(10,2,'G');CHECK(selected==4);key(15,0,'l');CHECK(page==PowerSettings);
    key(41,0,0);CHECK(page==Home && selected==4);
    key(10,0,'g');CHECK(selected==4);key(10,0,'g');CHECK(selected==0);
    key(33,0,'4');CHECK(page==Settings && selected==3);key(41,0,0);CHECK(page==Home);
    key(34,0,'5');CHECK(page==PowerSettings && selected==4);key(41,0,0);CHECK(page==Home);
    return 0;
  }
#if CT_RLCD_42C
  if(name=="menu.touch"){
    U8G2 panel;
    uint32_t tick=0;
    auto point=[&](int x,int y,int count=1){touchSample({count,x,y},tick+=20);};
    auto up=[&](){point(0,0,0);};
    auto tap=[&](int y){up();point(150,y);up();};
    auto swipe=[&](){up();point(70,75);point(180,80);up();};
    uint8_t raw[]={0,0,0x81,0x81,0x8f,0x11,0x2b};
    auto decoded=CT::MenuTouch::decode(raw);
    CHECK(decoded.count==1 && decoded.x==399 && decoded.y==299);
    raw[3]=0x40;CHECK(CT::MenuTouch::decode(raw).count==0);
    raw[3]=0;raw[4]=0;raw[5]=0;raw[6]=238;
    CHECK(CT::MenuTouch::decode(raw).y==262);
    raw[5]=0xf0;CHECK(CT::MenuTouch::decode(raw).count<0);
    page=Home;draw(&panel);
    tap(149);CHECK(page==Home);
    point(150,200);point(150,200,2);up();CHECK(page==Home);
    point(150,200);tick+=800;up();CHECK(page==Home);
    point(150,200);point(150,110);up();CHECK(page==Home);
    point(150,200);point(401,200);up();CHECK(page==Home);
    point(150,200);key(82,0,0);up();CHECK(page==Home);
    up();point(300,80);point(120,80);up();CHECK(selected==0 && page==Home);
    draw(&panel);swipe();CHECK(selected==0 && page==Home);draw(&panel);
    up();point(150,200);up();CHECK(page==Home); // empty row-2 slot
    up();point(50,200);up();CHECK(page==PowerSettings);draw(&panel);
    swipe();CHECK(page==Home);draw(&panel);
    up();point(350,80);up();CHECK(page==Settings);draw(&panel);
    up();point(100,72);point(135,72);up();CHECK(page==Settings);
#if CT_FEATURE_SSHD
    tap(190);CHECK(page==MoreSettings);draw(&panel);
#else
    tap(160);CHECK(page==MoreSettings);draw(&panel);
#endif
    tap(85);CHECK(page==PowerSettings);draw(&panel);
    swipe();CHECK(page==MoreSettings);draw(&panel);
    tap(186);CHECK(page==LanguagePage);draw(&panel);
    swipe();CHECK(page==MoreSettings);draw(&panel);
    swipe();CHECK(page==Settings);draw(&panel);
    tap(73);CHECK(page==Wireless);draw(&panel);
    swipe();CHECK(page==Settings);draw(&panel);
    cmdMode=true;tap(73);swipe();CHECK(page==Settings && cmdMode);cmdMode=false;
    for(auto blocked:{PinUnlock,RebootConfirm,Cable,Shell,LocalShellPage,StandbyPage}){
      page=blocked;tap(200);swipe();CHECK(page==blocked);
    }
    return 0;
  }
#else
  if(name=="menu.touch"){
    U8G2 panel;
    page=Home;draw(&panel);
    key(0,0,'4');CHECK(page==Settings);
#if CT_FEATURE_SSHD
    key(0,0,'6');CHECK(page==MoreSettings);
#else
    key(0,0,'5');CHECK(page==MoreSettings);
#endif
    key(41,0,0);CHECK(page==Settings);
    return 0;
  }
#endif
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
  if(testV31(name))return 0;
  if(testV32(name))return 0;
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
