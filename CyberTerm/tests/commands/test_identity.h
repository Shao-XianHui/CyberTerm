#pragma once
#include "src/services/Identity.h"
#include <esp_mac.h>

static bool testIdentity(const std::string &name){
  namespace Id=CT::Identity;
  if(name=="hostname"){
    CHECK(!strcmp(execCommand("hostname").message,"CyberTerm"));
    CHECK(Profiles::nameDb.bytes.empty());
    constexpr char longest[]="Abc-0123456789_abcdefghJ";
    static_assert(sizeof longest==25);
    run(std::string("hos ")+longest);
    CHECK(!strcmp(Id::name(),longest));
    run("hostname 0123456789012345678901234",Status::Invalid);
    run("hostname two words",Status::Invalid);
    run("hostname lab.local",Status::Invalid);
    run("hostname \xc3\xa9",Status::Invalid);
    CHECK(!Id::setName("") && !Id::setName(nullptr));
    Profiles::nameDb.failWrite=true;
    run(std::string("hostname ")+longest);
    run("hostname Other",Status::Failed);
    Profiles::deviceName[0]=0;Profiles::begin();
    CHECK(!strcmp(Id::name(),longest));
    CHECK(Profiles::nameDb.bytes.size()==1 && Profiles::db.bytes.empty());
    CHECK(CT::commands.parse("hostname Other",{},CT::Origin::Script).status==Status::Denied);
    page=PinUnlock;run("hostname Other",Status::Denied);
    CHECK(Profiles::factoryReset() && !strcmp(Id::name(),"CyberTerm"));
    CHECK(Profiles::nameDb.bytes.empty());
  }else if(name=="hostname.header"){
    U8G2 screen;
    draw(&screen);CHECK(screen.text.find("CyberTermTERMINAL")!=string::npos);
    viText(":hostname Vimer\r");draw(&screen);
    CHECK(screen.text.find("VimerTERMINAL")!=string::npos);
    viText("4");draw(&screen);
    CHECK(screen.text.find("VimerSETTINGS")!=string::npos);
    viText("i\x15Office_2\r");draw(&screen);
    CHECK(screen.text.find("Office_2SETTINGS")!=string::npos);
    run("intro");draw(&screen);
    CHECK(screen.text.find("Office_2INTRO")!=string::npos);
    CHECK(screen.text.find("CyberTerm " CT_VERSION)!=string::npos);
    run("shell");CHECK(execShellLine("uname").ok() && shellScreenText().find("CyberTerm")!=string::npos);CHECK(execShellLine("exit").ok());
    page=Splash;draw(&screen);CHECK(screen.text.find("CyberTerm")!=string::npos);
    page=Home;
    const string full="abcdefghijklmnopqrstuvwx";
    run("hostname "+full);
    Battery::updateState(4120);
    draw(&screen);CHECK(screen.text.find(full+"TERMINAL")!=string::npos);
    run("info");draw(&screen);
    CHECK(screen.text.find("100%abcdefghijklmnopqrst...SYSTEM INFO")!=string::npos);
    CHECK(screen.text.find("Name       "+full)!=string::npos);
    Battery::updateState(0);draw(&screen);
    CHECK(screen.text.find(full+"SYSTEM INFO")!=string::npos);
    run("tutor");draw(&screen);
    CHECK(screen.text.find("abcdefghijklmnop...   VI QUICK START")!=string::npos);
    Standby::draw(&screen,Standby::DeskClock,true,true,"","",version);
    CHECK(screen.text.find("abc") == 0 && screen.text.find("... " CT_VERSION "  [SSH LIVE]LOCKED")!=string::npos);
    Standby::draw(&screen,Standby::Blank,true,false,"","",version);
    CHECK(screen.text.find(full+"  [LOCKED]")==0);
  }else if(name=="hostname.id"){
    char hw[18],full[20],shortId[12];
    CHECK(Id::nodeId()==0x1bdd2551d1cb3f83ULL);
    CHECK(Id::formatHardwareId(hw,sizeof hw) && !strcmp(hw,"02:11:22:33:44:55"));
    CHECK(Id::formatNodeId(full,sizeof full) && !strcmp(full,"CT-1BDD2551D1CB3F83"));
    CHECK(Id::formatShortId(shortId,sizeof shortId) && !strcmp(shortId,"CT-1BDD2551"));
    CHECK(!Id::formatNodeId(full,19) && !*full && !Id::formatShortId(nullptr,0));
    CHECK(!Id::formatHardwareId(hw,17) && !*hw && !Id::formatShortId(shortId,11));
    run("hostname Vimer");testBaseMac[5]=0;
    CHECK(Id::init() && Id::nodeId()==0x1bdd2551d1cb3f83ULL);
    run("info");U8G2 screen;draw(&screen);
    for(auto part:{"Identity","Vimer","CT-1BDD2551D1CB3F83","02:11:22:33:44:55"})
      CHECK(screen.text.find(part)!=string::npos);
    viText("G");draw(&screen);CHECK(screen.text.find("Saved")!=string::npos);
    viText("gg");draw(&screen);CHECK(screen.text.find("Identity")!=string::npos);
    CHECK(Profiles::factoryReset() && Id::nodeId()==0x1bdd2551d1cb3f83ULL);
  }else if(name=="hostname.unavailable"){
    char out[20];
    CHECK(!Id::formatNodeId(out,sizeof out) && !Id::formatHardwareId(out,sizeof out));
    CHECK(Id::formatNetworkHostname(out,sizeof out) && !strcmp(out,"CyberTerm"));
    CHECK(!strcmp(WiFi.getHostname(),"CyberTerm"));
    run("hostname ct_mono");
    CHECK(Id::formatNetworkHostname(out,sizeof out) && !strcmp(out,"ct-mono"));
    CHECK(!strcmp(WiFi.getHostname(),"ct-mono"));
    run("hostname ___");
    CHECK(Id::formatNetworkHostname(out,sizeof out) && !strcmp(out,"CyberTerm"));
    run("hostname CyberTerm");
    run("info");U8G2 screen;draw(&screen);
    CHECK(screen.text.find("unavailable")!=string::npos && screen.text.find("CT-")==string::npos);
    testMacStatus=ESP_OK;memset(testBaseMac,0,6);CHECK(!Id::init());
    testBaseMac[0]=2;CHECK(Id::init() && Id::nodeId()!=0x1bdd2551d1cb3f83ULL);
    CHECK(Id::formatNetworkHostname(out,sizeof out) && !strcmp(out,"CyberTerm-000000"));
  }else if(name=="hostname.dhcp"){
    char host[32];
    CHECK(Id::formatNetworkHostname(host,sizeof host) && !strcmp(host,"CyberTerm-334455"));
    CHECK(!Id::formatNetworkHostname(nullptr,sizeof host) && !Id::formatNetworkHostname(host,0));
    CHECK(!Id::formatNetworkHostname(host,16) && !*host);
    CHECK(Id::formatNetworkHostname(host,17) && !strcmp(host,"CyberTerm-334455"));
    CHECK(!strcmp(WiFi.getHostname(),"CyberTerm-334455"));
    CHECK(Net::radio());
    CHECK(!strcmp(WiFi.STA.getHostname(),"CyberTerm-334455"));
    onlineWifi();
    run("hostname ct_42c");
    CHECK(Net::online());
    CHECK(Id::formatNetworkHostname(host,sizeof host) && !strcmp(host,"ct-42c"));
    CHECK(!strcmp(WiFi.getHostname(),"ct-42c") && !strcmp(WiFi.STA.getHostname(),"ct-42c"));
    run("hostname _Office_2_");
    CHECK(Id::formatNetworkHostname(host,sizeof host) && !strcmp(host,"Office-2"));
    CHECK(!strcmp(WiFi.STA.getHostname(),"Office-2"));
    run("hostname ---lab---");
    CHECK(Id::formatNetworkHostname(host,sizeof host) && !strcmp(host,"lab"));
    run("hostname ___");
    CHECK(Id::formatNetworkHostname(host,sizeof host) && !strcmp(host,"CyberTerm-334455"));
    CHECK(!strcmp(WiFi.STA.getHostname(),"CyberTerm-334455"));
    run("hostname -_-");
    CHECK(Id::formatNetworkHostname(host,sizeof host) && !strcmp(host,"CyberTerm-334455"));
    constexpr char longest[]="Abc-0123456789_abcdefghJ";
    run(std::string("hostname ")+longest);
    CHECK(Id::formatNetworkHostname(host,sizeof host) && !strcmp(host,"Abc-0123456789-abcdefghJ"));
    CHECK(!strcmp(WiFi.STA.getHostname(),"Abc-0123456789-abcdefghJ"));
    Profiles::nameDb.failWrite=true;
    run("hostname Other",Status::Failed);
    CHECK(!strcmp(WiFi.STA.getHostname(),"Abc-0123456789-abcdefghJ"));
    Profiles::nameDb.failWrite=false;
    run("hostname CyberTerm");
    CHECK(Id::formatNetworkHostname(host,sizeof host) && !strcmp(host,"CyberTerm-334455"));
    CHECK(!strcmp(WiFi.STA.getHostname(),"CyberTerm-334455"));
    run("hostname Vimer");
    CHECK(Profiles::factoryReset());
    CHECK(Net::radio() && !strcmp(WiFi.getHostname(),"CyberTerm-334455") &&
          !strcmp(WiFi.STA.getHostname(),"CyberTerm-334455"));
  }else if(name=="hostname.settings"){
    key(69,0,0);CHECK(page==Settings && option==0);
    U8G2 screen;draw(&screen);
#if CT_FEATURE_SSHD
    CHECK(screen.text.find("1   Device Name: CyberTerm2   Wi-Fi3   Bluetooth keyboard4   Remote Access5   System information6   More settings >")!=string::npos);
    viText("2");CHECK(page==Wireless);
    viText("h3");CHECK(page==Bluetooth);
    viText("h4");CHECK(page==RemoteAccessPage);
    viText("h5");CHECK(page==Info);
    viText("h6");CHECK(page==MoreSettings);
#else
    CHECK(screen.text.find("1   Device Name: CyberTerm2   Wi-Fi3   Bluetooth keyboard4   System information5   More settings >")!=string::npos);
    viText("2");CHECK(page==Wireless);
    viText("h3");CHECK(page==Bluetooth);
    viText("h4");CHECK(page==Info);
    viText("h5");CHECK(page==MoreSettings);
#endif
    viText("hgg");CHECK(page==Settings && option==0);
    Terminal input;input.begin();
    uint8_t data[8]={0,0,12}; // hold i to enter, no extra character
    input.report(0,data,8,key);input.tickRepeat(100,key);input.tickRepeat(550,key);
    data[2]=0;input.report(0,data,8,key);
    CHECK(!strcmp(cmdField.text,"CyberTerm"));
    viText("\x15:hddgg\r");CHECK(!cmdMode && page==Settings && !strcmp(Id::name(),"CyberTerm"));
    viText("\x15\r");CHECK(strstr(hint,"empty"));
    viText("0123456789012345678901234\r");CHECK(!strcmp(Id::name(),"CyberTerm"));
    viText("\x15Office_2\r");CHECK(!strcmp(Id::name(),"Office_2"));
    viText("i\x15Vimer\x1b");CHECK(page==Settings && !strcmp(Id::name(),"Office_2"));
    viText("i\x15Other");keyboardLost();CHECK(!*cmdField.text && !strcmp(Id::name(),"Office_2"));
  }else if(name=="hostname.pc"){
    CHECK(setPcMode(true,PcOutput::Protocol));SerialKeys sk;
    feedPc(sk,":hos Lab_2\r:hostname\r");
    CHECK(drainPc().find("OK Lab_2")!=string::npos);
    feedPc(sk,"41\x15Vimer\r");CHECK(!strcmp(Id::name(),"Vimer"));
  }else if(name=="hostname.shell"){
    run("shell");CHECK(execShellLine("hostname Vimer").ok());
    CHECK(shellScreenText().find("OK")==string::npos);
    CHECK(execShellLine("hostname").ok() && shellScreenText().find("Vimer")!=string::npos);
    CHECK(execShellLine("info").ok() && shellScreenText().find("CT-1BDD2551D1CB3F83")!=string::npos);
  }else return false;
  return true;
}
