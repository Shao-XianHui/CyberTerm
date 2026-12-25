#include <Arduino.h>
#include <U8g2lib.h>
#include <WiFi.h>
#include <new>
#include "Keyboard.h"
#include "Fields.h"
#include "Remote.h"
#include "Launcher.h"
#include "Clock.h"
#include "Sound.h"
#include "QrCode.h"
#include "Battery.h"
#include "Standby.h"
#include "Tutor.h"

#include "Networks.h"
namespace Launcher {
static constexpr char version[]="V1.3";
enum Page { Splash, Home, Cable, Settings, Info, Bluetooth, Reconnect, ForgetBt,
            Wireless, Scan, Networks, Manual, WifiPass, Joining, Network,
            SavedWifi, ForgetWifi, Accounts, Details, Forget, KeyInfo, RegenKey, ForgetKey, Address,
            Connecting, Verify, Password, Login, Shell, Leave, Closing, Disconnected, Help, Notice,
            PowerSettings, PinUnlock, PinSetup, PinResetConfirm, StandbyPage, TutorPage };
static Page page=Splash,resume=Home,afterNotice=Home,helpReturn=Home;
static Page unlockTarget=Home,standbyReturn=Home;
static bool splashShown,useSaved,useKeyAuth,redraw=true,keyChanged,protectedAP,saveFailed,canSave,clockChanged;
static bool pc,keyLoaded,batteryChanged,scrollBarDirty,userStopped,wasOnline;
static bool cmdMode,scrollSearching,acctFiltering;
static char keyPub[128],keyFinger[56];
static QrCode::Matrix *keyQr;
static char keyCmd[320];
static size_t keyCmdOff,keyCmdLen;
static Field cmdField,searchField,alias;
static char cmdHist[8][65]{};
static int cmdHistCount,cmdHistPos=-1,helpScroll;
static Terminal *localTerm;
static uint8_t idleMin=5,stbStyle=0;
static uint32_t lastActivity=0,pinLockUntil=0;
static int pinFails=0,pinSetupStep=0,powerOpt=0;
static char pinDraft[8]{};
static bool standbySlow=false;
static int acctMap[16]{};
static int acctMapCount=0;
bool pcMode(){return pc;}
bool inStandby(){return page==StandbyPage;}
const char *inputStatus(){return pc?"PC keys / COM":keyboardStatus();}
void attachLocalTerminal(Terminal *t){localTerm=t;}
const char *batteryText(){return Battery::text();}
bool batteryLow(){return Battery::isLow();}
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
  allocator=a;port.set("22");Profiles::begin();Sound::begin(Profiles::soundEnabled());
  idleMin=Profiles::idleMinutes();stbStyle=Profiles::standbyStyle();
  Battery::begin();since=millis();lastActivity=since;
}
static void touchActivity(){lastActivity=millis();}
static void setStandbyPower(bool slow){
  if(slow==standbySlow)return;
  standbySlow=slow;
#ifdef ARDUINO_ARCH_ESP32
  // Do NOT call setCpuFrequencyMhz() dynamically while TinyUSB/BLE/SPI/I2S are active;
  // it breaks peripheral clocks on ESP32-S3. Use Wi-Fi modem sleep + WFI idle delay instead.
  if(WiFi.getMode()!=WIFI_OFF){
    if(slow)WiFi.setSleep(WIFI_PS_MAX_MODEM);
    else WiFi.setSleep(!fastWifi);
  }
#endif
}
static void go(Page p);
static void enterStandby(Page ret){
  standbyReturn=ret;
  setStandbyPower(true);
  go(StandbyPage);
}
static void wakeFromStandby(){
  setStandbyPower(false);
  touchActivity();
  if(Profiles::hasPin()){
    unlockTarget=standbyReturn;
    secret.clear();
    Sound::play(Sound::Move);
    go(PinUnlock);
  }else{
    Sound::play(Sound::Confirm);
    go(standbyReturn);
  }
}
void wakeKey(){
  if(page==StandbyPage)wakeFromStandby();
}
static void startTutor(){
  Tutor::start();
  Sound::play(Sound::Confirm);
  go(TutorPage);
}
static void finishTutor(Tutor::Result r){
  Profiles::saveTutorSeen(true);
  if(r==Tutor::ExitWifi)go(Wireless);
  else go(Home);
}
static void startPinLock(Page target){
  unlockTarget=target;
  secret.clear();
  go(PinUnlock);
}
static void openPinSetup(){
  secret.clear();
  Profiles::wipe(pinDraft,sizeof pinDraft);
  pinSetupStep=Profiles::hasPin()?0:1;
  Sound::play(Sound::Confirm);
  go(PinSetup);
}
const char *wifiStatus(){return Net::status();}
const char *clockText(){return Clock::text();}
bool statusChanged(){
  bool v=Net::changed || clockChanged || batteryChanged || scrollBarDirty;
  Net::changed=clockChanged=batteryChanged=scrollBarDirty=false;
  return v;
}
bool scrollBarText(char *buf,size_t len){
  Terminal *t=page==Cable?localTerm:page==Shell?remote:nullptr;
  if(!t || !t->inScrollMode())return false;
  if(scrollSearching){
    snprintf(buf,len,"/%s_",searchField.text);
  }else if(t->searchQuery()[0]){
    snprintf(buf,len,"[SCROLL -%d/%d /%s %d/%d]",t->scrollOffset(),t->scrollTotal(),
             t->searchQuery(),t->searchPos(),t->searchCount());
  }else{
    snprintf(buf,len,"[SCROLL -%d/%d  j/k ^U/^D / q]",t->scrollOffset(),t->scrollTotal());
  }
  return true;
}
View view(){return page==Cable?Usb:page==Shell?Ssh:Local;}
Terminal &shell(){return *remote;}
bool needsDraw(){bool value=redraw;redraw=false;return value;}
static void rebuildAcctMap();
static void go(Page p){
  if(page==Password || page==WifiPass || page==Manual || page==PinUnlock || page==PinSetup)secret.clear();
  if(page==PinSetup && p!=PinSetup)Profiles::wipe(pinDraft,sizeof pinDraft);
  cmdMode=false;cmdField.clear();cmdHistPos=-1;
  if(p!=Accounts){acctFiltering=false;searchField.clear();}
  else rebuildAcctMap();
  page=p;since=millis();hint="";redraw=true;
}
static void notice(const char *s,Page next=Home,bool error=true){
  if(error)Sound::play(Sound::Error);
  message=s;afterNotice=next;go(Notice);
}
static void scan(){
  if(!Net::scan()){Net::off();notice("Wi-Fi scan failed",Wireless);return;}
  go(Scan);
}
static void loadKeyView(){
  Profiles::DeviceKey dk{};
  keyLoaded=Profiles::readKey(dk);
  if(keyLoaded){
    strlcpy(keyPub,dk.pub,sizeof keyPub);
    strlcpy(keyFinger,dk.finger,sizeof keyFinger);
    if(!keyQr){
#ifdef ARDUINO_ARCH_ESP32
      keyQr=static_cast<QrCode::Matrix*>(ps_calloc(1,sizeof(QrCode::Matrix)));
#else
      keyQr=new(std::nothrow) QrCode::Matrix;
#endif
    }
    if(keyQr)QrCode::encode(keyPub,*keyQr);
  }else{
    keyPub[0]=keyFinger[0]=0;
    if(keyQr)keyQr->size=0;
  }
}
static bool createDeviceKey(){
  Profiles::DeviceKey dk{};
  if(!Remote::generateKey(dk.pem,sizeof dk.pem,dk.pub,sizeof dk.pub,dk.finger,sizeof dk.finger))return false;
  if(!Profiles::saveKey(dk))return false;
  loadKeyView();
  return keyLoaded;
}
static bool safePubKey(const char *s){
  if(strncmp(s,"ssh-ed25519 ",12))return false;
  for(const char *p=s;*p;++p){
    char ch=*p;
    bool ok=(ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||
            ch=='+'||ch=='/'||ch=='='||ch=='-'||ch==' ';
    if(!ok)return false;
  }
  return true;
}
static void installDeviceKey(){
  if(!remote)return;
  Profiles::DeviceKey dk{};
  if(!Profiles::readKey(dk)){
    if(!createDeviceKey() || !Profiles::readKey(dk)){
      hint="Could not create SSH key";Sound::play(Sound::Error);return;
    }
  }
  if(!safePubKey(dk.pub)){hint="Invalid SSH public key";Sound::play(Sound::Error);return;}
  int n=snprintf(keyCmd,sizeof keyCmd,
    "mkdir -p ~/.ssh && chmod 700 ~/.ssh && K='%s' && "
    "(grep -qxF \"$K\" ~/.ssh/authorized_keys 2>/dev/null || "
    "printf '%%s\\n' \"$K\" >> ~/.ssh/authorized_keys) && "
    "chmod 600 ~/.ssh/authorized_keys && echo KEY_OK\r",dk.pub);
  if(n<=0 || size_t(n)>=sizeof keyCmd){
    keyCmdOff=keyCmdLen=0;hint="Key command too long";Sound::play(Sound::Error);return;
  }
  keyCmdOff=0;keyCmdLen=size_t(n);
  // Upgrade matching saved account to key auth so future logins need no password.
  unsigned number=parsePort(port.text);
  int idx=Profiles::account(host.text,number,user.text);
  Profiles::Login rec{};
  if(idx>=0 && Profiles::ssh.read(idx,rec) && !rec.usesKey()){
    strlcpy(rec.password,Profiles::Login::KeyMarker,sizeof rec.password);
    Profiles::ssh.put(idx,rec);
  }
  useKeyAuth=true;
  Sound::play(Sound::Confirm);
  go(Shell);
}
static void connect(){
  if(!validHost(host.text)){focus=0;hint="Enter a hostname or IPv4 address";Sound::play(Sound::Error);return;}
  unsigned number=parsePort(port.text);
  if(!number){focus=1;hint="Port must be 1 to 65535";Sound::play(Sound::Error);return;}
  if(!user.text[0] || strchr(user.text,' ')){focus=2;hint="Enter a username without spaces";Sound::play(Sound::Error);return;}
  if(!Profiles::validAlias(alias.text)){focus=3;hint="Alias: letters, digits, - or _ (max 24)";Sound::play(Sound::Error);return;}
  if(alias.text[0]){
    int existing=Profiles::accountByAlias(alias.text);
    int self=Profiles::account(host.text,number,user.text);
    if(existing>=0 && existing!=self){focus=3;hint="Alias already used by another account";Sound::play(Sound::Error);return;}
  }
  if(useKeyAuth && !Profiles::hasKey()){focus=4;hint="Press K on Accounts to create a key";Sound::play(Sound::Error);return;}
  if(!Net::online()){notice("F12 > Wi-Fi to connect first",Accounts);return;}
  wifiLatency(true);
  if(ESP.getFreePsram()<256*1024 || !Remote::start(host.text,number,user.text)){
    wifiLatency(false);notice("Not enough SSH memory",Accounts);return;
  }
  Sound::play(Sound::Confirm);
  go(Connecting);
}
static void stop(){
  userStopped=true;
  keyCmdOff=keyCmdLen=0;
  Profiles::wipe(&pendingLogin,sizeof pendingLogin);
  Remote::cancel();go(Closing);
}
bool setPcMode(bool enable){
  if(enable==pc)return false;
  // Entry is allowed from Home, Tutor, or PinUnlock after a physical KEY gesture.
  if(enable && ((page!=Home && page!=TutorPage && page!=PinUnlock && page!=PinResetConfirm) ||
                Remote::phase()!=Remote::Idle))return false;
  pc=enable;
  secret.clear();resume=Home;selected=0;row=0;
  if(Remote::phase()!=Remote::Idle)stop();
  else if(page==PinUnlock || page==PinResetConfirm){
    // Never bypass PIN lock when toggling PC keyboard mode; remain locked.
    redraw=true;
  }else{
    if(page==Scan || page==Joining){Net::off();Net::idle();}
    if(page==Networks)WiFi.scanDelete();
    go(Home);
  }
  return true;
}
static void back(bool audible=true){
  switch(page){
    case Cable:case Shell:case Splash:case Closing:case Home:return;
    case Settings:if(audible)Sound::play(Sound::Back);go(resume);return;
    case Leave:case Info:case Bluetooth:case Wireless:case PowerSettings:case PinSetup:if(audible)Sound::play(Sound::Back);go(Settings);return;
    case PinResetConfirm:if(audible)Sound::play(Sound::Back);go(PinUnlock);return;
    case PinUnlock:return;
    case StandbyPage:wakeFromStandby();return;
    case TutorPage:if(audible)Sound::play(Sound::Back);finishTutor(Tutor::ExitHome);return;
    case Reconnect:case ForgetBt:if(audible)Sound::play(Sound::Back);go(Bluetooth);return;
    case SavedWifi:case Network:if(audible)Sound::play(Sound::Back);go(Wireless);return;
    case ForgetWifi:if(audible)Sound::play(Sound::Back);go(SavedWifi);return;
    case Scan:case Joining:if(audible)Sound::play(Sound::Back);Net::off();go(Wireless);return;
    case Networks:if(audible)Sound::play(Sound::Back);WiFi.scanDelete();go(Wireless);return;
    case WifiPass:case Manual:if(audible)Sound::play(Sound::Back);go(Wireless);return;
    case Details:case Address:case KeyInfo:case Disconnected:if(audible)Sound::play(Sound::Back);go(Accounts);return;
    case RegenKey:case ForgetKey:if(audible)Sound::play(Sound::Back);go(KeyInfo);return;
    case Forget:if(audible)Sound::play(Sound::Back);go(Accounts);return;
    case Help:if(audible)Sound::play(Sound::Back);go(helpReturn);return;
    case Notice:if(audible)Sound::play(Sound::Back);go(afterNotice);return;
    case Connecting:case Verify:case Password:case Login:if(audible)Sound::play(Sound::Back);stop();return;
    default:if(audible)Sound::play(Sound::Back);go(Home);return;
  }
}
static void toggleSound(){
  bool next=!Sound::isEnabled();
  Sound::setEnabled(next);
  if(next)Sound::play(Sound::Confirm);
  if(!Profiles::saveSound(next))hint="Sound setting not saved";
}
static void setSound(bool enable){
  if(Sound::isEnabled()==enable)return;
  Sound::setEnabled(enable);
  if(enable)Sound::play(Sound::Confirm);
  if(!Profiles::saveSound(enable))hint="Sound setting not saved";
}
static void openSettings(){
  resume=page;option=0;Sound::play(Sound::Confirm);go(Settings);
}
static void openHelp(){
  if(page!=Help)helpReturn=page;
  helpScroll=0;Sound::play(Sound::Confirm);go(Help);
}
static void options(){
  if(option==4){toggleSound();return;}
  if(option==5){powerOpt=0;Sound::play(Sound::Confirm);go(PowerSettings);return;}
  if(option==6){openPinSetup();return;}
  if(option==7){startTutor();return;}
  Sound::play(Sound::Confirm);
  if(option==0){go(remote?Leave:Home);return;}
  if(option==1){go(Wireless);return;}
  if(option==2){go(Bluetooth);return;}
  go(Info);
}
static void setFields(const Profiles::Login &t){
  char number[6];snprintf(number,sizeof number,"%u",t.port);
  host.set(t.host);user.set(t.user);port.set(number);alias.set(t.alias);
  useKeyAuth=t.usesKey();
}
static void submitKeyAuth(){
  Profiles::DeviceKey dk{};
  if(!Profiles::readKey(dk)){stop();return;}
  strlcpy(pendingLogin.password,Profiles::Login::KeyMarker,sizeof pendingLogin.password);
  Remote::authenticateKey(dk.pem);
  go(Login);
}
static bool isPlain(uint8_t m){return !(m&0x77);}
static bool isShiftOnly(uint8_t m){return (m&0x22) && !(m&0x55);}
static bool isBackKey(uint8_t k,uint8_t m){return isPlain(m) && (k==11 || k==20);} // h or q
static bool isDelKey(uint8_t k,uint8_t m){return k==76 || (isPlain(m) && (k==27 || k==7));} // Del, x, d
static bool moveRow(uint8_t k,uint8_t m,char c,int &index,int total){
  if(!total)return false;
  bool up=(k==82) || (k==43 && (m&0x22)) || (isPlain(m) && c=='k'); // Up, Shift+Tab, k
  bool down=(k==81) || (k==43 && !(m&0x22)) || (isPlain(m) && c=='j'); // Down, Tab, j
  bool top=(k==74) || (!(m&0x55) && c=='g'); // Home, g
  bool bot=(k==77) || (!(m&0x55) && c=='G'); // End, G
  if(up){index=(index+total-1)%total;Sound::play(Sound::Move);return true;}
  if(down){index=(index+1)%total;Sound::play(Sound::Move);return true;}
  if(top){index=0;Sound::play(Sound::Move);return true;}
  if(bot){index=total-1;Sound::play(Sound::Move);return true;}
  return false;
}
static bool ciContains(const char *hay,const char *needle){
  if(!needle || !*needle)return true;
  size_t nl=strlen(needle);
  for(const char *p=hay;*p;++p){
    size_t i=0;
    while(i<nl && p[i] && tolower((unsigned char)p[i])==tolower((unsigned char)needle[i]))++i;
    if(i==nl)return true;
  }
  return false;
}
static void rebuildAcctMap(){
  acctMapCount=0;
  const char *q=searchField.text;
  for(int i=0;i<Profiles::ssh.count && acctMapCount<16;i++){
    Profiles::Login t{};
    if(!Profiles::ssh.read(i,t))continue;
    if(!*q || ciContains(t.alias,q) || ciContains(t.host,q) || ciContains(t.user,q))
      acctMap[acctMapCount++]=i;
  }
  if(row>acctMapCount)row=acctMapCount;
}
static void openAccounts(){
  row=0;acctFiltering=false;searchField.clear();rebuildAcctMap();go(Accounts);
}
static void launch(){
  if(pc && selected==0){hint="Hold KEY to return USB to TTY mode";Sound::play(Sound::Error);return;}
  Sound::play(Sound::Confirm);
  if(selected==0)go(Cable);
  else openAccounts();
}
static bool enterScrollOn(Page target){
  Terminal *t=target==Cable?localTerm:target==Shell?remote:nullptr;
  if(!t){hint="No active terminal session";Sound::play(Sound::Error);return false;}
  if(t->inAltScreen()){hint="Scroll disabled in full-screen app";Sound::play(Sound::Error);return false;}
  if(!t->enterScroll(0)){hint="Scroll buffer unavailable";Sound::play(Sound::Error);return false;}
  scrollSearching=false;searchField.clear();
  scrollBarDirty=true;
  if(page!=target)go(target);
  Sound::play(Sound::Move);
  return true;
}
static bool parseSshSpec(const char *arg,bool &keyFlag,char *aOut,size_t aLen,
                         char *uOut,size_t uLen,char *hOut,size_t hLen,char *pOut,size_t pLen){
  keyFlag=false;
  if(aOut && aLen)aOut[0]=0;
  while(*arg==' ')++arg;
  while(*arg=='-'){
    if(!strncmp(arg,"-k ",3)){keyFlag=true;arg+=3;while(*arg==' ')++arg;}
    else if(!strncmp(arg,"-a ",3) && aOut && aLen){
      arg+=3;while(*arg==' ')++arg;
      const char *sp=strchr(arg,' ');
      if(!sp)return false;
      size_t al=size_t(sp-arg);
      if(!al || al>=aLen)return false;
      memcpy(aOut,arg,al);aOut[al]=0;
      if(!Profiles::validAlias(aOut))return false;
      arg=sp+1;while(*arg==' ')++arg;
    }else return false;
  }
  const char *at=strchr(arg,'@');
  if(!at || at==arg)return false;
  size_t ul=size_t(at-arg);
  if(ul>=uLen)return false;
  memcpy(uOut,arg,ul);uOut[ul]=0;
  if(strchr(uOut,' '))return false;
  const char *hp=at+1;
  const char *colon=strchr(hp,':');
  size_t hl=colon?size_t(colon-hp):strlen(hp);
  if(!hl || hl>=hLen)return false;
  memcpy(hOut,hp,hl);hOut[hl]=0;
  if(!validHost(hOut))return false;
  if(colon){
    const char *ps=colon+1;
    if(!parsePort(ps) || strlen(ps)>=pLen)return false;
    strlcpy(pOut,ps,pLen);
  }else strlcpy(pOut,"22",pLen);
  return true;
}
static int resolveAccountArg(const char *arg){
  if(!arg || !*arg)return -1;
  // 1..16 numeric index
  bool allDig=true;
  for(const char *p=arg;*p;++p)if(*p<'0'||*p>'9'){allDig=false;break;}
  if(allDig){
    unsigned n=parsePort(arg);
    if(n>=1 && n<=unsigned(Profiles::ssh.count))return int(n-1);
    return -1;
  }
  int byAlias=Profiles::accountByAlias(arg);
  if(byAlias>=0)return byAlias;
  bool kf=false;char u[49]{},h[97]{},p[6]{};
  if(parseSshSpec(arg,kf,nullptr,0,u,sizeof u,h,sizeof h,p,sizeof p))
    return Profiles::account(h,parsePort(p),u);
  return -1;
}
static void pushHistory(const char *cmd){
  if(!cmd || !*cmd)return;
  if(cmdHistCount && !strcmp(cmdHist[0],cmd))return;
  int lim=cmdHistCount<8?cmdHistCount:7;
  for(int i=lim;i>0;i--)strlcpy(cmdHist[i],cmdHist[i-1],sizeof cmdHist[i]);
  strlcpy(cmdHist[0],cmd,sizeof cmdHist[0]);
  if(cmdHistCount<8)++cmdHistCount;
}
static void execCommand(const char *raw){
  while(*raw==' ')++raw;
  if(!*raw)return;
  char line[65];strlcpy(line,raw,sizeof line);
  size_t len=strlen(line);
  while(len && line[len-1]==' ')line[--len]=0;
  if(!len)return;
  pushHistory(line);
  char verb[16]{};
  const char *sp=strchr(line,' ');
  size_t vl=sp?size_t(sp-line):len;
  if(vl>=sizeof verb)vl=sizeof verb-1;
  memcpy(verb,line,vl);verb[vl]=0;
  const char *arg=sp?sp+1:"";
  while(*arg==' ')++arg;
  if(!strcmp(verb,"help") || !strcmp(verb,"h") || !strcmp(verb,"?")){openHelp();return;}
  if(!strcmp(verb,"q") || !strcmp(verb,"quit") || !strcmp(verb,"q!")){
    if(remote && (page==Settings || page==Leave)){Sound::play(Sound::Confirm);stop();}
    else back();
    return;
  }
  if(!strcmp(verb,"home")){
    if(remote){hint="End SSH first (:q)";Sound::play(Sound::Error);return;}
    Sound::play(Sound::Confirm);go(Home);return;
  }
  if(!strcmp(verb,"tty")){
    if(remote){hint="End SSH first (:q)";Sound::play(Sound::Error);return;}
    if(pc){hint="Hold KEY to return USB to TTY mode";Sound::play(Sound::Error);return;}
    Sound::play(Sound::Confirm);go(Cable);return;
  }
  if(!strcmp(verb,"accounts") || !strcmp(verb,"ls")){
    if(remote){hint="End SSH first (:q)";Sound::play(Sound::Error);return;}
    Sound::play(Sound::Confirm);openAccounts();return;
  }
  if(!strcmp(verb,"info")){Sound::play(Sound::Confirm);go(Info);return;}
  if(!strcmp(verb,"key")){
    if(remote){installDeviceKey();return;}
    loadKeyView();Sound::play(Sound::Confirm);go(KeyInfo);return;
  }
  if(!strcmp(verb,"sound")){
    if(!*arg || !strcmp(arg,"toggle"))toggleSound();
    else if(!strcmp(arg,"on"))setSound(true);
    else if(!strcmp(arg,"off"))setSound(false);
    else{hint="Usage: :sound [on|off|toggle]";Sound::play(Sound::Error);}
    return;
  }
  if(!strcmp(verb,"scroll")){
    if(resume==Cable || resume==Shell)enterScrollOn(resume);
    else{hint="Open TTY or SSH first";Sound::play(Sound::Error);}
    return;
  }
  if(!strcmp(verb,"bt")){
    if(remote && *arg){hint="End SSH before changing Bluetooth";Sound::play(Sound::Error);return;}
    if(!*arg){Sound::play(Sound::Confirm);go(Bluetooth);return;}
    if(!strcmp(arg,"reconnect") && !pc && keyboardReady()){Sound::play(Sound::Confirm);go(Reconnect);return;}
    if(!strcmp(arg,"forget")){Sound::play(Sound::Confirm);go(ForgetBt);return;}
    hint="Usage: :bt [reconnect|forget]";Sound::play(Sound::Error);return;
  }
  if(!strcmp(verb,"wifi")){
    if(remote && *arg){hint="End SSH before Wi-Fi changes";Sound::play(Sound::Error);return;}
    if(!*arg){Sound::play(Sound::Confirm);go(Wireless);return;}
    if(!strcmp(arg,"scan")){Sound::play(Sound::Confirm);scan();return;}
    if(!strcmp(arg,"saved")){row=0;Sound::play(Sound::Confirm);go(SavedWifi);return;}
    if(!strcmp(arg,"on")){Net::idle();Sound::play(Sound::Confirm);return;}
    if(!strcmp(arg,"off")){Net::off();Sound::play(Sound::Confirm);return;}
    hint="Usage: :wifi [scan|saved|on|off]";Sound::play(Sound::Error);return;
  }
  if(!strcmp(verb,"tutor") || !strcmp(verb,"vimtutor")){
    if(remote){hint="End SSH first (:q)";Sound::play(Sound::Error);return;}
    startTutor();return;
  }
  if(!strcmp(verb,"clock") || !strcmp(verb,"sleep")){
    Page ret=(page==Settings)?resume:page;
    if(ret==StandbyPage || ret==PinUnlock || ret==Splash)ret=Home;
    Sound::play(Sound::Confirm);
    enterStandby(ret);return;
  }
  if(!strcmp(verb,"lock")){
    if(!Profiles::hasPin()){hint="Set a PIN first (:pin)";Sound::play(Sound::Error);return;}
    Page ret=(page==Settings)?resume:page;
    if(ret==StandbyPage || ret==PinUnlock || ret==Splash)ret=Home;
    Sound::play(Sound::Confirm);
    startPinLock(ret);return;
  }
  if(!strcmp(verb,"pin")){
    if(remote){hint="End SSH before changing PIN";Sound::play(Sound::Error);return;}
    openPinSetup();return;
  }
  if(!strcmp(verb,"alias")){
    if(remote){hint="End SSH first (:q)";Sound::play(Sound::Error);return;}
    if(!*arg){hint="Usage: :alias <1-16|alias|user@host> [new]";Sound::play(Sound::Error);return;}
    char target[65]{},newAlias[25]{};
    const char *sp2=strchr(arg,' ');
    if(sp2){
      size_t tl=size_t(sp2-arg);
      if(tl>=sizeof target)tl=sizeof target-1;
      memcpy(target,arg,tl);target[tl]=0;
      const char *na=sp2+1;while(*na==' ')++na;
      strlcpy(newAlias,na,sizeof newAlias);
    }else strlcpy(target,arg,sizeof target);
    int idx=resolveAccountArg(target);
    if(idx<0){hint="Account not found";Sound::play(Sound::Error);return;}
    if(!Profiles::validAlias(newAlias)){hint="Alias: letters, digits, - or _ (max 24)";Sound::play(Sound::Error);return;}
    if(newAlias[0]){
      int dup=Profiles::accountByAlias(newAlias);
      if(dup>=0 && dup!=idx){hint="Alias already in use";Sound::play(Sound::Error);return;}
    }
    Profiles::Login rec{};
    if(!Profiles::ssh.read(idx,rec)){hint="Could not read account";Sound::play(Sound::Error);return;}
    strlcpy(rec.alias,newAlias,sizeof rec.alias);
    if(!Profiles::ssh.put(idx,rec)){hint="Could not save alias";Sound::play(Sound::Error);return;}
    Sound::play(Sound::Confirm);
    if(page==Accounts)rebuildAcctMap();
    hint=newAlias[0]?"Alias updated":"Alias cleared";
    return;
  }
  if(!strcmp(verb,"ssh") || !strcmp(verb,"connect") || !strcmp(verb,"add") || !strcmp(verb,"new")){
    if(remote){hint="End current SSH first (:q)";Sound::play(Sound::Error);return;}
    if((!strcmp(verb,"ssh") || !strcmp(verb,"connect")) && *arg && !strchr(arg,'@') && !strchr(arg,' ')){
      int idx=Profiles::accountByAlias(arg);
      Profiles::Login t{};
      if(idx>=0 && Profiles::ssh.read(idx,t)){
        setFields(t);useSaved=true;connect();return;
      }
      hint="Alias not found. Use :ssh <alias|user@host>";Sound::play(Sound::Error);return;
    }
    bool kf=false;char a[25]{},u[49]{},h[97]{},p[6]{};
    if(!parseSshSpec(arg,kf,a,sizeof a,u,sizeof u,h,sizeof h,p,sizeof p)){
      hint="Usage: :ssh [-k] <alias|user@host[:port]>";Sound::play(Sound::Error);return;
    }
    host.set(h);port.set(p);user.set(u);alias.set(a);useKeyAuth=kf;
    if(!strcmp(verb,"add") || !strcmp(verb,"new")){
      focus=0;Sound::play(Sound::Confirm);go(Address);return;
    }
    int idx=Profiles::account(host.text,parsePort(port.text),user.text);
    useSaved=(idx>=0);
    connect();
    return;
  }
  if(!strcmp(verb,"del") || !strcmp(verb,"rm")){
    if(remote){hint="End SSH first (:q)";Sound::play(Sound::Error);return;}
    int idx=resolveAccountArg(arg);
    if(idx<0){hint="Not found. Use :del <1-16|alias|user@host>";Sound::play(Sound::Error);return;}
    row=idx;Sound::play(Sound::Confirm);go(Forget);return;
  }
  hint="Unknown command. Type :help";Sound::play(Sound::Error);
}
static bool handleScrollKey(Terminal *t,uint8_t k,uint8_t m,char c){
  bool enter=k==40 || k==88;
  scrollBarDirty=true;redraw=true;
  if(scrollSearching){
    if(k==41){scrollSearching=false;searchField.clear();Sound::play(Sound::Back);return true;}
    if(enter){
      scrollSearching=false;
      if(searchField.text[0]){
        if(t->search(searchField.text,true,true))Sound::play(Sound::Confirm);
        else Sound::play(Sound::Error);
      }else t->clearSearch();
      return true;
    }
    searchField.edit(k,m,c,32);
    return true;
  }
  if(k==41 || (isPlain(m) && k==20) || (k==77 && (m&0x22))){ // Esc, q, Shift+End
    t->exitScroll();scrollBarDirty=true;Sound::play(Sound::Back);return true;
  }
  if(k==81 || (isPlain(m) && k==13)){t->scrollBy(-1);return true;} // Down, j
  if(k==82 || (isPlain(m) && k==14)){t->scrollBy(1);return true;} // Up, k
  if((m&0x11) && k==24){t->scrollBy(9);return true;} // Ctrl+U
  if((m&0x11) && k==7){t->scrollBy(-9);return true;} // Ctrl+D
  if(k==75 || ((m&0x11) && k==5)){t->scrollBy(18);return true;} // PgUp, Ctrl+B
  if(k==78 || ((m&0x11) && k==9)){t->scrollBy(-18);return true;} // PgDn, Ctrl+F
  if(k==74 || (!(m&0x55) && c=='g')){t->scrollTop();return true;} // Home, g
  if(k==77 || (!(m&0x55) && c=='G')){t->scrollBottom();return true;} // End, G
  if(c=='/' && !(m&0x55)){scrollSearching=true;searchField.clear();return true;}
  if(!(m&0x55) && c=='n'){ // n
    if(!t->search(t->searchQuery(),true,false))Sound::play(Sound::Error);
    return true;
  }
  if(!(m&0x55) && c=='N'){ // N
    if(!t->search(t->searchQuery(),false,false))Sound::play(Sound::Error);
    return true;
  }
  return true;
}
static bool isTextInputPage(Page p){
  return p==Manual || p==WifiPass || p==Password || p==Address || p==PinUnlock || p==PinSetup;
}
static int currentAccountIdx(){
  if(page==Accounts)return (row>=0 && row<acctMapCount)?acctMap[row]:-1;
  return (row>=0 && row<Profiles::ssh.count)?row:-1;
}
static void chooseAccount(uint8_t k,uint8_t m,char c,bool enter){
  if(page==Accounts){
    if(moveRow(k,m,c,row,acctMapCount+1))return;
    if(c=='/' && !(m&0x55)){acctFiltering=true;Sound::play(Sound::Move);return;}
    if(c=='K' && !(m&0x55)){loadKeyView();Sound::play(Sound::Confirm);go(KeyInfo);return;} // Shift+K
    if((isPlain(m) && (k==17 || k==4)) || (enter && row==acctMapCount)){ // n, a
      host.clear();user.clear();alias.clear();port.set("22");useKeyAuth=false;focus=0;Sound::play(Sound::Confirm);go(Address);return;
    }
  }
  int realIdx=currentAccountIdx();
  Profiles::Login t{};
  if(realIdx<0 || !Profiles::ssh.read(realIdx,t))return;
  if(isDelKey(k,m)){row=realIdx;Sound::play(Sound::Confirm);go(Forget);return;}
  if(page==Accounts && (k==79 || (isPlain(m) && (k==12 || k==15)))){row=realIdx;Sound::play(Sound::Confirm);go(Details);return;} // Right, i, l
  if((isPlain(m) && k==8) || enter){
    setFields(t);focus=0;
    useSaved=enter;if(enter)connect();else{Sound::play(Sound::Confirm);go(Address);}
  }
}
bool key(uint8_t k,uint8_t m,char c){
  if(page==Splash)return true;
  if(page==StandbyPage){wakeFromStandby();return true;}
  touchActivity();
  if(page==TutorPage){
    redraw=true;
    auto res=Tutor::key(k,m,c);
    if(res!=Tutor::Stay)finishTutor(res);
    return true;
  }
  if(page==PinUnlock || page==PinResetConfirm){
    redraw=true;hint="";
    bool enter=k==40 || k==88;
    if(page==PinResetConfirm){
      if(isPlain(m) && k==28){
        if(Profiles::factoryReset()){
          pinFails=0;pinLockUntil=0;
          Sound::play(Sound::Confirm);
          notice("All saved data & PIN erased.",Home,false);
        }else{hint="Factory reset failed";Sound::play(Sound::Error);}
      }else if(k==41 || k==17 || isBackKey(k,m))back();
      return true;
    }
    if(pinLockUntil && int32_t(millis()-pinLockUntil)<0){
      Sound::play(Sound::Error);return true;
    }
    if(c=='F' && !(m&0x55)){secret.clear();Sound::play(Sound::Confirm);go(PinResetConfirm);return true;}
    if(enter){
      if(Profiles::verifyPin(secret.text)){
        secret.clear();pinFails=0;pinLockUntil=0;
        Sound::play(Sound::Confirm);
        if(unlockTarget==TutorPage)startTutor();
        else go(unlockTarget);
      }else{
        secret.clear();++pinFails;
        Sound::play(Sound::Error);
        if(pinFails>=3){
          static constexpr uint32_t backoffSec[]={5,15,30,60};
          int bi=pinFails-3;if(bi>3)bi=3;
          pinLockUntil=millis()+backoffSec[bi]*1000u;
          hint="Too many wrong PINs. Please wait.";
        }else hint="Wrong PIN. Try again.";
      }
      return true;
    }
    if((c>='0' && c<='9') || k==42 || k==76 || k==80 || k==79 || (m&0x11))
      secret.edit(k,m,(c>='0'&&c<='9')?c:0,6);
    else hint="Enter PIN to unlock (Shift+F to reset)";
    return true;
  }
  bool enter=k==40 || k==88,up=k==82,down=k==81;
  if(k==69 && !m){
    if(page==Cable || page==Shell || page==Home)openSettings();
    else back();
    return true;
  }
  if(page==Cable){
    if(localTerm && localTerm->inScrollMode())return handleScrollKey(localTerm,k,m,c);
    if(k==75 && isShiftOnly(m) && localTerm && !localTerm->inAltScreen() && localTerm->enterScroll(9)){
      scrollSearching=false;searchField.clear();scrollBarDirty=true;redraw=true;
      Sound::play(Sound::Move);return true;
    }
    return false;
  }
  if(page==Shell){
    if(remote && remote->inScrollMode())return handleScrollKey(remote,k,m,c);
    if(k==75 && isShiftOnly(m) && remote && !remote->inAltScreen() && remote->enterScroll(9)){
      scrollSearching=false;searchField.clear();scrollBarDirty=true;redraw=true;
      Sound::play(Sound::Move);return true;
    }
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
  if(cmdMode){
    if(k==41){cmdMode=false;cmdField.clear();cmdHistPos=-1;Sound::play(Sound::Back);return true;}
    if(k==42 && !cmdField.text[0]){cmdMode=false;cmdHistPos=-1;return true;}
    if(up && cmdHistCount){
      if(cmdHistPos+1<cmdHistCount)++cmdHistPos;
      cmdField.set(cmdHist[cmdHistPos]);return true;
    }
    if(down){
      if(cmdHistPos>0){--cmdHistPos;cmdField.set(cmdHist[cmdHistPos]);}
      else{cmdHistPos=-1;cmdField.clear();}
      return true;
    }
    if(enter){
      char cmd[65];strlcpy(cmd,cmdField.text,sizeof cmd);
      cmdMode=false;cmdField.clear();cmdHistPos=-1;
      execCommand(cmd);return true;
    }
    cmdField.edit(k,m,c,64);
    return true;
  }
  bool allowCtrlEdit=(k==4 || k==8 || k==11 || k==14 || k==24 || k==26);
  if(pc && (m&0x11) && !allowCtrlEdit && page!=Help)return true;
  if(k==41){back();return true;}
  // Global Vi command-line mode (:) and help (?) on non-text pages.
  if(!isTextInputPage(page) && page!=Connecting && page!=Login && page!=Closing &&
     page!=Scan && page!=Joining){
    if(c==':' && !(m&0x55)){cmdMode=true;cmdField.clear();cmdHistPos=-1;return true;}
    if(c=='?' && !(m&0x55)){openHelp();return true;}
  }
  switch(page){
    case Home:
      if(moveRow(k,m,c,selected,2))break;
      if(c=='1' || c=='2'){selected=c-'1';launch();}
      else if(enter || (isPlain(m) && k==15) || k==79)launch();
      break;
    case Settings:
      if(moveRow(k,m,c,option,8))break;
      if(isBackKey(k,m)){back();break;}
      if(c>='1' && c<='8'){option=c-'1';options();}
      else if(enter || (isPlain(m) && k==15) || k==79)options();
      else if(remote && isPlain(m) && k==7){Sound::play(Sound::Confirm);stop();}
      else if(remote && c=='K' && !(m&0x55))installDeviceKey(); // Shift+K: install device SSH key
      else if((resume==Cable || resume==Shell) && c=='[' && !(m&0x55))enterScrollOn(resume);
      break;
    case PowerSettings:{
      static constexpr uint8_t timeouts[]={0,3,5,10,15};
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,powerOpt,3))break;
      if(enter || k==79 || k==80 || k==44 || (isPlain(m) && k==15)){
        if(powerOpt==0){
          int idx=0;for(int i=0;i<5;i++)if(timeouts[i]==idleMin)idx=i;
          int delta=(k==80)?4:1;
          idleMin=timeouts[(idx+delta)%5];
          Profiles::saveIdleMinutes(idleMin);
          Sound::play(Sound::Confirm);
        }else if(powerOpt==1){
          stbStyle=(stbStyle==0)?1:0;
          Profiles::saveStandbyStyle(stbStyle);
          Sound::play(Sound::Confirm);
        }else{
          Sound::play(Sound::Confirm);
          enterStandby(resume);
        }
      }
      break;
    }
    case PinSetup:{
      if(enter){
        if(pinSetupStep==0){
          if(!Profiles::verifyPin(secret.text)){
            secret.clear();hint="Current PIN incorrect";Sound::play(Sound::Error);break;
          }
          secret.clear();pinSetupStep=1;Sound::play(Sound::Confirm);break;
        }
        if(pinSetupStep==1){
          size_t len=strlen(secret.text);
          if(len==0){
            if(Profiles::clearPin()){
              Sound::play(Sound::Confirm);notice("PIN lock disabled.",Settings,false);
            }else{hint="Could not clear PIN";Sound::play(Sound::Error);}
            break;
          }
          if(len<4 || len>6){hint="PIN must be 4 to 6 digits (or empty=off)";Sound::play(Sound::Error);break;}
          strlcpy(pinDraft,secret.text,sizeof pinDraft);
          secret.clear();pinSetupStep=2;Sound::play(Sound::Confirm);break;
        }
        if(pinSetupStep==2){
          if(strcmp(secret.text,pinDraft)){
            secret.clear();Profiles::wipe(pinDraft,sizeof pinDraft);
            pinSetupStep=1;hint="PINs did not match. Try again.";Sound::play(Sound::Error);break;
          }
          bool ok=Profiles::savePin(pinDraft);
          secret.clear();Profiles::wipe(pinDraft,sizeof pinDraft);
          if(ok){Sound::play(Sound::Confirm);notice("PIN lock enabled.",Settings,false);}
          else{hint="Could not save PIN";Sound::play(Sound::Error);}
          break;
        }
      }
      if((c>='0' && c<='9') || k==42 || k==76 || k==80 || k==79 || (m&0x11))
        secret.edit(k,m,(c>='0'&&c<='9')?c:0,6);
      break;
    }
    case Info:
      if(isBackKey(k,m))back();
      break;
    case Bluetooth:
      if(isBackKey(k,m)){back();break;}
      if(isPlain(m) && k==21 && !remote && !pc && keyboardReady()){Sound::play(Sound::Confirm);go(Reconnect);}
      else if(isPlain(m) && k==9 && !remote){Sound::play(Sound::Confirm);go(ForgetBt);}
      break;
    case Reconnect:
      if(isPlain(m) && k==28){
        bool accepted=keyboardReconnect();go(Bluetooth);
        if(!accepted){hint="Reconnect unavailable";Sound::play(Sound::Error);}
        else Sound::play(Sound::Confirm);
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case ForgetBt:
      if(isPlain(m) && k==28){
        bool accepted=keyboardForget();go(Bluetooth);
        if(!accepted){hint="Forget unavailable";Sound::play(Sound::Error);}
        else Sound::play(Sound::Confirm);
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case Wireless:
      if(isBackKey(k,m)){back();break;}
      if(remote){hint="End the SSH session before Wi-Fi changes";Sound::play(Sound::Error);break;}
      if(isPlain(m) && k==7){Net::off();Sound::play(Sound::Confirm);break;}
      if((isPlain(m) && (k==22 || k==15)) || enter || k==79){Sound::play(Sound::Confirm);scan();}
      else if(isPlain(m) && k==16){row=0;Sound::play(Sound::Confirm);go(SavedWifi);}
      else if(isPlain(m) && k==4){Net::idle();Sound::play(Sound::Confirm);}
      break;
    case SavedWifi:{
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,row,Profiles::wifi.count))break;
      Profiles::Wifi w{};
      if(!Profiles::wifi.count || !Profiles::wifi.read(row,w))break;
      if(isDelKey(k,m)){Sound::play(Sound::Confirm);go(ForgetWifi);}
      else if(enter || (isPlain(m) && k==15) || k==79){
        strlcpy(ssid,w.name,sizeof ssid);
        Net::join(w.name,w.password,true);Sound::play(Sound::Confirm);go(Joining);
      }
      break;
    }
    case ForgetWifi:
      if(isPlain(m) && k==28){
        Profiles::Wifi w{};
        if(Profiles::wifi.read(row,w) && Profiles::wifi.erase(row)){
          if(!strcmp(w.name,Net::ssid)){Net::off();Net::idle();}
          Net::next=0;row=0;Sound::play(Sound::Confirm);go(SavedWifi);
        }else{hint="Could not delete network";Sound::play(Sound::Error);}
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case Networks:
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,focus,nets+1))break;
      if(isPlain(m) && k==21){Sound::play(Sound::Confirm);scan();break;} // r
      if((isPlain(m) && k==16) || ((enter || (isPlain(m) && k==15) || k==79) && focus==nets)){
        WiFi.scanDelete();Sound::play(Sound::Confirm);go(Manual);break;
      }
      if(enter || (isPlain(m) && k==15) || k==79){
        auto mode=WiFi.encryptionType(focus);
        protectedAP=mode!=WIFI_AUTH_OPEN;
        if(protectedAP && mode!=WIFI_AUTH_WPA2_PSK && mode!=WIFI_AUTH_WPA_WPA2_PSK &&
           mode!=WIFI_AUTH_WPA3_PSK && mode!=WIFI_AUTH_WPA2_WPA3_PSK){
          hint="Use WPA2/WPA3 Personal or open Wi-Fi";Sound::play(Sound::Error);break;
        }
        strlcpy(ssid,WiFi.SSID(focus).c_str(),sizeof ssid);
        WiFi.scanDelete();
        Sound::play(Sound::Confirm);
        go(ssid[0]?WifiPass:Manual);
      }
      break;
    case Manual:
      if(enter && secret.text[0]){
        strlcpy(ssid,secret.text,sizeof ssid);
        protectedAP=true;Sound::play(Sound::Confirm);go(WifiPass);
      }else secret.edit(k,m,c,32);
      break;
    case WifiPass:
      if(enter){
        if(protectedAP && strlen(secret.text)<8){hint="Use 8 to 63 characters";Sound::play(Sound::Error);break;}
        Net::join(ssid,protectedAP?secret.text:"",true);Sound::play(Sound::Confirm);go(Joining);
      }else if(protectedAP)secret.edit(k,m,c,63);
      break;
    case Network:
      if(enter){Sound::play(Sound::Confirm);go(Home);}
      else if(isBackKey(k,m))back();
      break;
    case Accounts:
      if(acctFiltering){
        if(k==41){acctFiltering=false;searchField.clear();rebuildAcctMap();Sound::play(Sound::Back);break;}
        if(enter){acctFiltering=false;Sound::play(Sound::Confirm);break;}
        searchField.edit(k,m,c,24);
        rebuildAcctMap();
        break;
      }
      if(isBackKey(k,m)){
        if(searchField.text[0]){searchField.clear();rebuildAcctMap();Sound::play(Sound::Back);break;}
        back();break;
      }
      chooseAccount(k,m,c,enter);break;
    case Details:
      if(isBackKey(k,m)){back();break;}
      if(isDelKey(k,m)){Sound::play(Sound::Confirm);go(Forget);}
      else if(enter || (isPlain(m) && k==8))chooseAccount(k,m,c,enter);
      break;
    case Forget:
      if(isPlain(m) && k==28){
        if(Profiles::ssh.erase(row)){host.clear();user.clear();port.set("22");Sound::play(Sound::Confirm);openAccounts();}
        else{hint="Could not delete account";Sound::play(Sound::Error);}
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case KeyInfo:
      if(isBackKey(k,m)){back();break;}
      if(k==10 && !(m&0x55)){ // g/G: generate or confirm regenerate
        if(!keyLoaded){
          if(createDeviceKey())Sound::play(Sound::Confirm);
          else{hint="Could not generate SSH key";Sound::play(Sound::Error);}
        }else{Sound::play(Sound::Confirm);go(RegenKey);}
      }else if(isDelKey(k,m) && keyLoaded){Sound::play(Sound::Confirm);go(ForgetKey);}
      break;
    case RegenKey:
      if(isPlain(m) && k==28){
        if(createDeviceKey()){Sound::play(Sound::Confirm);go(KeyInfo);}
        else{go(KeyInfo);hint="Could not save new SSH key";Sound::play(Sound::Error);}
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case ForgetKey:
      if(isPlain(m) && k==28){
        if(Profiles::eraseKey()){loadKeyView();Sound::play(Sound::Confirm);go(KeyInfo);}
        else{go(KeyInfo);hint="Could not delete SSH key";Sound::play(Sound::Error);}
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case Address:{
      Field *fields[]={&host,&port,&user,&alias};
      if(k==43 || up || down){focus=(focus+((up || (k==43 && (m&0x22)))?4:1))%5;Sound::play(Sound::Move);}
      else if(focus==4 && (k==79 || k==80 || k==44 || (isPlain(m) && (k==11 || k==15)))){useKeyAuth=!useKeyAuth;Sound::play(Sound::Move);}
      else if(enter){if(focus<2){focus++;Sound::play(Sound::Move);}else {useSaved=false;connect();}}
      else if(focus<4)fields[focus]->edit(k,m,c,focus==0?96:focus==1?5:focus==2?48:24);
      break;
    }
    case Verify:
      if(isPlain(m) && k==28){
        Sound::play(Sound::Confirm);
        if(useKeyAuth)submitKeyAuth();
        else go(Password);
      }else if(k==17 || isBackKey(k,m))back(); // explicit Y only; Enter must not accept
      break;
    case Password:
      if(enter && secret.text[0]){
        strlcpy(pendingLogin.password,secret.text,sizeof pendingLogin.password);
        Remote::authenticate(secret.text);Sound::play(Sound::Confirm);go(Login);
      }else secret.edit(k,m,c);
      break;
    case Leave:
      if(isPlain(m) && k==7){Sound::play(Sound::Confirm);stop();}
      else if(isPlain(m) && k==15){wifiLatency(!fastWifi);Sound::play(Sound::Confirm);} // l/L
      else if(isPlain(m) && k==5){ // b: compare keyboard connection intervals
        shareRadio=!shareRadio;
        keyboardShareRadio(shareRadio);resetTiming();Sound::play(Sound::Confirm);
      }
      else if(enter || (isPlain(m) && k==20)){Sound::play(Sound::Back);go(Shell);}
      break;
    case Disconnected:
      if(enter || (isPlain(m) && k==21)){useSaved=true;connect();} // r or Enter reconnect
      else if(isBackKey(k,m))back();
      break;
    case Help:{
      constexpr int maxHelpScroll=14;
      if(isBackKey(k,m) || enter){back();break;}
      if(isPlain(m) && k==23 && !remote){startTutor();break;} // t -> launch Vi tutor
      if(down || (isPlain(m) && k==13)){if(helpScroll<maxHelpScroll){++helpScroll;Sound::play(Sound::Move);}}
      else if(up || (isPlain(m) && k==14)){if(helpScroll>0){--helpScroll;Sound::play(Sound::Move);}}
      else if((m&0x11) && k==7){helpScroll=helpScroll+6<maxHelpScroll?helpScroll+6:maxHelpScroll;Sound::play(Sound::Move);}
      else if((m&0x11) && k==24){helpScroll=helpScroll>6?helpScroll-6:0;Sound::play(Sound::Move);}
      else if(k==74 || (!(m&0x55) && c=='g')){helpScroll=0;Sound::play(Sound::Move);}
      else if(k==77 || (!(m&0x55) && c=='G')){helpScroll=maxHelpScroll;Sound::play(Sound::Move);}
      break;
    }
    case Notice:if(enter || isBackKey(k,m))back();break;
    default:break;
  }
  return true;
}

static void pump(){
  char bytes[256];
  if(keyCmdOff<keyCmdLen){
    size_t room=Remote::writable();
    if(room){
      size_t rem=keyCmdLen-keyCmdOff;
      size_t n=rem<room?rem:room;
      keyCmdOff+=Remote::send(keyCmd+keyCmdOff,n);
      if(keyCmdOff>=keyCmdLen)keyCmdOff=keyCmdLen=0;
    }
  }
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
    if(page==Shell){redraw=true;touchActivity();}
  }
}
void keyboardLost(){
  if(Remote::phase()!=Remote::Idle && page!=Closing)stop();
  else if(page==WifiPass || page==Manual || page==Reconnect || page==ForgetBt || page==Forget ||
          page==ForgetWifi || page==RegenKey || page==ForgetKey)back(false);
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
  strlcpy(pendingLogin.alias,alias.text,sizeof pendingLogin.alias);
  pendingLogin.port=number;
  int i=Profiles::account(host.text,number,user.text);
  canSave=Profiles::ready && !Profiles::damaged && (i>=0 || Profiles::ssh.count<Profiles::ssh.capacity);
  if(page==Connecting && useSaved && i>=0){
    if(!Profiles::ssh.read(i,known) || strcmp(known.finger,finger)){
      keyChanged=true;stop();return;
    }
    if(known.usesKey()){submitKeyAuth();return;}
    strlcpy(pendingLogin.password,known.password,sizeof pendingLogin.password);
    Remote::authenticate(known.password);go(Login);
  }else if(pinned<0)go(Verify);
  else if(useKeyAuth)submitKeyAuth();
  else go(Password);
}
static void online(){
  if(ESP.getFreePsram()<256*1024){stop();return;}
  remote=new(std::nothrow) Terminal;
  if(!remote){stop();return;}
  remote->begin(allocator);
  int i=Profiles::account(host.text,pendingLogin.port,user.text);
  Profiles::Login old{};
  saveFailed=!(i==0 && Profiles::ssh.read(0,old) && !strcmp(old.password,pendingLogin.password) &&
               !strcmp(old.alias,pendingLogin.alias)) &&
             !Profiles::ssh.put(i,pendingLogin);
  Profiles::wipe(&pendingLogin,sizeof pendingLogin);
  shareRadio=true;keyboardShareRadio(true);
  userStopped=false;wasOnline=true;
  go(Shell);
}
void poll(){
  if(page==Splash){
    if(!splashShown || millis()-since<3000)return;
    touchActivity();
    Page first=Profiles::tutorSeen()?Home:TutorPage;
    if(Profiles::hasPin())startPinLock(first);
    else if(first==TutorPage)startTutor();
    else go(Home);
  }
  if(page==PinUnlock && pinLockUntil){
    if(int32_t(millis()-pinLockUntil)>=0){pinLockUntil=0;redraw=true;}
    else if(millis()-lastStats>=1000)redraw=true;
  }
  if((page==Leave || page==Info || page==Bluetooth || page==Wireless) &&
     millis()-lastStats>=3000)redraw=true;
  if(idleMin && page!=Splash && page!=StandbyPage && page!=PinUnlock && page!=PinSetup &&
     page!=PinResetConfirm && page!=Connecting && page!=Login && page!=Closing &&
     page!=Scan && page!=Joining){
    if(millis()-lastActivity>=uint32_t(idleMin)*60000u)enterStandby(page);
  }
  bool allowAuto=Remote::phase()==Remote::Idle && page!=Networks && page!=Manual &&
                 page!=WifiPass && page!=Scan;
  auto event=Net::poll(allowAuto);
  Clock::poll(Net::online());
  if(Clock::consumeChanged()){
    clockChanged=true;
    if(page!=Splash && view()==Local)redraw=true;
  }
  Battery::poll();
  if(Battery::consumeChanged()){
    batteryChanged=true;
    if(page!=Splash && view()==Local)redraw=true;
  }
  if(Battery::consumeLowAlert())Sound::play(Sound::Error);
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
    keyCmdOff=keyCmdLen=0;
    if(shareRadio)keyboardShareRadio(false);
    shareRadio=false;wifiLatency(false);
    Profiles::wipe(&pendingLogin,sizeof pendingLogin);
    delete remote;remote=nullptr;
    const char *status=Remote::finish();
    row=0;resume=Home;
    if(wasOnline && !userStopped && !keyChanged){
      message=status;Sound::play(Sound::Error);go(Disconnected);
    }else{
      notice(keyChanged?"Host key changed. Connection blocked.":status,Accounts);
    }
    wasOnline=false;userStopped=false;keyChanged=false;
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
  snprintf(b,sizeof b,"%.22s   %s",keyboardName(),keyboardStatus());label(g,135,b);
  unsigned us=keyboardIntervalUs();
  snprintf(b,sizeof b,"BLE interval %u.%02u ms   SSH %s",us/1000,us%1000/10,remote?"active":"idle");
  label(g,154,b);
  snprintf(b,sizeof b,"Heap KiB  free %u  low %u  largest %u",unsigned(ESP.getFreeHeap()/1024),
           unsigned(ESP.getMinFreeHeap()/1024),unsigned(ESP.getMaxAllocHeap()/1024));label(g,178,b);
  snprintf(b,sizeof b,"PSRAM free %u / %u KiB",unsigned(ESP.getFreePsram()/1024),
           unsigned(ESP.getPsramSize()/1024));label(g,198,b);
  static const unsigned appKiB=ESP.getSketchSize()/1024;
  if(Battery::available()){
    unsigned mv=Battery::voltageMv();
    snprintf(b,sizeof b,"App %uK  Bat %u.%02uV %d%%  Up %us",appKiB,
             mv/1000,(mv%1000)/10,Battery::percent(),unsigned(millis()/1000));
  }else{
    snprintf(b,sizeof b,"Application %u KiB    Uptime %u s",appKiB,
             unsigned(millis()/1000));
  }
  label(g,218,b);
  snprintf(b,sizeof b,"Saved   Wi-Fi %d/6   SSH %d/%d   %s",Profiles::wifi.count,Profiles::ssh.count,
           Profiles::ssh.capacity,Profiles::ready && !Profiles::damaged?"":"NVS error");label(g,238,b);
}
void draw(U8G2 *g){
  char buf[80];
  g->clearBuffer();g->setDrawColor(1);
  if(page==Splash){splash(g);return;}
  if(page==StandbyPage){
    Standby::draw(g,stbStyle,Profiles::hasPin(),remote!=nullptr,wifiStatus(),inputStatus(),version);
    return;
  }
  if(page==TutorPage){
    Tutor::draw(g,inputStatus(),wifiStatus());
    return;
  }
  lastStats=millis();
  g->drawBox(0,0,400,26);g->setDrawColor(0);
  g->setFont(u8g2_font_8x13B_tf);g->drawStr(12,18,"CyberTerm");g->drawStr(112,18,version);
  const char *title=page==Home?"TERMINAL":page==Info?"SYSTEM INFO":
    page==Settings?"SETTINGS":page==PowerSettings?"POWER":
    page==PinUnlock || page==PinSetup || page==PinResetConfirm?"SECURITY":
    page==Bluetooth || page==Reconnect || page==ForgetBt?"BLUETOOTH":
    page>=Wireless && page<=ForgetWifi?"WI-FI":page==Notice?"STATUS":
    page==Help?"VI HELP":page==Disconnected?"OFFLINE":
    page>=KeyInfo && page<=ForgetKey?"SSH KEY":"SSH";
  const char *clk=Clock::text();
  int rightX=388-g->getStrWidth(clk);
  g->drawStr(rightX,18,clk);
  const char *bat=Battery::text();
  if(*bat){
    int bw=g->getStrWidth(bat);
    rightX-=bw+8;
    if(Battery::isLow()){
      g->setDrawColor(0);g->drawBox(rightX-2,5,bw+4,16);
      g->setDrawColor(1);g->drawStr(rightX,18,bat);
      g->setDrawColor(0);
    }else g->drawStr(rightX,18,bat);
  }
  g->drawStr(rightX-10-g->getStrWidth(title),18,title);
  g->setDrawColor(1);
  const char *help="h/q/Esc Back   : Cmd   ? Help";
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
      help="j/k Move  l/Enter Open  : Cmd  ? Help";break;
    case Settings:{
      label(g,44,remote?"1   SSH diagnostics":"1   Terminal home",option==0);
      label(g,66,"2   Wi-Fi",option==1);
      label(g,88,"3   Bluetooth keyboard",option==2);
      label(g,110,"4   System information",option==3);
      label(g,132,Sound::isEnabled()?"5   Sound: On":"5   Sound: Off",option==4);
      if(idleMin)snprintf(buf,sizeof buf,"6   Power: %um / %s",idleMin,stbStyle?"Blank":"Clock");
      else snprintf(buf,sizeof buf,"6   Power: Off / %s",stbStyle?"Blank":"Clock");
      label(g,154,buf,option==5);
      label(g,176,Profiles::hasPin()?"7   PIN lock: Enabled":"7   PIN lock: Off",option==6);
      label(g,198,"8   Interactive Vi tutor (:tutor)",option==7);
      if(resume==Cable || resume==Shell)label(g,222,"[   Scrollback (1000 lines, Vim)");
      if(remote){
        label(g,242,"K Install key  D Disconnect");
        if(saveFailed)hint="Account not saved. Check storage.";
      }
      help="j/k 1-8  [ Scroll  : Cmd  q/F12 Back";break;
    }
    case PowerSettings:{
      label(g,48,"Standby & power saving");
      if(idleMin)snprintf(buf,sizeof buf,"Idle timeout:   %u min   < Left/Right >",idleMin);
      else snprintf(buf,sizeof buf,"Idle timeout:   Off     < Left/Right >");
      label(g,84,buf,powerOpt==0);
      snprintf(buf,sizeof buf,"Standby style:  %s  < Left/Right >",stbStyle?"Blank screen":"Desk Clock  ");
      label(g,114,buf,powerOpt==1);
      label(g,144,"> Enter standby now (:clock)",powerOpt==2);
      label(g,188,"Standby uses idle WFI + Wi-Fi modem sleep.");
      label(g,210,"Any key or KEY button wakes immediately.");
      help="j/k Move   Enter/Left/Right Change   q Back";break;
    }
    case PinUnlock:{
      label(g,52,"Device locked",true);
      if(pinLockUntil && int32_t(millis()-pinLockUntil)<0){
        unsigned rem=unsigned(pinLockUntil-millis()+999)/1000;
        snprintf(buf,sizeof buf,"Locked out. Try again in %u s ...",rem);
        label(g,108,buf);
      }else{
        field(g,90,"Enter 4-6 digit PIN",secret,true,true);
      }
      label(g,188,"Forgot PIN? Press Shift+F to factory reset.");
      if(!pc)label(g,212,"No BLE keyboard? Hold KEY 1s for PC keys.");
      help="Enter Unlock   Ctrl+U Clear   Shift+F Reset";break;
    }
    case PinResetConfirm:
      label(g,68,"ERASE ALL SAVED DATA & PIN?",true);
      label(g,108,"This deletes all SSH accounts, Wi-Fi");
      label(g,130,"passwords, device Ed25519 key and PIN.");
      label(g,166,"There is no way to recover a lost PIN.");
      help="Y Erase everything    N / Esc Cancel";break;
    case PinSetup:{
      const char *prompt=pinSetupStep==0?"Enter current PIN":
                         pinSetupStep==1?"New PIN (4-6 digits, empty = disable)":
                         "Confirm new PIN";
      label(g,48,Profiles::hasPin()?"PIN lock is currently ON":"PIN lock is currently OFF");
      field(g,84,prompt,secret,true,true);
      label(g,176,"Locks on boot, standby wake, and :lock.");
      help="Enter Next   Ctrl+U Clear   Esc Cancel";break;
    }
    case Info:information(g);break;
    case Bluetooth:{
      label(g,58,keyboardName());label(g,90,keyboardStatus(),true);
      unsigned us=keyboardIntervalUs();
      snprintf(buf,sizeof buf,"Connection interval  %u.%02u ms",us/1000,us%1000/10);
      label(g,124,buf);label(g,154,"Generic BLE HID keyboard auto-pair");
      if(remote)label(g,190,"End SSH before changing the keyboard.");
      else{
        label(g,186,pc?"PC keyboard active. BLE input paused.":"R   Reconnect keyboard");
        label(g,214,"F   Forget & pair new keyboard");
      }
      break;
    }
    case Reconnect:
      label(g,90,"Reconnect keyboard and keep pairing?");
      label(g,128,"Input stops until the keyboard reconnects.");
      help="Y Reconnect    N Cancel";break;
    case ForgetBt:
      label(g,90,"Forget saved keyboard and pair a new one?");
      label(g,128,"Put your BLE keyboard into pairing mode.");
      help="Y Forget    N Cancel";break;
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
      if(acctFiltering || searchField.text[0])
        snprintf(buf,sizeof buf,"SSH (%d/%d)  /%s%s",acctMapCount,Profiles::ssh.count,searchField.text,acctFiltering?"_":"");
      else
        snprintf(buf,sizeof buf,"SSH accounts (%d/%d)   most recent first",Profiles::ssh.count,Profiles::ssh.capacity);
      label(g,46,buf);
      constexpr int vis=6;
      int total=acctMapCount+1;
      int first=0;
      if(row>=vis)first=row-vis+1;
      if(first+vis>total)first=total>vis?total-vis:0;
      for(int vi=0;vi<vis && first+vi<total;vi++){
        int i=first+vi;
        int y=72+vi*25;
        if(i==acctMapCount){label(g,y,"+ New connection",i==row);continue;}
        Profiles::Login t{};
        if(!Profiles::ssh.read(acctMap[i],t))continue;
        if(t.alias[0])snprintf(buf,sizeof buf,"%-10.10s %.10s@%.20s",t.alias,t.user,t.host);
        else snprintf(buf,sizeof buf,"%.13s@%.24s:%u",t.user,t.host,t.port);
        label(g,y,buf,i==row);
      }
      if(!Net::online())label(g,230,"Offline. Esc to home, then F12 > Wi-Fi.");
      help=acctFiltering?"Type filter   Enter Apply   Esc Clear":"j/k /Filter l:Info a:New K:Key x:Del";break;
    }
    case Details:case Forget:{
      Profiles::Login t{};
      if(!Profiles::ssh.read(row,t))break;
      label(g,45,page==Forget?"Delete this saved login?":"Saved login",true);
      int y=68;
      if(t.alias[0]){snprintf(buf,sizeof buf,"Alias: %s   (:ssh %s)",t.alias,t.alias);label(g,y,buf);y+=20;}
      for(unsigned i=0;i<strlen(t.host);i+=44){
        snprintf(buf,sizeof buf,"%.44s",t.host+i);label(g,y,buf);y+=16;
      }
      snprintf(buf,sizeof buf,t.usesKey()?"Port %u    Auth SSH Key (Ed25519)":"Port %u    Password ********",t.port);
      label(g,y+6,buf);
      snprintf(buf,sizeof buf,"User %.40s",t.user);label(g,y+26,buf);
      label(g,192,"Host key / SHA256");label(g,212,t.finger+7);
      help=page==Forget?"Y Delete   N Cancel":"Enter Connect   E Edit   Del Delete   Esc";
      break;
    }
    case KeyInfo:{
      if(!keyLoaded){
        label(g,70,"No device SSH key yet.",true);
        label(g,106,"Generate an Ed25519 key pair on this device.");
        label(g,132,"Private key stays encrypted in local NVS.");
        label(g,176,"G   Generate Ed25519 key");
        help="G Generate    Esc Back";break;
      }
      int qrSize=keyQr?keyQr->size:0;
      int scale=qrSize>41?3:4;
      int qrPx=qrSize*scale;
      int ox=16,oy=40+(176-qrPx)/2;
      if(qrSize){
        g->drawFrame(ox-4,oy-4,qrPx+8,qrPx+8);
        for(int y=0;y<qrSize;y++)for(int x=0;x<qrSize;x++){
          if(keyQr->get(x,y))g->drawBox(ox+x*scale,oy+y*scale,scale,scale);
        }
      }
      int rx=ox+qrPx+16;
      g->setFont(u8g2_font_8x13B_tf);g->drawStr(rx,58,"Ed25519 key");
      g->setFont(u8g2_font_6x10_tf);
      g->drawStr(rx,78,"Scan QR to copy pubkey");
      g->drawStr(rx,92,"into ~/.ssh/authorized_keys");
      g->drawStr(rx,114,"Fingerprint SHA256:");
      snprintf(buf,sizeof buf,"%.22s",keyFinger+7);g->drawStr(rx,128,buf);
      g->drawStr(rx,142,keyFinger+29);
      g->setFont(u8g2_font_8x13_tf);
      g->drawStr(rx,178,"G   Regenerate");
      g->drawStr(rx,202,"Del Delete key");
      help="G Regenerate   Del Delete   Esc Back";break;
    }
    case RegenKey:
      label(g,86,"Replace existing Ed25519 SSH key?",true);
      label(g,124,"Servers using the old public key will");
      label(g,146,"require updating authorized_keys.");
      help="Y Replace    N Cancel";break;
    case ForgetKey:
      label(g,86,"Delete device Ed25519 SSH key?",true);
      label(g,124,"Key-based accounts will fail until a");
      label(g,146,"new key is generated and installed.");
      help="Y Delete    N Cancel";break;
    case Address:{
      field(g,40,"Server  /  hostname or IPv4",host,focus==0);
      // Compact side-by-side Port + Optional Alias
      char pLine[45],aLine[45];
      unsigned pCol=port.window(pLine,false),aCol=alias.window(aLine,false);
      g->setFont(u8g2_font_8x13_tf);
      g->drawStr(16,87,"Port");
      g->drawFrame(12,92,92,24);if(focus==1)g->drawFrame(13,93,90,22);
      g->drawStr(20,108,pLine);if(focus==1)g->drawBox(20+8*pCol,110,8,2);
      g->drawStr(120,87,"Alias (optional, e.g. x5)");
      g->drawFrame(116,92,272,24);if(focus==3)g->drawFrame(117,93,270,22);
      g->drawStr(124,108,aLine);if(focus==3)g->drawBox(124+8*aCol,110,8,2);
      field(g,136,"Username",user,focus==2);
      label(g,206,useKeyAuth?"Auth: SSH Key (Ed25519)    < Left/Right >":
            "Auth: Password             < Left/Right >",focus==4);
      help="Tab Move   Left/Right Auth   Enter Go   Esc";break;
    }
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
    case Disconnected:
      label(g,58,"SSH connection lost",true);
      snprintf(buf,sizeof buf,"%.18s @ %.20s:%u",user.text,host.text,parsePort(port.text));
      label(g,96,buf);
      label(g,128,message);
      label(g,176,"R / Enter   Reconnect (verify host key)");
      label(g,202,"Q / Esc     Return to SSH accounts");
      help="r/Enter Reconnect   q/Esc Accounts";break;
    case Help:{
      static const char *const lines[]={
        "NORMAL MODE (All local menus)",
        "  j / k         Move down / up",
        "  g / G         Jump to top / bottom",
        "  l / Enter     Open / confirm / details",
        "  h / q / Esc   Back / cancel",
        "  x / d / Del   Delete item (with confirm)",
        "  /             Filter SSH accounts",
        "  K (Shift+K)   SSH device key / deploy",
        "COMMAND MODE (Press : anywhere, F12>: in TTY)",
        "  :ssh <alias|user@host[:port]>  Connect",
        "  :add [-k] [-a alias] user@host Prefill",
        "  :alias <id|alias> [new]        Set alias",
        "  :del <1-16|alias|user@host>    Delete",
        "  :clock / :sleep  :lock  :pin   Power/PIN",
        "  :tutor / :vimtutor             Vi Tutor",
        "  :wifi [scan|saved|on|off]      Wi-Fi ops",
        "  :bt [reconnect|forget]         Bluetooth",
        "  :key :tty :home :ls :info :sound :q",
        "SCROLLBACK MODE (Shift+PgUp or F12 > [)",
        "  j/k  ^U/^D  ^B/^F  g/G  Scroll history",
        "  /text  n / N            Search & next",
        "  q / Esc / Shift+End     Return live",
        "TEXT INPUT: ^A ^E ^W ^K ^H ^U",
      };
      constexpr int totalLines=int(sizeof(lines)/sizeof(lines[0]));
      constexpr int visible=9;
      for(int i=0;i<visible && helpScroll+i<totalLines;i++){
        const char *ln=lines[helpScroll+i];
        bool hdr=(ln[0]!=' ');
        label(g,46+i*22,ln,hdr);
      }
      help="j/k ^U/^D g/G Scroll   t Tutor   q Close";break;
    }
    case Notice:label(g,103,message);help="Enter / Esc   Back";break;
    default:break;
  }
  if(*hint && !cmdMode)label(g,248,hint);
  if(cmdMode){
    char cline[45];
    unsigned col=cmdField.window(cline,false);
    g->drawBox(0,256,400,32);g->setDrawColor(0);
    g->setFont(u8g2_font_8x13B_tf);
    g->drawStr(10,277,":");
    g->setFont(u8g2_font_8x13_tf);
    g->drawStr(18,277,cline);
    g->drawBox(18+8*col,279,8,2);
    g->setDrawColor(1);
  }else{
    g->drawHLine(10,256,380);label(g,277,help);
  }
  g->drawBox(0,288,400,12);g->setDrawColor(0);
  g->setFont(u8g2_font_6x10_tf);g->drawStr(6,298,inputStatus());g->drawStr(284,298,wifiStatus());g->setDrawColor(1);
  g->sendBuffer();
}
}
