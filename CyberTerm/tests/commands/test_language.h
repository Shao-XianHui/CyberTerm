#pragma once
#include "TextRenderer.h"

static bool testLanguage(const string &name){
  namespace L=CT::I18n;
  using Lang=L::Language;
  constexpr auto zh=Lang::SimplifiedChinese,en=Lang::English;
  U8G2 screen;
  auto shows=[&](const char *s){draw(&screen);return screen.text.find(s)!=string::npos;};
  if(name=="language"){
    CHECK(!strcmp(execCommand("language").message,"en_US.UTF-8"));
    CHECK(!Profiles::db.isKey("lang1"));
    run("lan zh_CN");CHECK(L::language()==zh && shows("远程 SSH"));
    run("language messages en_US",Status::Invalid);
    run("language ja_JP",Status::Invalid);
    run("language zh_CN.utf8",Status::Invalid);
    CHECK(!strcmp(execCommand("la").message,"zh_CN.UTF-8"));
    Profiles::db.failWrite=true;
    run("language zh_CN.UTF-8");
    run("language en_US",Status::Failed);CHECK(L::language()==zh);
    Profiles::db.failWrite=false;
    Launcher::begin(nullptr);CHECK(L::language()==zh);
    page=PinUnlock;run("language en_US",Status::Denied);CHECK(L::language()==zh);
    page=Home;run("shell");
    CHECK(execShellLine("language").status==Status::Denied);
    CHECK(execShellLine("language en_US.UTF-8").status==Status::Denied);
    CHECK(execShellLine("exit").ok());
    run("language en_US.UTF-8");CHECK(L::language()==en);
    run("language fr_FR",Status::Invalid);
    Profiles::db.bytes["lang1"]=string(1,char(255));L::init();CHECK(L::language()==en);
    CHECK(L::setLanguage(zh) && Profiles::factoryReset() && L::language()==en);
  }else if(name=="language.ui"){
#if CT_FEATURE_SSHD
    viText("46");CHECK(page==MoreSettings && shows("Language: English"));
#else
    viText("45");CHECK(page==MoreSettings && shows("Language: English"));
#endif
    viText("5");CHECK(page==LanguagePage && shows("English") && shows("简体中文"));
    viText("jh");CHECK(page==MoreSettings && L::language()==en);
    viText("5j\r");CHECK(page==MoreSettings && shows("语言: 简体中文"));
    viText("h");CHECK(shows("设备名称") && shows("蓝牙键盘"));
    run("hostname Vimer");run("info");CHECK(shows("设备标识") && shows("节点标识") && shows("Vimer"));
    run("help");CHECK(shows("普通模式"));viText("/:language\r");CHECK(shows("界面语言"));
    viText("q");run("tutor");CHECK(shows("快速入门"));viText("\r");CHECK(shows("移动"));
#if CT_FEATURE_SSHD
    viText("q465k\r");CHECK(page==MoreSettings && L::language()==en);
#else
    viText("q455k\r");CHECK(page==MoreSettings && L::language()==en);
#endif
  }else if(name=="language.script"){
    sdSetupHome();run("language zh_CN");
    CT::Storage::simPut("cyberterm/.ctrc","\" preferences\nlanguage en_US.UTF-8\n");
    run("source .ctrc",Status::Confirm);CHECK(shows("仅本次运行"));
    viText("n");CHECK(L::language()==zh);
    run("source .ctrc",Status::Confirm);viText("y");
    CHECK(L::language()==en && L::saved()==zh);
    L::init();CHECK(L::language()==zh);
    for(auto bad:{"lan en_US","language xx","language","language en_US\nssh box"}){
      CT::Storage::simPut("cyberterm/.ctrc",bad);
      CHECK(!execCommand("source .ctrc").ok() && L::language()==zh && !scriptPlan.valid);
    }
    CT::Storage::simPut("cyberterm/ctrc","language en_US\n");
    run("source ctrc",Status::Confirm);viText("y");
    run("language en_US");L::init();CHECK(L::language()==en);
  }else if(name=="language.ssh"){
    onlineWifi();saveAccount("live");int slot=openFakeSsh("live");
#if CT_FEATURE_SSHD
    key(69,0,0);viText("65j\r");CHECK(L::language()==zh && shows("SSH 诊断"));
#else
    key(69,0,0);viText("55j\r");CHECK(L::language()==zh && shows("SSH 诊断"));
#endif
    CHECK(sshSlots[slot].sess.isLive() && slot==fgSlot);
    viText("hh");CHECK(page==Shell);checkLiveKeys(*remote);finishFakeSsh(slot);
  }else if(name=="language.backup"){
    sdSetupHome();namespace B=CT::Backup;
    const char *path="cyberterm/backups/ui.ctbak";
    CHECK(B::save(path,version,0,"testpass")==B::Status::Ok);
    run("language zh_CN");
    CHECK(B::load(path,"testpass")==B::Status::Ok && L::language()==en);
    run("language zh_CN");CHECK(L::setLanguage(en,false));
    const char *second="cyberterm/backups/ui2.ctbak";
    CHECK(B::save(second,version,0,"testpass")==B::Status::Ok);
    CHECK(Profiles::factoryReset() && L::language()==en);
    CHECK(B::load(second,"wrong")==B::Status::AuthFailed && L::language()==en);
    CHECK(B::load(second,"testpass")==B::Status::Ok && L::language()==zh);
  }else if(name=="language.render"){
    screen.setFont(u8g2_font_8x13B_tf);
    CHECK(CT::Text::width(&screen,"SSH终端")==56);
    CT::Text::draw(&screen,0,20,"A终端B",39);
    CHECK(screen.text=="A终" && screen.state.font==u8g2_font_8x13B_tf);
    screen.clearBuffer();CT::Text::draw(&screen,0,20,"A\xf0\x9f\x98\x80\xe4\xb8");
    CHECK(screen.text=="A??");
    screen.clearBuffer();CT::Text::wrapped(&screen,0,24,"a终端\n测试",24,4);
    CHECK(screen.text=="a终端测试");
    CHECK(CT::Text::prefixBytes("A终端",5)==4);
    CHECK(!strcmp(CT::Text::boundary("终端"+1),"端"));
    run("language zh_CN");saveAccount("lab");run("accounts");
    CHECK(shows("CT  /") && shows("移动") && shows("lab"));
    viText("dd");CHECK(shows("删除") && shows("取消"));viText("n");CHECK(Profiles::ssh.count==1);
    run("pin");CHECK(shows("新 PIN"));
  }else if(name=="language.pc"){
    CHECK(setPcMode(true,PcOutput::Protocol));SerialKeys sk;
    feedPc(sk,":lan zh_CN\r:language\r:lan fr_FR\r");
    string out=drainPc();
    CHECK(out.find("OK zh_CN.UTF-8")!=string::npos && out.find("ERROR")!=string::npos);
    CHECK(L::language()==zh);
  }else return false;
  return true;
}
