#pragma once

static bool testOptions(const std::string &name){
  auto expect=[](const char *command,const char *text){
    auto r=execCommand(command);
    CHECK(r.ok() && r.message && !strcmp(r.message,text));
  };
  if(name=="set"){
    expect("set","idle=5 standby=clock nosound language=en_US.UTF-8 hostname=CyberTerm");
    expect("se sound?","nosound");
    CHECK(!Profiles::db.isKey("pwr1") && !Profiles::db.isKey("stb1") && !Profiles::db.isKey("snd1"));
    run("set sound");expect("set sound?","sound");
    run("set nosound");run("sound");expect("set sound?","sound");
    for(int value:{0,3,5,10,15}){
      string arg="idle="+std::to_string(value);
      run("set "+arg);expect("set idle?",arg.c_str());
      CHECK(Profiles::idleMinutes()==value);
    }
    run("se standby=blank");Launcher::begin(nullptr);
    expect("set","idle=15 standby=blank sound language=en_US.UTF-8 hostname=CyberTerm");
    run("shell");
    CHECK(execShellLine("set standby=clock").status==Status::Denied);
    CHECK(execShellLine("exit").ok());
    run("set standby=clock");
    expect("se standby?","standby=clock");
  }else if(name=="set.identity"){
    const auto old=Profiles::db.bytes;
    expect("set hostname?","hostname=CyberTerm");expect("set language?","language=en_US.UTF-8");
    CHECK(Profiles::db.bytes==old && Profiles::nameDb.bytes.empty());
    run("set hostname=unit-2");expect("hostname","unit-2");
    run("set language=zh_CN.UTF-8");expect("language","zh_CN.UTF-8");
    Profiles::nameDb.failWrite=Profiles::db.failWrite=true;
    run("set hostname=bad.name",Status::Invalid);run("set hostname=",Status::Invalid);
    run("set hostname=other",Status::Failed);run("set language=en_US",Status::Failed);
    run("set sound",Status::Unsaved);CHECK(!Sound::isEnabled());
    expect("hostname","unit-2");expect("language","zh_CN.UTF-8");
    Profiles::nameDb.failWrite=Profiles::db.failWrite=false;
    sdSetupHome();
    for(auto bad:{"set hostname=bad","set language?","ct","sd","rm lab","se sound"}){
      CT::Storage::simPut("cyberterm/.ctrc",(string("set sound\\n")+bad).c_str());
      CHECK(!execCommand("source .ctrc").ok() && !scriptPlan.valid && !Sound::isEnabled());
    }
    CT::Storage::simPut("cyberterm/.ctrc","set language=en_US");
    run("source .ctrc",Status::Confirm);CHECK(scriptPlan.hasLanguage);
    viText("y");expect("language","en_US.UTF-8");Launcher::begin(nullptr);
    expect("language","zh_CN.UTF-8");expect("hostname","unit-2");
    run("source .ctrc",Status::Confirm);viText("y");
    run("set language=en_US");Launcher::begin(nullptr);expect("language","en_US.UTF-8");
  }else if(name=="set.bounds"){
    for(auto a:{"idle","idle=","idle=-1","idle=1","idle=03","idle=256","idle=5m","idle=15 standby=blank",
                "standby=off","sound=on","sound!","nosound?","wifimode=on","blemode=1","all","pin=1234"})
      run(string("set ")+a,Status::Invalid);
    run("s",Status::Unknown);run("so",Status::Invalid);
    CHECK(CT::commands.submit({"se","idle=10"},{}).status==Status::Unknown);
    expect("set","idle=5 standby=clock nosound language=en_US.UTF-8 hostname=CyberTerm");
    page=PinUnlock;
    run("se idle=0",Status::Denied);run("set",Status::Denied);
    CHECK(idleMin==5 && !Profiles::db.isKey("pwr1"));
  }else if(name=="set.menu"){
#if CT_FEATURE_SSHD
    viText("462");CHECK(page==PowerSettings);
#else
    viText("452");CHECK(page==PowerSettings);
#endif
    viText("\rj\r");
    expect("set","idle=10 standby=blank nosound language=en_US.UTF-8 hostname=CyberTerm");
    run("set standby=clock");run("set idle=3");
    U8G2 screen;draw(&screen);
    CHECK(screen.text.find("Desk Clock")!=string::npos);
    viText("q");run("language zh_CN");run("help");viText("/idle=\r");
    screen.clearBuffer();draw(&screen);
    CHECK(screen.text.find("分钟")!=string::npos);
  }else if(name=="set.storage"){
    run("set idle=3");run("set standby=blank");
    Profiles::db.failWrite=true;
    run("set idle=3");run("set standby=blank");
    run("set idle=10",Status::Failed);run("set standby=clock",Status::Failed);
#if CT_FEATURE_SSHD
    viText("462\rj\r");
#else
    viText("452\rj\r");
#endif
    CHECK(page==PowerSettings && idleMin==3 && stbStyle==1);
    Profiles::db.failWrite=false;
    Launcher::begin(nullptr);expect("set","idle=3 standby=blank nosound language=en_US.UTF-8 hostname=CyberTerm");
  }else if(name=="set.script"){
    sdSetupHome();
    const char *path="cyberterm/.ctrc";
    for(auto bad:{"set","set idle?","set sound?","set idle=7","set wifimode=fast","set blemode=fast",
                  "se standby=blank","set standby=blank\nset idle=0\nbad"}){
      CT::Storage::simPut(path,bad);
      CHECK(!execCommand("source .ctrc").ok() && !scriptPlan.valid);
      expect("set","idle=5 standby=clock nosound language=en_US.UTF-8 hostname=CyberTerm");
    }
    CT::Storage::simPut(path,"set idle=3\nset idle=0\nset standby=blank\nsound off\nset sound\nlanguage zh_CN\n");
    run("source .ctrc",Status::Confirm);
    CHECK(scriptPlan.idle==0 && scriptPlan.standby==1 && scriptPlan.soundOn);
    U8G2 screen;draw(&screen);
    CHECK(screen.text.find("OFF")!=string::npos && screen.text.find("Blank")!=string::npos);
    viText("n");expect("set","idle=5 standby=clock nosound language=en_US.UTF-8 hostname=CyberTerm");
    run("source .ctrc",Status::Confirm);viText("y");
    expect("set","idle=0 standby=blank sound language=zh_CN.UTF-8 hostname=CyberTerm");
    CHECK(Profiles::idleMinutes()==5 && !Profiles::standbyStyle() && !Profiles::soundEnabled());
    Launcher::begin(nullptr);expect("set","idle=5 standby=clock nosound language=en_US.UTF-8 hostname=CyberTerm");
    CT::Storage::simPut("cyberterm/power.ct","set idle=15\nset standby=blank\n");
    run("source power.ct",Status::Confirm);viText("y");
    expect("set","idle=15 standby=blank nosound language=en_US.UTF-8 hostname=CyberTerm");
    CHECK(Profiles::idleMinutes()==5 && !Profiles::standbyStyle());
    run("source .ctrc",Status::Confirm);viText("y");
    run("set idle=0");run("set standby=blank");Launcher::begin(nullptr);
    expect("set","idle=0 standby=blank nosound language=en_US.UTF-8 hostname=CyberTerm");
    CHECK(CT::commands.parse("set blemode=fast",{},CT::Origin::Script).status==Status::Denied);
  }else if(name=="set.ssh"){
    run("set wifimode?",Status::Denied);run("set blemode=fast",Status::Denied);
    onlineWifi();saveAccount("live");int slot=openFakeSsh("live");
#if CT_FEATURE_SSHD
    key(69,0,0);viText("66");CHECK(page==Leave);
#else
    key(69,0,0);viText("56");CHECK(page==Leave);
#endif
    run("set wifimode=save");run("set blemode=fast");
    expect("set wifimode?","wifimode=save");expect("set blemode?","blemode=fast");
    viText("\rj\r");
    expect("set wifimode?","wifimode=fast");expect("set blemode?","blemode=shared");
    CHECK(sshSlots[slot].sess.isLive());
    viText("h");CHECK(page==Settings);
    viText("h");CHECK(page==Shell);checkLiveKeys(*remote);finishFakeSsh(slot);
    run("set wifimode=fast",Status::Denied);
  }else if(name=="set.pc"){
    CHECK(setPcMode(true,PcOutput::Protocol));SerialKeys keys;
    feedPc(keys,":se idle=10\r:set idle?\r:set idle=30\r");
    string out=drainPc();
    CHECK(out.find("OK idle=10")!=string::npos && out.find("ERROR")!=string::npos && idleMin==10);
  }else return false;
  return true;
}
