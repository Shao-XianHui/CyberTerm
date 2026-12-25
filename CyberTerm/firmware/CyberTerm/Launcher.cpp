#include <Arduino.h>
#include <U8g2lib.h>
#include <WiFi.h>
#include <new>
#include "Keyboard.h"
#include "Fields.h"
#include "Remote.h"
#include "Launcher.h"

#include "Networks.h"
namespace Launcher {
static constexpr char version[]="V1.1-dev";
enum Page { Splash, Home, Cable, Settings, Info, Bluetooth, Reconnect,
            Wireless, Scan, Networks, Manual, WifiPass, Joining, Network,
            SavedWifi, ForgetWifi, Accounts, Details, Forget, Address,
            Connecting, Verify, Password, Login, Shell, Leave, Closing, Notice };
static Page page=Splash,resume=Home,afterNotice=Home;
static bool splashShown,useSaved,redraw=true,keyChanged,protectedAP,saveFailed,canSave;
static bool pc;
bool pcMode(){return pc;}
const char *inputStatus(){return pc?"PC keys / COM":keyboardStatus();}
static uint32_t lastStats,since;
static int selected,focus,nets,option,row;
static const char *message="",*hint="";
static Field host,port,user,secret;
static char ssid[33];
static Profiles::Login pendingLogin{};
static Terminal *remote;
static VTermAllocatorFunctions *allocator;
// Durations only. No key codes, credentials or terminal output are retained.
static uint32_t lastPress,waitingSince,receivedAt;
static unsigned queueMs,replyMs,paintMs;
static unsigned dispatchMs,writeMs,waitMs,deliverMs;
static bool shareRadio;
static bool waiting,paintPending,measured,fastWifi;
static void resetTiming(){
  waiting=paintPending=measured=false;
  queueMs=replyMs=paintMs=0;
}
bool inputActive(){return page==Shell && uint32_t(micros()-lastPress)<300000;}
void frameSent(){
  if(page==Shell && paintPending){
    paintMs=uint32_t(micros()-receivedAt)/1000;
    paintPending=false;measured=true;
  }
}
static void wifiLatency(bool fast){
  WiFi.setSleep(!fast);
  fastWifi=WiFi.getSleep()==WIFI_PS_NONE;
  resetTiming();
}


void begin(VTermAllocatorFunctions *a){
  allocator=a;port.set("22");Profiles::begin();since=millis();
}
const char *wifiStatus(){return Net::status();}
bool statusChanged(){bool v=Net::changed;Net::changed=false;return v;}
View view(){return page==Cable?Usb:page==Shell?Ssh:Local;}
Terminal &shell(){return *remote;}
bool needsDraw(){bool value=redraw;redraw=false;return value;}
static void go(Page p){
  if(page==Password || page==WifiPass || page==Manual)secret.clear();
  page=p;since=millis();hint="";redraw=true;
}
static void notice(const char *s,Page next=Home){message=s;afterNotice=next;go(Notice);}
static void scan(){
  if(!Net::scan()){Net::off();notice("Wi-Fi scan failed",Wireless);return;}
  go(Scan);
}
static void connect(){
  if(!validHost(host.text)){focus=0;hint="Enter a hostname or IPv4 address";return;}
  unsigned number=parsePort(port.text);
  if(!number){focus=1;hint="Port must be 1 to 65535";return;}
  if(!user.text[0] || strchr(user.text,' ')){focus=2;hint="Enter a username without spaces";return;}
  if(!Net::online()){notice("F12 > Wi-Fi to connect first",Accounts);return;}
  wifiLatency(true);
  if(ESP.getFreePsram()<256*1024 || !Remote::start(host.text,number,user.text)){
    wifiLatency(false);notice("Not enough SSH memory",Accounts);return;
  }
  go(Connecting);
}
static void stop(){
  Profiles::wipe(&pendingLogin,sizeof pendingLogin);
  Remote::cancel();go(Closing);
}
bool setPcMode(bool enable){
  if(enable==pc)return false;
  // Entry is allowed only from the home page after a physical gesture.
  if(enable && (page!=Home || Remote::phase()!=Remote::Idle))return false;
  pc=enable;
  secret.clear();resume=Home;selected=0;row=0;
  if(Remote::phase()!=Remote::Idle)stop();
  else{
    if(page==Scan || page==Joining){Net::off();Net::idle();}
    if(page==Networks)WiFi.scanDelete();
    go(Home);
  }
  return true;
}
static void back(){
  switch(page){
    case Cable:case Shell:case Splash:case Closing:case Home:return;
    case Settings:go(resume);return;
    case Leave:case Info:case Bluetooth:case Wireless:go(Settings);return;
    case Reconnect:go(Bluetooth);return;
    case SavedWifi:case Network:go(Wireless);return;
    case ForgetWifi:go(SavedWifi);return;
    case Scan:case Joining:Net::off();go(Wireless);return;
    case Networks:WiFi.scanDelete();go(Wireless);return;
    case WifiPass:case Manual:go(Wireless);return;
    case Details:case Address:go(Accounts);return;
    case Forget:go(Accounts);return;
    case Notice:go(afterNotice);return;
    case Connecting:case Verify:case Password:case Login:stop();return;
    default:go(Home);return;
  }
}
static void openSettings(){
  resume=page;option=0;go(Settings);
}
static void options(){
  if(option==0){go(remote?Leave:Home);return;}
  if(option==1){go(Wireless);return;}
  if(option==2){go(Bluetooth);return;}
  go(Info);
}
static void setFields(const Profiles::Login &t){
  char number[6];snprintf(number,sizeof number,"%u",t.port);
  host.set(t.host);user.set(t.user);port.set(number);
}
static bool moveRow(uint8_t k,int &index,int total){
  if(total && (k==82 || k==81 || k==43)){
    index=(index+(k==82?total-1:1))%total;return true;
  }
  return false;
}
static void openAccounts(){
  row=0;go(Accounts);
}
static void launch(){
  if(pc && selected==0){hint="Hold KEY to return USB to TTY mode";return;}
  if(selected==0)go(Cable);
  else openAccounts();
}
static void chooseAccount(uint8_t k,bool enter){
  if(moveRow(k,row,Profiles::ssh.count+1))return;
  if(k==17 || (enter && row==Profiles::ssh.count)){ // N
    host.clear();user.clear();port.set("22");focus=0;go(Address);return;
  }
  Profiles::Login t{};
  if(row>=Profiles::ssh.count || !Profiles::ssh.read(row,t))return;
  if(k==76){go(Forget);return;}
  if(k==12 || k==79){go(Details);return;}
  if(k==8 || enter){
    setFields(t);focus=0;
    useSaved=enter;if(enter)connect();else go(Address);
  }
}
bool key(uint8_t k,uint8_t m,char c){
  if(page==Splash)return true;
  bool enter=k==40 || k==88,up=k==82,down=k==81;
  if(k==69 && !m){
    if(page==Cable || page==Shell || page==Home)openSettings();
    else back();
    return true;
  }
  if(page==Cable)return false;
  if(page==Shell){
    size_t before=remote->pending();
    remote->sendKey(k,m,c);
    if(remote->pending()>before){
      lastPress=pc?micros():keyboardReportAt();
      if(!waiting || uint32_t(lastPress-waitingSince)>2000000){
        queueMs=uint32_t(micros()-lastPress)/1000;
        waitingSince=lastPress;waiting=true;measured=paintPending=false;
        Remote::markKey();
      }
    }
    return true;
  }
  redraw=true;hint="";
  if(pc && (m&1) && k!=24)return true; // Ctrl+U only in local editors
  if(k==41){back();return true;}
  switch(page){
    case Home:
      if(moveRow(k,selected,2))break;
      if(c=='1' || c=='2'){selected=c-'1';launch();}
      else if(enter)launch();
      break;
    case Settings:
      if(moveRow(k,option,4))break;
      if(c>='1' && c<='4'){option=c-'1';options();}
      else if(enter)options();
      else if(remote && k==7 && !m)stop();
      break;
    case Bluetooth:
      if(k==21 && !m && !remote && !pc && keyboardReady())go(Reconnect);
      break;
    case Reconnect:
      if(k==28 && !m){
        bool accepted=keyboardReconnect();go(Bluetooth);
        if(!accepted)hint="Reconnect unavailable";
      }else if(k==17)back();
      break;
    case Wireless:
      if(remote){hint="End the SSH session before Wi-Fi changes";break;}
      if(k==7){Net::off();break;}
      if(k==22 || enter)scan();
      else if(k==16){row=0;go(SavedWifi);}
      else if(k==4)Net::idle();
      break;
    case SavedWifi:{
      if(moveRow(k,row,Profiles::wifi.count))break;
      Profiles::Wifi w{};
      if(!Profiles::wifi.count || !Profiles::wifi.read(row,w))break;
      if(k==76)go(ForgetWifi);
      else if(enter){
        strlcpy(ssid,w.name,sizeof ssid);
        Net::join(w.name,w.password,true);go(Joining);
      }
      break;
    }
    case ForgetWifi:
      if(k==28 && !m){
        Profiles::Wifi w{};
        if(Profiles::wifi.read(row,w) && Profiles::wifi.erase(row)){
          if(!strcmp(w.name,Net::ssid)){Net::off();Net::idle();}
          Net::next=0;row=0;go(SavedWifi);
        }else hint="Could not delete network";
      }else if(k==17)back();
      break;
    case Networks:
      if(up)focus=(focus+nets)%(nets+1);
      if(down || k==43)focus=(focus+1)%(nets+1);
      if(k==21){scan();break;} // R
      if(k==16 || (enter && focus==nets)){
        WiFi.scanDelete();go(Manual);break;
      }
      if(enter){
        auto mode=WiFi.encryptionType(focus);
        protectedAP=mode!=WIFI_AUTH_OPEN;
        if(protectedAP && mode!=WIFI_AUTH_WPA2_PSK && mode!=WIFI_AUTH_WPA_WPA2_PSK &&
           mode!=WIFI_AUTH_WPA3_PSK && mode!=WIFI_AUTH_WPA2_WPA3_PSK){
          hint="Use WPA2/WPA3 Personal or open Wi-Fi";break;
        }
        strlcpy(ssid,WiFi.SSID(focus).c_str(),sizeof ssid);
        WiFi.scanDelete();
        go(ssid[0]?WifiPass:Manual);
      }
      break;
    case Manual:
      if(enter && secret.text[0]){
        strlcpy(ssid,secret.text,sizeof ssid);
        protectedAP=true;go(WifiPass);
      }else secret.edit(k,m,c,32);
      break;
    case WifiPass:
      if(enter){
        if(protectedAP && strlen(secret.text)<8){hint="Use 8 to 63 characters";break;}
        Net::join(ssid,protectedAP?secret.text:"",true);go(Joining);
      }else if(protectedAP)secret.edit(k,m,c,63);
      break;
    case Network:if(enter)go(Home);break;
    case Accounts:chooseAccount(k,enter);break;
    case Details:
      if(k==76)go(Forget);
      else if(enter || k==8)chooseAccount(k,enter);
      break;
    case Forget:
      if(k==28 && !m){
        if(Profiles::ssh.erase(row)){host.clear();user.clear();port.set("22");openAccounts();}
        else hint="Could not delete account";
      }else if(k==17)back();
      break;
    case Address:{
      Field *fields[]={&host,&port,&user};
      if(k==43 || up || down)focus=(focus+((up || (k==43 && (m&0x22)))?2:1))%3;
      else if(enter){if(focus<2)focus++;else {useSaved=false;connect();}}
      else fields[focus]->edit(k,m,c,focus==0?96:focus==1?5:48);
      break;
    }
    case Verify:
      if(k==28 && !m)go(Password); // explicit Y only; Enter must not accept
      break;
    case Password:
      if(enter && secret.text[0]){
        strlcpy(pendingLogin.password,secret.text,sizeof pendingLogin.password);
        Remote::authenticate(secret.text);go(Login);
      }else secret.edit(k,m,c);
      break;
    case Leave:
      if(k==7 && !m)stop();
      else if(k==15 && !m)wifiLatency(!fastWifi); // L
      else if(k==5 && !m){ // B: compare keyboard connection intervals
        shareRadio=!shareRadio;
        keyboardShareRadio(shareRadio);resetTiming();
      }
      else if(enter)go(Shell);
      break;
    case Notice:if(enter)back();break;
    default:break;
  }
  return true;
}

static void pump(){
  char bytes[256];
  // Prioritize user input over parsing bulk terminal output.
  if(remote->pending()){
    size_t room=Remote::writable();
    if(room){
      size_t n=remote->read(bytes,room<sizeof bytes?room:sizeof bytes);
      Remote::send(bytes,n);
    }
  }
  for(int i=0;i<8;i++){
    size_t n=Remote::receive(bytes,sizeof bytes);
    if(!n)break;
    Remote::Sample t;
    if(waiting && Remote::sample(t)){
      waiting=false;
      receivedAt=micros();
      uint32_t elapsed=receivedAt-waitingSince;
      if(page==Shell && elapsed<2000000){
        dispatchMs=uint32_t(t.begin-waitingSince)/1000;
        writeMs=uint32_t(t.end-t.begin)/1000;
        waitMs=uint32_t(t.rx-t.end)/1000;
        deliverMs=uint32_t(receivedAt-t.rx)/1000;
        replyMs=elapsed/1000;
        paintPending=true;
      }
    }
    remote->receive(bytes,n);
    if(page==Shell)redraw=true;
  }
}
void keyboardLost(){
  if(Remote::phase()!=Remote::Idle && page!=Closing)stop();
  else if(page==WifiPass || page==Manual || page==Reconnect || page==Forget ||
          page==ForgetWifi)back();
}
static void verifyServer(){
  const char *finger=Remote::fingerprint();
  const unsigned number=parsePort(port.text);
  int pinned=Profiles::account(host.text,number,nullptr);
  Profiles::Login known{};
  if(pinned>=0 && (!Profiles::ssh.read(pinned,known) || strcmp(known.finger,finger))){
    keyChanged=true;stop();return;
  }
  strlcpy(pendingLogin.host,host.text,sizeof pendingLogin.host);
  strlcpy(pendingLogin.user,user.text,sizeof pendingLogin.user);
  strlcpy(pendingLogin.finger,finger,sizeof pendingLogin.finger);
  pendingLogin.port=number;
  int i=Profiles::account(host.text,number,user.text);
  canSave=Profiles::ready && !Profiles::damaged && (i>=0 || Profiles::ssh.count<5);
  if(page==Connecting && useSaved && i>=0){
    if(!Profiles::ssh.read(i,known) || strcmp(known.finger,finger)){
      keyChanged=true;stop();return;
    }
    strlcpy(pendingLogin.password,known.password,sizeof pendingLogin.password);
    Remote::authenticate(known.password);go(Login);
  }else go(pinned<0?Verify:Password);
}
static void online(){
  if(ESP.getFreePsram()<256*1024){stop();return;}
  remote=new(std::nothrow) Terminal;
  if(!remote){stop();return;}
  remote->begin(allocator);
  int i=Profiles::account(host.text,pendingLogin.port,user.text);
  Profiles::Login old{};
  saveFailed=!(i==0 && Profiles::ssh.read(0,old) && !strcmp(old.password,pendingLogin.password)) &&
             !Profiles::ssh.put(i,pendingLogin);
  Profiles::wipe(&pendingLogin,sizeof pendingLogin);
  shareRadio=true;keyboardShareRadio(true);
  go(Shell);
}
void poll(){
  if(page==Splash){
    if(!splashShown || millis()-since<3000)return;
    go(Home);
  }
  if((page==Leave || page==Info || page==Bluetooth || page==Wireless) &&
     millis()-lastStats>=3000)redraw=true;
  bool allowAuto=Remote::phase()==Remote::Idle && page!=Networks && page!=Manual &&
                 page!=WifiPass && page!=Scan;
  auto event=Net::poll(allowAuto);
  if(page==Joining){
    if(event==Net::Joined)go(Network);
    else if(event==Net::Failed)notice("Join failed. Check password and signal.",Wireless);
  }else if(page==Network && event==Net::Lost)go(Wireless);
  if(page==Scan){
    int count=WiFi.scanComplete();
    if(count>=0){
      nets=count>255?255:count;focus=0;Net::idle();go(Networks);
    }else if(count==WIFI_SCAN_FAILED || millis()-since>16000){
      Net::off();notice("Wi-Fi scan timed out",Wireless);
    }
  }
  auto phase=Remote::phase();
  if(phase==Remote::Finished){
    if(shareRadio)keyboardShareRadio(false);
    shareRadio=false;wifiLatency(false);
    Profiles::wipe(&pendingLogin,sizeof pendingLogin);
    delete remote;remote=nullptr;
    const char *status=Remote::finish();
    row=0;resume=Home;
    notice(keyChanged?"Host key changed. Connection blocked.":status,Accounts);
    keyChanged=false;
  }else if(page==Connecting && phase==Remote::CheckKey)verifyServer();
  else if(page==Login && phase==Remote::Online)online();
  if(remote && phase==Remote::Online)pump();
}
static void label(U8G2 *g,int y,const char *s,bool selected=false){
  if(selected){g->drawBox(8,y-15,384,21);g->setDrawColor(0);}
  g->setFont(selected?u8g2_font_8x13B_tf:u8g2_font_8x13_tf);
  g->drawStr(16,y,s);g->setDrawColor(1);
}
static void field(U8G2 *g,int y,const char *name,const Field &f,bool active,bool masked=false){
  char line[45];
  unsigned column=f.window(line,masked);
  label(g,y,name);
  g->drawFrame(12,y+6,376,25);
  if(active)g->drawFrame(13,y+7,374,23);
  g->drawStr(20,y+23,line);
  if(active)g->drawBox(20+8*column,y+25,8,2);
}
static void networkName(U8G2 *g,int y,const char *text){
  g->setFont(u8g2_font_wqy16_t_gb2312);
  g->drawUTF8(16,y,text);
}
static void splash(U8G2 *g){
  g->drawFrame(13,13,374,274);
  g->drawBox(154,72,92,44);g->setDrawColor(0);
  g->setFont(u8g2_font_10x20_tf);g->drawStr(185,100,">_");g->setDrawColor(1);
  g->setFont(u8g2_font_logisoso32_tf);
  g->drawStr((400-g->getStrWidth("CyberTerm"))/2,171,"CyberTerm");
  g->drawHLine(141,192,118);
  g->setFont(u8g2_font_10x20_tf);
  g->drawStr((400-g->getStrWidth(version))/2,225,version);
  g->sendBuffer();
  if(!splashShown){splashShown=true;since=millis();}
}
static void information(U8G2 *g){
  char b[64];
  snprintf(b,sizeof b,"ESP32-S3    %u MHz    Flash %u MiB    %s",
           unsigned(ESP.getCpuFreqMHz()),unsigned(ESP.getFlashChipSize()>>20),version);
  label(g,47,b,true);
  if(Net::online()){
    networkName(g,71,Net::ssid);
    snprintf(b,sizeof b,"IP %s   CH %d   %d dBm",WiFi.localIP().toString().c_str(),
             int(WiFi.channel()),int(WiFi.RSSI()));label(g,91,b);
    snprintf(b,sizeof b,"Gateway %s",WiFi.gatewayIP().toString().c_str());label(g,110,b);
  }else label(g,84,wifiStatus());
  snprintf(b,sizeof b,"MCHOSE K99 5.0   %s",keyboardStatus());label(g,135,b);
  unsigned us=keyboardIntervalUs();
  snprintf(b,sizeof b,"BLE interval %u.%02u ms   SSH %s",us/1000,us%1000/10,remote?"active":"idle");
  label(g,154,b);
  snprintf(b,sizeof b,"Heap KiB  free %u  low %u  largest %u",unsigned(ESP.getFreeHeap()/1024),
           unsigned(ESP.getMinFreeHeap()/1024),unsigned(ESP.getMaxAllocHeap()/1024));label(g,178,b);
  snprintf(b,sizeof b,"PSRAM free %u / %u KiB",unsigned(ESP.getFreePsram()/1024),
           unsigned(ESP.getPsramSize()/1024));label(g,198,b);
  static const unsigned appKiB=ESP.getSketchSize()/1024;
  snprintf(b,sizeof b,"Application %u KiB    Uptime %u s",appKiB,
           unsigned(millis()/1000));label(g,218,b);
  snprintf(b,sizeof b,"Saved   Wi-Fi %d/6   SSH %d/5   %s",Profiles::wifi.count,Profiles::ssh.count,
           Profiles::ready && !Profiles::damaged?"":"NVS error");label(g,238,b);
}
void draw(U8G2 *g){
  char buf[80];
  g->clearBuffer();g->setDrawColor(1);
  if(page==Splash){splash(g);return;}
  lastStats=millis();
  g->drawBox(0,0,400,26);g->setDrawColor(0);
  g->setFont(u8g2_font_8x13B_tf);g->drawStr(12,18,"CyberTerm");g->drawStr(112,18,version);
  const char *title=page==Home?"TERMINAL":page==Info?"SYSTEM INFO":
    page==Settings?"SETTINGS":page==Bluetooth || page==Reconnect?"BLUETOOTH":
    page>=Wireless && page<=ForgetWifi?"WI-FI":page==Notice?"STATUS":"SSH";
  g->drawStr(388-g->getStrWidth(title),18,title);
  g->setDrawColor(1);
  const char *help="Esc  Back";
  switch(page){
    case Home:
      label(g,64,"Select a terminal");
      for(int i=0;i<2;i++){
        int y=84+i*70;
        if(selected==i){g->drawBox(12,y,376,57);g->setDrawColor(0);}
        else g->drawFrame(12,y,376,57);
        g->setFont(u8g2_font_10x20_tf);
        g->drawStr(30,y+35,i?"2   Remote SSH":"1   Local TTY");
        g->setFont(u8g2_font_8x13_tf);
        g->drawStr(282,y+34,i?"Wi-Fi":"USB");
        g->setDrawColor(1);
      }
      if(!*hint)label(g,237,pc?"Hold KEY to exit PC keyboard mode":"Hold KEY for PC keyboard via USB");
      help="Up / Down   Enter   F12 Settings";break;
    case Settings:
      label(g,54,remote?"1   SSH diagnostics":"1   Terminal home",option==0);
      label(g,88,"2   Wi-Fi",option==1);
      label(g,122,"3   Bluetooth keyboard",option==2);
      label(g,156,"4   System information",option==3);
      if(remote)label(g,196,"D   Disconnect SSH");
      if(remote && saveFailed)label(g,223,"Account not saved. Check storage.");
      help="1-4   Enter Select   Esc / F12 Resume";break;
    case Info:information(g);break;
    case Bluetooth:{
      label(g,61,"MCHOSE K99 5.0");label(g,95,keyboardStatus(),true);
      unsigned us=keyboardIntervalUs();
      snprintf(buf,sizeof buf,"Connection interval  %u.%02u ms",us/1000,us%1000/10);
      label(g,132,buf);label(g,165,"Automatic discovery and reconnect");
      label(g,205,pc?"PC keyboard active. BLE input paused.":
            remote?"End SSH before reconnecting the keyboard.":"R   Reconnect keyboard");break;
    }
    case Reconnect:
      label(g,90,"Reconnect K99 and keep pairing data?");
      label(g,128,"Input stops until the keyboard reconnects.");
      help="Y Reconnect    N Cancel";break;
    case Wireless:
      label(g,54,wifiStatus(),true);
      if(Net::online()){
        networkName(g,82,Net::ssid);
        snprintf(buf,sizeof buf,"IP %s   %d dBm",WiFi.localIP().toString().c_str(),int(WiFi.RSSI()));
        label(g,105,buf);
      }
      if(remote)label(g,157,"End SSH to change Wi-Fi settings.");
      else{
        label(g,136,"S   Scan and join a network");
        label(g,161,"M   Manage saved networks");
        label(g,186,"A   Resume automatic connection");
        label(g,211,"D   Turn Wi-Fi off until reboot");
      }
      break;
    case SavedWifi:
      label(g,50,Profiles::wifi.count?"Saved networks":"No saved networks");
      for(int i=0;i<Profiles::wifi.count;i++){
        Profiles::Wifi w{};
        if(!Profiles::wifi.read(i,w))continue;
        int y=80+i*27;
        label(g,y,"",i==row);
        if(i==row)g->setDrawColor(0);
        networkName(g,y,w.name);g->setDrawColor(1);
      }
      help="Enter Connect   Del Forget   Esc Back";break;
    case ForgetWifi:{
      Profiles::Wifi w{};
      if(Profiles::wifi.read(row,w))networkName(g,75,w.name);
      label(g,125,"Forget this Wi-Fi network?");
      help="Y Forget    N Cancel";break;
    }
    case Scan:label(g,90,"Scanning 2.4 GHz networks ...");break;
    case Networks:{
      label(g,48,"Wi-Fi networks                     dBm");
      int first=focus/8*8;
      for(int i=first;i<=nets && i<first+8;i++){
        int y=73+(i-first)*22;
        if(i==nets){label(g,y,"+ Enter hidden SSID",i==focus);break;}
        label(g,y,"",i==focus);
        if(i==focus)g->setDrawColor(0);
        g->setClipWindow(14,y-15,290,y+6);
        networkName(g,y,WiFi.SSID(i).c_str());g->setMaxClipWindow();
        snprintf(buf,sizeof buf,"%s %4d",WiFi.encryptionType(i)==WIFI_AUTH_OPEN?"open":"lock",int(WiFi.RSSI(i)));
        g->setFont(u8g2_font_8x13_tf);g->drawStr(305,y,buf);g->setDrawColor(1);
      }
      help="Enter Join   R Rescan   M Manual   Esc Back";break;
    }
    case Manual:
      field(g,80,"Hidden SSID (WPA2 / WPA3 Personal)",secret,true);
      help="Enter Next    Ctrl+U Clear    Esc Back";break;
    case WifiPass:
      networkName(g,65,ssid);
      if(protectedAP)field(g,111,"Wi-Fi password",secret,true,true);
      else label(g,111,"Open network. Join without encryption?");
      label(g,185,"Saved locally after a successful join.");
      help="Enter Join    Ctrl+U Clear    Esc Back";break;
    case Joining:
      label(g,75,"Joining network ...");networkName(g,113,ssid);break;
    case Network:
      label(g,64,"Connected");networkName(g,101,Net::ssid);
      snprintf(buf,sizeof buf,"IP    %s",WiFi.localIP().toString().c_str());label(g,144,buf);
      label(g,180,Net::saved?"Saved for automatic connection.":"Not saved. Check Wi-Fi slots / storage.");
      help="Enter Home    Esc Wi-Fi";break;
    case Accounts:{
      label(g,48,"SSH accounts    /    most recent first");
      for(int i=0;i<Profiles::ssh.count;i++){
        Profiles::Login t{};
        if(!Profiles::ssh.read(i,t))continue;
        snprintf(buf,sizeof buf,"%.13s@%.24s:%u",t.user,t.host,t.port);
        label(g,76+i*25,buf,i==row);
      }
      label(g,76+Profiles::ssh.count*25,"+ New connection",row==Profiles::ssh.count);
      if(!Net::online())label(g,227,"Offline. Esc to home, then F12 > Wi-Fi.");
      help="Enter Open   I Info   E Edit   Del   N New";break;
    }
    case Details:case Forget:{
      Profiles::Login t{};
      if(!Profiles::ssh.read(row,t))break;
      label(g,47,page==Forget?"Delete this saved login?":"Saved login",true);
      for(unsigned i=0;i<strlen(t.host);i+=44){
        snprintf(buf,sizeof buf,"%.44s",t.host+i);label(g,72+(i/44)*16,buf);
      }
      snprintf(buf,sizeof buf,"Port %u    Password ********",t.port);label(g,126,buf);
      snprintf(buf,sizeof buf,"User %.40s",t.user);label(g,148,buf);
      if(strlen(t.user)>40)label(g,164,t.user+40);
      label(g,189,"Host key / SHA256");label(g,210,t.finger+7);
      help=page==Forget?"Y Delete   N Cancel":"Enter Connect   E Edit   Del Delete   Esc";
      break;
    }
    case Address:
      field(g,54,"Server  /  hostname or IPv4",host,focus==0);
      field(g,112,"Port",port,focus==1);
      field(g,170,"Username",user,focus==2);
      help="Tab Move   Ctrl+U Clear   Enter Next   Esc";break;
    case Connecting:label(g,88,"Connecting to SSH server ...");break;
    case Verify:
      label(g,52,"Verify the server key before signing in.");
      snprintf(buf,sizeof buf,"%.37s:%u",host.text,parsePort(port.text));
      label(g,87,buf);
      label(g,121,"SHA256");
      label(g,146,Remote::fingerprint()+7,true);
      label(g,188,"Compare with the server administrator.");
      label(g,214,"Saved with a successful login.");
      help="Y Trust this key    Esc Reject";break;
    case Password:
      snprintf(buf,sizeof buf,"%.18s @ %.23s",user.text,host.text);
      label(g,65,buf);
      field(g,110,"SSH password",secret,true,true);
      label(g,191,canSave?"Saved on success. Anyone here can sign in.":
            "Storage unavailable. Temporary login.",!canSave);
      help="Enter Sign in    Ctrl+U Clear    Esc Cancel";break;
    case Login:label(g,88,"Starting remote shell ...");break;
    case Leave:{
      lastStats=millis();
      unsigned interval=keyboardIntervalUs();
      label(g,46,"SSH session   D Disconnect   L Wi-Fi   B BLE");
      snprintf(buf,sizeof buf,"%s  %d dBm  BLE %u.%02u ms",
               fastWifi?"Low latency":"Power save",int(WiFi.RSSI()),
               interval/1000,(interval%1000)/10);
      label(g,69,buf,true);
      if(measured){
        snprintf(buf,sizeof buf,"Key queue %u ms   Key to RX %u ms",queueMs,replyMs);
        label(g,93,buf);
        snprintf(buf,sizeof buf,"Key to TX %u ms    SSH write %u ms",dispatchMs,writeMs);
        label(g,112,buf);
        snprintf(buf,sizeof buf,"Wait RX %u ms      To UI %u ms",waitMs,deliverMs);
        label(g,131,buf);
        snprintf(buf,sizeof buf,"RX to display write %u ms",paintMs);
        label(g,150,buf);
      }else label(g,103,"Type one key at the prompt, then F12.");
      snprintf(buf,sizeof buf,"Login PTY request %u ms   BLE %s",Remote::ptyMs(),shareRadio?"shared":"fast");
      label(g,169,buf);
      snprintf(buf,sizeof buf,"Free heap %u KiB   PSRAM %u KiB",
               unsigned(ESP.getFreeHeap()/1024),unsigned(ESP.getFreePsram()/1024));
      label(g,193,buf);
      snprintf(buf,sizeof buf,"Heap KiB  low %u  largest %u",unsigned(ESP.getMinFreeHeap()/1024),
               unsigned(ESP.getMaxAllocHeap()/1024));
      label(g,213,buf);
      snprintf(buf,sizeof buf,"SSH stack minimum free  %u B",Remote::stackSpare());
      label(g,232,buf);
      help="Enter / Esc   Resume session";break;}
    case Closing:label(g,88,"Closing connection ...");break;
    case Notice:label(g,103,message);help="Enter / Esc   Back";break;
    default:break;
  }
  if(*hint)label(g,248,hint);
  g->drawHLine(10,256,380);label(g,277,help);
  g->drawBox(0,288,400,12);g->setDrawColor(0);
  g->setFont(u8g2_font_6x10_tf);g->drawStr(6,298,inputStatus());g->drawStr(284,298,wifiStatus());g->setDrawColor(1);
  g->sendBuffer();
}
}
