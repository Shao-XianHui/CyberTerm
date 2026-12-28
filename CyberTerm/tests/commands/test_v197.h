#pragma once
#include "src/services/Nodes.h"
#include "src/services/Completion.h"

static bool testV197(const string &name){
  namespace S=CT::Storage;
  namespace V=CT::Vfs;
  auto pwd=[](){return string(execCommand("pwd").message);};
  if(name=="vfs.paths"){
    CHECK(pwd()=="/");
    CHECK(string(execCommand("ls").message)=="connections/ dev/ mnt/ proc/");
    run("cd ..");CHECK(pwd()=="/");
    run("cd mnt");run("cd sd",Status::Failed);CHECK(pwd()=="/mnt");
    sdSetupHome();run("cd sd");CHECK(pwd()=="/mnt/sd");
    run("mkdir /connections/work");run("touch /connections/work/draft");
    run("touch file");CHECK(S::sim().files.count("file"));
    for(auto line:{"rm /dev/temperature","touch /proc/version","mkdir /mnt/new",
                   "cp /connections/work/draft /mnt/sd/out","mv file /connections/new",
                   "rm /mnt/sd","ed /proc/meminfo","sdrm file","rm /file",
                   "touch /old","mv file /dev/file","rm /connections","rm /"}){
      CHECK(!execCommand(line).ok() && page==SdBrowser);
    }
    CHECK(S::sim().files.count("file") && !S::sim().files.count("out") && Profiles::ssh.count==1);
    run("cd ../../connections/WORK");CHECK(pwd()=="/connections/work");
    run("touch /mnt/sd/empty");CHECK(S::sim().files.count("empty"));
    run("cd ../../../../proc");CHECK(pwd()=="/proc");
    run("cd /mnt/sd");S::unmount();++S::sim().serial;
    CHECK(!execCommand("touch stale").ok() && pwd()=="/mnt" && !S::sim().files.count("stale"));
    S::simPut("same","one");
    run("rm /mnt/sd/same",Status::Confirm);S::simPut("same","two");
    viText("y");CHECK(S::sim().files.at("same")=="two");
    run("sound on");CHECK(Sound::isEnabled());
    S::simPut("run.ct","sound off\n");
    run("source /mnt/sd/run.ct",Status::Confirm);
    S::unmount();viText("y");CHECK(!scriptPlan.valid && Sound::isEnabled());
    run("cd /");CHECK(!execCommand("cd /missing").ok() && pwd()=="/");
    V::Target target;
    CHECK(!target.resolve("/",("/mnt/sd/"+string(64,'a')).c_str()));
    CHECK(!target.resolve("/","/mnt/sd/evil:1") && !target.resolve("/","/mnt/sd/a\\b"));
    string max="/mnt/sd/"+string(63,'a')+"/"+string(63,'b')+"/"+string(63,'c');
    CHECK(target.resolve("/",max.c_str()) && !target.resolve("/",(max+"x").c_str()));
  }else if(name=="vfs.nodes"){
    sdSetupHome();run("shell");CHECK(execShellLine("cd /mnt/sd").ok());
    auto cat=[](string path){return execShellLine(("cat /"+path).c_str());};
    CHECK(cat("dev/temperature").status==Status::Failed);
    V::sensorStatus=Status::Timeout;CHECK(cat("dev/humidity").status==Status::Timeout);
    V::sensorStatus=Status::Ok;CHECK(!cat("dev/temperature").ok());
    for(auto i:{0,3}){
      V::sample[i]=128;
      for(int crc=0;crc<256;++crc){
        V::sample[i+2]=crc;
        if(V::validWord(V::sample+i))break;
      }
    }
    CHECK(!strcmp(cat("dev/temperature").message,"42.5"));
    CHECK(!strcmp(cat("dev/humidity").message,"50.0"));
    CHECK(strstr(cat("proc/version").message,CT_VERSION));
    CHECK(strstr(cat("proc/cpuinfo").message,"ESP32-S3"));
    CHECK(strstr(cat("proc/meminfo").message,"PSRAM"));
    CHECK(atoi(cat("proc/uptime").message)==int(millis()/1000));
    CHECK(!cat("proc/unknown").ok() && pwd()=="/mnt/sd");
  }else if(name=="vfs.tab"){
    sdSetupHome();saveAccount("alpha");S::simPut("my file","secret");
    SerialKeys keys;CHECK(setPcMode(true));
    feedPc(keys,":pw\t");CHECK(cmdMode && !strcmp(cmdField.text,"pwd "));
    feedPc(keys,"\x1b");run("shell");drainPc();
    const int before=CT::History::count();
    auto tab=[](const char *s){
      shellField.set(s);key(43,0,0);return string(shellField.text);
    };
    CHECK(tab("cd /con")=="cd /connections/");
    shellField.set("version");shellField.pos=3;key(43,0,0);
    CHECK(!strcmp(shellField.text,"version"));
    S::simPut("test/中文.txt","data");
    CHECK(tab("cat /mnt/sd/test/")=="cat /mnt/sd/test/中文.txt ");
    for(int i=0;i<6;++i)key(80,0,0);
    key(42,0,0);CHECK(!strcmp(shellField.text,"cat /mnt/sd/test/文.txt "));
    string full="pw "+string(CT::CommandLimit-3,'x');
    shellField.set(full.c_str());shellField.pos=2;key(43,0,0);
    CHECK(full==shellField.text && shellField.pos==2);
    CHECK(tab("cat /dev/te")=="cat /dev/temperature ");
    CHECK(tab("cd /dev/te")=="cd /dev/te");
    CHECK(tab("ssh al")=="ssh alpha " && !Remote::starts);
    CHECK(tab("man ver")=="man version ");
    CHECK(tab("cat /mnt/sd/my")=="cat \"/mnt/sd/my file\" ");
    CHECK(tab("cp \"a b\" /mnt/sd/my")=="cp \"a b\" \"/mnt/sd/my file\" ");
    CHECK(tab("cat /no-match")=="cat /no-match");
    shellField.set("cp /connections/al other");shellField.pos=18;
    key(43,0,0);CHECK(!strcmp(shellField.text,"cp /connections/alpha other"));
    CHECK(tab("ss")=="ssh");key(43,0,0);
    CHECK(drainPc().find("ssh-keygen")!=string::npos);
    CHECK(CT::History::count()==before && !Remote::starts);
    for(unsigned i=0;i<80;i++)S::simPut(("a"+std::to_string(i)).c_str(),"");
    CHECK(tab("cat /mnt/sd/a1")=="cat /mnt/sd/a1");
    CHECK(execShellLine("cd /connections").ok());
    CHECK(tab("cat ../proc/up")=="cat ../proc/uptime ");
    CHECK(tab("cd /mnt/sd/my")=="cd /mnt/sd/my");
    CHECK(tab("cat /connections/al")=="cat /connections/alpha ");
#if !CT_FEATURE_SCP
    CHECK(tab("scp")=="scp");
#endif
    CHECK(tab("cat /mnt/sd/o")=="cat /mnt/sd/o");
    S::sim().inserted=false;CHECK(tab("cat /mnt/sd/my")=="cat /mnt/sd/my");
  }else if(name=="man"){
    run("man");CHECK(page==Home);
    run("man he",Status::Unknown);run("man unknown",Status::Unknown);
    run("man h");CHECK(page==Help);viText("q");CHECK(page==Home);
    CHECK(CT::commands.parse("man ssh",{},CT::Origin::Script).status==Status::Denied);
    run("shell");CHECK(execShellLine("cd /proc").ok());
    for(auto locale:{"language en_US","language zh_CN"}){
      CHECK(execShellLine(locale).ok());
      for(size_t i=0;i<CT::commands.count;++i){
        auto &entry=CT::commands.entries[i];
        auto r=execShellLine((string("man ")+entry.name).c_str());
        if(entry.policy&CT::NotBuilt){CHECK(r.status==Status::Denied);continue;}
        CHECK(r.ok() && page==Help && entry.manual);
        string example=entry.manual;
        CHECK(CT::commands.find(example.substr(0,example.find(' ')).c_str()));
        U8G2 screen;draw(&screen);CHECK(screen.text.find(CT_TEXT(ManName))!=string::npos);
        viText("G");CHECK(helpScroll>0);viText("gg");CHECK(!helpScroll);
        viText("q");CHECK(page==LocalShellPage && pwd()=="/proc");
      }
    }
    CHECK(execShellLine("man connect").ok());viText("/ssh\rnN");CHECK(page==Help);
    viText("q");CHECK(page==LocalShellPage && pwd()=="/proc");
    execShellLine("exit");CHECK(setPcMode(true,PcOutput::Protocol));
    run("man ssh",Status::Denied);
  }else if(name=="vfs.lock"){
    CHECK(canAutoSwitchInput() && setPcMode(true,PcOutput::Protocol));
    SerialKeys keys;feedPc(keys,":pw\t");CHECK(!strcmp(cmdField.text,"pw"));
    key(41,0,0);
#if CT_FEATURE_PING
    onlineWifi();run("shell");drainPc();
    CHECK(execShellLine("reboot").status==Status::Confirm);
    CT::Ping::Request req{};CHECK(CT::Ping::parseArgs("example.com",req).ok());
    CHECK(CT::Ping::start(req,true).status==Status::Pending);
    key(28,0,'y');
    CHECK(!ESP.restarts && page==LocalShellPage && drainPc().find("ERROR ")!=string::npos);
    CT::Ping::cancel();CT::Ping::simStep();poll();execShellLine("exit");
#endif
    CHECK(setPcMode(false));CHECK(setPcMode(true));
    CHECK(Profiles::savePin("4821"));run("clock");
    CHECK(!canAutoSwitchInput() && !setPcMode(false) && page==StandbyPage);
    wakeKey();CHECK(page==PinUnlock && !canAutoSwitchInput() && !standbySlow);
    CHECK(execCommand("cat /proc/version").status==Status::Denied);
    viText("4821\r");CHECK(page==Home);viText(":");CHECK(!canAutoSwitchInput());
    viText("\x1b");run("shell");CHECK(!canAutoSwitchInput());
  }else return false;
  return true;
}
