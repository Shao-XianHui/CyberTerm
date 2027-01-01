#pragma once
#include "src/services/DeviceAccess.h"
#include "src/services/Nodes.h"

static void testDevices(const string &name){
  namespace S=CT::Storage;
  auto &card=S::sim();
  auto &files=card.files;
  sdSetupHome();
  static_assert(!CT::Board::external.directions);
  auto sh=[](const string &s){return execShellLine(s.c_str());};
  const char *drive="cp ~/value /dev/gpio-out0";
#ifndef CT_EXTERNAL_ENDPOINTS
  CHECK(name=="m4.closed");
  files["cyberterm/value"]="1";
  run("shell");
  CHECK(sh("ls /dev").ok());
  for(auto n:{"gpio-in0","gpio-out0","uart0-rx","uart0-tx","i2c-ext0"}){
    CHECK(shellScreenText().find(n)==string::npos);
    CHECK(!sh(string("cat /dev/")+n).ok());
  }
  CHECK(!sh(drive).ok() && !sh("cp /dev/uart0-rx ~/log").ok());
  CHECK(!files.count("cyberterm/log"));
#else
  namespace D=CT::Devices;
  auto &hw=D::adapter;
  auto yes=[](){key(28,0,'y');};
  auto cancel=[](){key(41,0,0);};
  auto advance=[](unsigned ms){fakeTime+=ms;poll();};
  auto confirm=[&](const char *cmd){CHECK(sh(cmd).status==Status::Confirm);yes();};
  if(name=="m4.discovery"){
    saveAccount("lab");
    files["cyberterm/bad.ct"]=string(drive)+"\n";
    CHECK(!execCommand("source /mnt/sd/cyberterm/bad.ct").ok());
    CHECK(!execCommand("cat /dev/gpio-in0").ok());
    run("shell");
    viText("touch ~/value\red ~/value\ra\r1\r.\rw\rq\r");
    auto &value=files.at("cyberterm/value");
    CHECK(D::validValue((const uint8_t*)value.data(),value.size()) && value[0]=='1');
    for(auto cmd:{"ls /dev","ll /dev","tree /dev","tree /"})CHECK(sh(cmd).ok());
    shellField.set("cp ~/value /dev/gpio-o");key(43,0,0);
    CHECK(strstr(shellField.text,"gpio-out0"));shellField.set("");
    for(auto &e:D::catalog){
      string p=string("/dev/")+e.name;
      for(auto cmd:{"head ","tail ","less ","sha256sum ","wc ","ed ","rm ","mkdir ","touch ","cd "})
        CHECK(!sh(cmd+p).ok());
      CHECK(!sh("cat "+p+" > ~/out").ok() && !files.count("cyberterm/out"));
      CHECK(!sh("cat "+p+" "+p).ok());
      CHECK(!sh("cat ~/value > "+p).ok() && !sh("cat ~/value >> "+p).ok());
      CHECK(!sh("cp /connections/lab "+p).ok());
      CHECK(!sh("cp "+p+" /dev/gpio-out0").ok());
      CHECK(!sh("mv ~/value "+p).ok());
    }
    for(auto cmd:{"cat /dev/gpio-out0","cat /dev/uart0-tx","cat /dev/uart0-rx",
                  "cp ~/value /dev/gpio-in0","cp ~/value /dev/uart0-rx",
                  "cp ~/value /dev/i2c-ext0","cp /dev/gpio-in0 ~/out",
                  "cp /dev/i2c-ext0 ~/out","cp /dev/uart0-rx ~/value"})CHECK(!sh(cmd).ok());
    CHECK(!hw.starts);
    viText("cp ~/value /dev/gpio-out0\r");cancel();CHECK(!hw.starts);
    viText("cp ~/value /dev/gpio-out0\r");yes();CHECK(hw.starts==1 && hw.writes==1);
  }else if(name=="m4.gpio"){
    run("shell");
    card.inserted=false;
    CHECK(!strcmp(sh("cat /dev/gpio-in0").message,"1"));
    hw.input=0;CHECK(!strcmp(sh("cat /dev/gpio-in0").message,"0"));
    hw.input=-1;CHECK(!sh("cat /dev/gpio-in0").ok() && hw.samples==3);
    CHECK(!sh(drive).ok());card.inserted=true;
    auto &v=files["cyberterm/value"];
    for(auto bad:{""," ","2"," 1","1 ","+1","01","1\r","1\n\n","0\r\n\n","\xef\xbb\xbf""1"}){
      v=bad;CHECK(sh(drive).status==Status::Invalid);
    }
    v=string("1\0",2);CHECK(!sh(drive).ok() && hw.starts==3);
    v="1";CHECK(sh(drive).status==Status::Confirm);
    CHECK(sh(drive).status==Status::Busy && execCommand("home").status==Status::Busy);
    v="0";yes();
    CHECK(sh(drive).status==Status::Confirm);++card.serial;yes();
    CHECK(sh(drive).status==Status::Confirm);++hw.generation;yes();
    CHECK(sh(drive).status==Status::Confirm);hw.unavailable=D::Drive;yes();hw.unavailable=0;
    CHECK(sh(drive).status==Status::Confirm);key(40,0,0);key(40,0,0);
    CHECK(!hw.writes);
    int n=0;
    for(auto good:{"0","1","0\n","1\n","0\r\n","1\r\n"}){
      v=good;CHECK(sh(drive).status==Status::Confirm);
      Terminal::dispatchingRepeat=true;yes();Terminal::dispatchingRepeat=false;
      CHECK(hw.writes==n);yes();CHECK(hw.writes==++n && hw.level==good[0]-'0');
    }
    CHECK(sh(drive).status==Status::Confirm);cancel();CHECK(hw.level==1);
    key(69,0,0);CHECK(hw.level==-1 && !D::resources.active);
    run("shell");confirm(drive);keyboardLost();CHECK(hw.level==-1);
    CHECK(sh(drive).status==Status::Confirm);page=PinUnlock;poll();
    CHECK(hw.writes==7 && !D::resources.active);
    page=LocalShellPage;
    hw.failWrite=true;confirm(drive);CHECK(hw.level==-1 && !D::resources.active);
    hw.failWrite=false;confirm(drive);CHECK(hw.level==1);
    hw.failRestore=true;keyboardLost();CHECK(D::resources.isolated&D::Drive);
    CHECK(!sh(drive).ok() && hw.writes==8);
  }else if(name=="m4.serial"){
    run("shell");
    const char *tx="cp ~/value /dev/uart0-tx",*rx="cp /dev/uart0-rx ~/log";
    auto &v=files["cyberterm/value"];
    auto missing=[&](){return !files.count("cyberterm/log");};
    for(unsigned len:{0,1,255,256,257}){
      v.clear();for(unsigned i=0;i<len;i++)v+=char(i);
      if(!len || len>256){CHECK(sh(tx).status==Status::Invalid);continue;}
      hw.quota=7;confirm(tx);
      for(int i=0;i<40 && D::resources.active;i++)advance(1);
      CHECK(!D::resources.active && hw.drained==len && !memcmp(hw.tx,v.data(),len));
      confirm(rx);memcpy(hw.rx,v.data(),len);hw.available=len;
      for(int i=0;i<8 && D::resources.active;i++)advance(1);
      if(len<256){advance(len==1?92:99);CHECK(missing());advance(1);}
      CHECK(files.at("cyberterm/log")==v);files.erase("cyberterm/log");
    }
    v="abcdefgh";hw.stalled=true;confirm(tx);advance(1);cancel();
    CHECK(hw.accepted==7 && !hw.drained && !D::resources.active);
    confirm(tx);advance(1);advance(1);advance(4997);CHECK(D::resources.active);
    advance(1);CHECK(!D::resources.active && hw.accepted==8 && !hw.drained);
    confirm(rx);advance(1999);CHECK(D::resources.active);advance(1);
    CHECK(missing() && !D::resources.active);
    for(int fault=0;fault<6;fault++){
      confirm(rx);hw.available=1;advance(1);CHECK(hw.consumed==1);
      if(fault==0)cancel();
      if(fault==1)hw.overflow=true;
      if(fault==2)card.diskFull=true;
      if(fault==3)files["cyberterm/log"]="old";
      if(fault==4)advance(5000);
      if(fault==5)++card.serial;
      advance(100);hw.overflow=card.diskFull=false;
      CHECK(!D::resources.active);
      if(fault==3){CHECK(files.at("cyberterm/log")=="old");files.erase("cyberterm/log");}
      CHECK(missing());
    }
  }else if(name=="m4.bus"){
    run("shell");
    auto readBus=[&](){return sh("cat /dev/i2c-ext0");};
    for(int owner=0;owner<2;owner++){
      CT::SharedWire::Guard internal;
      int value;
      CHECK(internal && readBus().status==Status::Busy);
      CHECK(CT::Vfs::measure(true,value)==Status::Busy);
    }
    for(int address:{0,0x18,0x70,0x7f}){hw.address=address;CHECK(!readBus().ok());}
    hw.address=0x52;
    for(int n:{0,3,17}){hw.requested=n;CHECK(!readBus().ok());}
    hw.requested=4;CHECK(!hw.transactions);
    hw.nack=true;CHECK(!readBus().ok());hw.nack=false;
    hw.returned=3;CHECK(!readBus().ok());hw.returned=4;
    hw.elapsedMs=21;CHECK(readBus().status==Status::Timeout);hw.elapsedMs=20;
    CHECK(!strcmp(readBus().message,"00 1B 80 FF") && hw.transactions==4);
    hw.uncertain=true;CHECK(!readBus().ok());hw.uncertain=false;
    CHECK(!readBus().ok() && hw.transactions==5 && !D::resources.active);
  }else if(name=="m4.protocol"){
    files["cyberterm/value"]="1";
    CHECK(setPcMode(true,PcOutput::Protocol));run("shell");
    CHECK(!sh("cat /dev/gpio-in0").ok() && !sh(drive).ok() && !hw.starts);
    CHECK(setPcMode(false));
    CHECK(setPcMode(true,PcOutput::Human));run("shell");
    confirm(drive);CHECK(hw.level==1);
    CHECK(setPcMode(false,PcOutput::Human));CHECK(hw.level==-1);
  }else if(name=="m4.resources"){
    auto &r=D::resources;
    D::Lease a,b;
    auto &tx=*D::lookup("uart0-tx"),&rx=*D::lookup("uart0-rx");
    auto copy=tx;CHECK(!r.acquire(copy,a).ok());
    hw.unavailable=D::Signals;CHECK(!r.acquire(tx,a).ok() && !r.active && !hw.starts);
    hw.unavailable=0;hw.failBegin=true;
    CHECK(!r.acquire(tx,a).ok() && !r.active && hw.releases==1);hw.failBegin=false;
    CHECK(r.acquire(tx,a).ok());auto stale=a;
    CHECK(!r.acquire(rx,b).ok() && r.valid(a));
    CHECK(r.release(a) && !r.release(a));
    CHECK(r.acquire(tx,b).ok() && !r.release(stale) && r.valid(b));
    hw.failRestore=true;CHECK(!r.release(b) && !r.active);hw.failRestore=false;
    CHECK(!r.acquire(rx,a).ok() && !r.acquire(tx,b).ok());
    CHECK(r.acquire(*D::lookup("gpio-in0"),a).ok() && r.release(a));
    printf("M4 host transfer=%zu resources=%zu\n",sizeof(D::Transfer),sizeof(D::Resources));
  }else CHECK(false);
#endif
}
