#include "LauncherState.h"
#include "src/modules/Accounts.h"
#include "src/services/Operation.h"

#include "src/services/Session.h"
#include "src/services/Wireless.h"

namespace Launcher {
using CT::Status;
using CT::Result;
using LocalOp=CT::Local;
static CT::Wireless wireless;
static CT::Operation scriptOp;
static Vi::Prefix prefix;
static int wifiOpt,btOpt,diagOpt;
static Page introReturn=Home,addressReturn=Accounts,deleteReturn=Accounts;
static int previousRow;
struct Search {
  char text[33]{};
  bool reverse=false;
};
static Search accountSearch,wifiSearch,dirSearch,backupSearch,helpSearch,fileSearch;
static bool reverseDraft;
static size_t sdDeleteSize;
static int helpMatch=-1;
static const char *const wifiActions[]={"Scan and join","Saved networks","Resume auto-connect","Turn off until reboot"};
static const char *const btActions[]={"Reconnect keyboard","Forget and pair new keyboard"};
static const char *const diagActions[]={"Change Wi-Fi latency","Change BLE interval","Disconnect session"};

static int onlineCount(){
  int n=0;
  for(int i=0;i<Remote::MaxSessions;++i)
    if(sshSlots[i].sess.isLive() && sshSlots[i].term)++n;
  return n;
}
static bool anySshActive(){
  for(int i=0;i<Remote::MaxSessions;++i)
    if(!sshSlots[i].sess.isIdle())return true;
  return false;
}
static void syncFgRemote(){
  remote=(fgSlot>=0 && fgSlot<Remote::MaxSessions && sshSlots[fgSlot].sess.isLive())
         ?sshSlots[fgSlot].term:nullptr;
}
static int findNextLiveSlot(int from,int dir){
  for(int step=1;step<=Remote::MaxSessions;++step){
    int idx=(from+dir*step+Remote::MaxSessions*4)%Remote::MaxSessions;
    if(sshSlots[idx].sess.isLive() && sshSlots[idx].term)return idx;
  }
  return -1;
}
const char *sshBarLabel(){
  static char lbl[20];
  int total=onlineCount();
  if(total>1 && fgSlot>=0){
    snprintf(lbl,sizeof lbl,"SSH%d/%d 50x18",fgSlot+1,total);
    return lbl;
  }
  return "SSH 50x18 F12";
}
Result operationResult(uint32_t id){
  if(id){
    if(scriptOp.serial==id){
      if(scriptSshOp)return operationResult(scriptSshOp);
      return scriptOp.result;
    }
    for(int i=0;i<Remote::MaxSessions;++i){
      if(sshSlots[i].sess.login.serial==id)return sshSlots[i].sess.login.result;
      if(sshSlots[i].sess.closing.serial==id)return sshSlots[i].sess.closing.result;
    }
    if(wireless.op.serial==id)return wireless.op.result;
  }
  return {Status::Unknown,"Unknown operation"};
}
size_t readPcFeedback(char *buf,size_t avail){
  if(!pc)return 0;
  return pcFeedback.drain(buf,avail);
}
static CT::Result perform(CT::Action action,const char *args);
static CT::Context context(){
  return {page==PinUnlock || page==PinResetConfirm || page==StandbyPage,
          anySshActive(),pc,keyboardReady(),perform};
}
static Result present(Result r){
  if(r.message)hint=r.message;
  if(r.status==Status::Invalid || r.status==Status::Failed || r.status==Status::Unknown ||
     r.status==Status::Denied || r.status==Status::Busy)Sound::play(Sound::Error);
  if(r.unit){
    static char output[48];
    snprintf(output,sizeof output,"%ld %s",long(r.value),r.unit);
    hint=output;
  }
  return r;
}
static Result menu(const char *name,const char *args=""){
  return present(CT::commands.submit({name,args},context()));
}
template<class Fn>
static bool local(LocalOp action,Fn run){
  return CT::commands.submit(action,context(),[&]()->Result{
    return run()?Result{}:Result{Status::Failed};
  }).ok();
}
static uint32_t deleteOrder;
static bool inputOverflow;
static void releaseScan(){
  local(LocalOp::ReleaseScan,[]{WiFi.scanDelete();return true;});
}

bool pcMode(){return pc;}
bool inStandby(){return page==StandbyPage;}
const char *inputStatus(){return pc?"PC keys / COM":keyboardStatus();}
void attachLocalTerminal(Terminal *t){localTerm=t;}
const char *batteryText(){return Battery::text();}
bool batteryLow(){return Battery::isLow();}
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
  if(page==StandbyPage)local(LocalOp::Wake,[]{wakeFromStandby();return true;});
}
static void startTutor(){
  Tutor::start();
  Sound::play(Sound::Confirm);
  go(TutorPage);
}
static void finishTutor(Tutor::Result r){
  local(LocalOp::SaveTutor,[]{return Profiles::saveTutorSeen(true);});
  if(r==Tutor::ExitWifi){wifiOpt=0;go(Wireless);}
  else go(Home);
}
static void emitPcPinPrompt(){
  if(!pc)return;
  if(pinLockUntil && int32_t(millis()-pinLockUntil)<0){
    unsigned rem=unsigned(pinLockUntil-millis()+999)/1000;
    char msg[48];
    snprintf(msg,sizeof msg,"ERROR Locked, retry in %us\r\n",rem);
    pcFeedback.emitRaw(msg);
  }else{
    pcFeedback.emitRaw("PIN: ");
  }
}
static void startPinLock(Page target){
  pcFeedback.clear();
  unlockTarget=target;
  secret.clear();
  go(PinUnlock);
  emitPcPinPrompt();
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
  Terminal *t=page==Cable?localTerm:page==Shell?remote:page==LocalShellPage?shellTerm:nullptr;
  if(!t || !t->inScrollMode())return false;
  if(prefix.pending){
    snprintf(buf,len,"[SCROLL] %c",prefix.pending);
  }else if(scrollSearching){
    snprintf(buf,len,"%c%s_",reverseDraft?'?':'/',searchField.text);
  }else if(*hint){
    snprintf(buf,len,"[SCROLL] %s",hint);
  }else if(t->searchQuery()[0]){
    snprintf(buf,len,"[SCROLL -%d/%d %c%s %d/%d]",t->scrollOffset(),t->scrollTotal(),t->searchOlder?'?':'/',
             t->searchQuery(),t->searchPos(),t->searchCount());
  }else{
    snprintf(buf,len,"[SCROLL -%d/%d  j/k gg/G / ? n/N q]",t->scrollOffset(),t->scrollTotal());
  }
  return true;
}
View view(){return page==Cable?Usb:page==Shell?Ssh:(page==LocalShellPage && shellTerm)?LocalShell:Local;}
Terminal &shell(){return (page==LocalShellPage && shellTerm)?*shellTerm:*remote;}
bool needsDraw(){bool value=redraw;redraw=false;return value;}
static CT::Storage::Error loadSdDir(const char *relDir);
static CT::Storage::Error loadBackupEntries();
static Page listingOwner=Home;
static void go(Page p){
  Terminal::inputChanged();
  // Both pickers use the same fixed-size listing. A nested command may have
  // replaced it. Re-read the proper directory before restoring its cursor.
  if(p==SdBrowser && listingOwner!=p)loadSdDir(sdDir);
  if(p==BackupListPage && listingOwner!=p)loadBackupEntries();
  if(page==Password || page==WifiPass || page==Manual || page==PinUnlock || page==PinSetup ||
     page==BackupSavePage || page==BackupLoadPage)secret.clear();
  if(page==PinSetup && p!=PinSetup)Profiles::wipe(pinDraft,sizeof pinDraft);
  if(page==BackupSavePage && p!=BackupSavePage)Profiles::wipe(backupPassDraft,sizeof backupPassDraft);
  cmdMode=false;cmdField.clear();cmdHistPos=-1;
  prefix.reset();Tutor::prefix.reset();
  searching=scrollSearching=false;
  searchField.clear();
  if(p==Accounts)row=Vi::clamp(row,Profiles::ssh.count);
  if(p==SavedWifi)row=Vi::clamp(row,Profiles::wifi.count);
  if(pc && (p==Forget || p==ForgetWifi || p==SdDeleteConfirm || p==ForgetKey))
    pcFeedback.emitRaw("Check item on device. y deletes, Esc cancels.\r\n");
  page=p;since=millis();hint="";redraw=true;
}
static void notice(const char *s,Page next=Home,bool error=true){
  if(error)Sound::play(Sound::Error);
  message=s;afterNotice=next;go(Notice);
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
    if(!local(LocalOp::CreateKey,createDeviceKey) || !Profiles::readKey(dk)){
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
static void setFields(const Profiles::Login &t);
static Result openLocalShell();
static void shellWrite(const char *s);
static void shellWriteLn(const char *s);
static void shellPrompt();
static Result stopSlot(int idx,Status reason=Status::Cancelled){
  if(idx<0 || idx>=Remote::MaxSessions || sshSlots[idx].sess.isIdle())return {Status::Cancelled};
  auto &sl=sshSlots[idx];
  sl.userStopped=true;
  if(idx==fgSlot)keyCmdOff=keyCmdLen=0;
  Result r=CT::commands.submit(LocalOp::CancelSsh,context(),[&]{return sl.sess.cancel(reason,millis());});
  if((idx==pendingSlot || (idx==fgSlot && (page==Shell || page==Leave || page==Settings))) &&
     !context().locked)
    go(Closing);
  return r;
}
static void stop(Status reason=Status::Cancelled){
  int target=(pendingSlot>=0)?pendingSlot:fgSlot;
  if(target>=0)stopSlot(target,reason);
}
static void stopAll(Status reason=Status::Cancelled){
  for(int i=0;i<Remote::MaxSessions;++i)
    if(!sshSlots[i].sess.isIdle())stopSlot(i,reason);
}
static bool switchToSlot(int idx){
  if(idx<0 || idx>=Remote::MaxSessions || !sshSlots[idx].sess.isLive() || !sshSlots[idx].term)
    return false;
  if(fgSlot>=0 && fgSlot!=idx && sshSlots[fgSlot].sess.isLive())prevSlot=fgSlot;
  fgSlot=idx;
  syncFgRemote();
  setFields(sshSlots[idx].meta);
  remote->markAllDirty();
  scrollBarDirty=true;
  Sound::play(Sound::Confirm);
  go(Shell);
  return true;
}
static Result backgroundCurrent(){
  if(fgSlot<0 || !sshSlots[fgSlot].sess.isLive())
    return {Status::Denied,"No active SSH session"};
  int sid=fgSlot+1;
  prevSlot=fgSlot;
  Result r=openLocalShell();
  if(!r.ok())return r;
  char msg[48];
  snprintf(msg,sizeof msg,"Session #%d in background",sid);
  shellWriteLn(msg);
  shellPrompt();
  return {};
}
// Snapshot operation IDs so a recycled slot cannot inherit a confirmation.
struct SessionRequest {
  Page from=Home;
  bool deploy=false;
  int target=-1;
  uint32_t ids[Remote::MaxSessions]{};
};
static SessionRequest sessionRequest;
static Result askSession(int target,bool deploy=false){
  sessionRequest={page,deploy,target};
  for(int i=0;i<Remote::MaxSessions;i++){
    const auto &s=sshSlots[i].sess;
    if((target<0 || i==target) && !s.isIdle())sessionRequest.ids[i]=s.login.serial;
  }
  go(SessionConfirm);
  return {Status::Confirm};
}
static void finishSessionRequest(bool accept){
  const auto &req=sessionRequest;
  bool valid=!req.deploy || (req.target==fgSlot && remote);
  for(int i=0;i<Remote::MaxSessions;i++){
    if(req.target>=0 && i!=req.target)continue;
    auto &s=sshSlots[i].sess;
    if(req.ids[i]!=(s.isIdle()?0:s.login.serial))valid=false;
  }
  Page ret=req.from;
  if((ret==Shell || ret==Leave) && !remote)ret=Home;
  go(ret);
  const char *status="Cancelled";
  if(accept && !valid)status="Session changed. Try again.";
  else if(accept && req.deploy){
    setFields(sshSlots[fgSlot].meta);
    installDeviceKey();
    if(page==Shell)return;
    status=hint;
  }else if(accept){
    if(req.target<0)stopAll();
    else stopSlot(req.target);
    status="Closing SSH";
  }
  if(page==LocalShellPage){shellWriteLn(status);shellPrompt();}
  else hint=status;
}
static int parseSidArg(const char *args){
  if(!args || !*args || args[1]!=0)return -1;
  if(args[0]<'1' || args[0]>char('0'+Remote::MaxSessions))return -1;
  return args[0]-'1';
}
static Result listSessions(bool inlineShell){
  int shownCount=0;
  static char summary[64];
  size_t pos=size_t(snprintf(summary,sizeof summary,"SSH:"));
  if(inlineShell)shellWriteLn("SID ST  TARGET");
  for(int i=0;i<Remote::MaxSessions;++i){
    const auto &sl=sshSlots[i];
    bool live=sl.sess.isLive() && sl.term;
    bool busy=!sl.sess.isIdle() && !live;
    if(!live && !busy && !sl.disconnected)continue;
    ++shownCount;
    const char *st=live?(i==fgSlot?"FG":"BG"):(busy?"..":"X ");
    const char *labelName=sl.meta.alias[0]?sl.meta.alias:sl.meta.host;
    if(inlineShell){
      char line[80];
      if(sl.meta.alias[0])
        snprintf(line,sizeof line," %d  %s  %-10.10s %.12s@%.16s:%u",
                 i+1,st,sl.meta.alias,sl.meta.user,sl.meta.host,sl.meta.port);
      else
        snprintf(line,sizeof line," %d  %s  %.14s@%.20s:%u",
                 i+1,st,sl.meta.user,sl.meta.host,sl.meta.port);
      shellWriteLn(line);
    }else if(pos+12<sizeof summary){
      pos+=size_t(snprintf(summary+pos,sizeof summary-pos," #%d%s%.8s",
                           i+1,(live && i==fgSlot)?"*":(sl.disconnected?"x":""),labelName));
    }
  }
  if(!shownCount){
    if(inlineShell)shellWriteLn("(no SSH sessions)");
    return {Status::Ok,"No active SSH sessions"};
  }
  return inlineShell?Result{}:Result{Status::Ok,summary};
}
static Result connect(){
  if(pendingSlot>=0)return {Status::Busy,"SSH handshake in progress"};
  int slotIdx=-1;
  for(int i=0;i<Remote::MaxSessions;++i){
    if(sshSlots[i].sess.isIdle() && !sshSlots[i].term && !sshSlots[i].disconnected){slotIdx=i;break;}
  }
  if(slotIdx<0){
    for(int i=0;i<Remote::MaxSessions;++i){
      if(sshSlots[i].sess.isIdle() && !sshSlots[i].term){slotIdx=i;break;}
    }
  }
  if(slotIdx<0)return {Status::Busy,"Max 4 SSH sessions reached"};
  if(!Profiles::validAlias(alias.text)){focus=0;hint="Alias: letters, digits, - or _ (max 24)";return {Status::Invalid,hint};}
  if(!validHost(host.text)){focus=1;hint="Enter a hostname or IPv4 address";return {Status::Invalid,hint};}
  unsigned number=parsePort(port.text);
  if(!number){focus=2;hint="Port must be 1 to 65535";return {Status::Invalid,hint};}
  if(!user.text[0] || strchr(user.text,' ')){focus=3;hint="Enter a username without spaces";return {Status::Invalid,hint};}
  if(alias.text[0]){
    int existing=Profiles::accountByAlias(alias.text);
    int self=Profiles::account(host.text,number,user.text);
    if(existing>=0 && existing!=self){focus=0;hint="Alias already used by another account";return {Status::Invalid,hint};}
  }
  if(useKeyAuth && !Profiles::hasKey()){focus=4;hint="Press K on Accounts to create a key";return {Status::Invalid,hint};}
  if(!Net::online()){notice("F12 > Wi-Fi to connect first",Accounts);return {Status::Denied};}
  if(ESP.getFreePsram()<256*1024){notice("Not enough SSH memory",Accounts);return {Status::Failed};}
#ifdef ARDUINO_ARCH_ESP32
  if(onlineCount()>0 && ESP.getFreeHeap()<24*1024){
    notice("Low SRAM for another SSH session",Accounts);
    return {Status::Failed,"Low SRAM for another SSH session"};
  }
#endif
  wifiLatency(true);
  auto &sl=sshSlots[slotIdx];
  sl.userStopped=false;sl.disconnected=false;sl.disconnectMsg="";
  memset(&sl.meta,0,sizeof sl.meta);
  strlcpy(sl.meta.host,host.text,sizeof sl.meta.host);
  strlcpy(sl.meta.user,user.text,sizeof sl.meta.user);
  strlcpy(sl.meta.alias,alias.text,sizeof sl.meta.alias);
  sl.meta.port=uint16_t(number);
  if(useKeyAuth)strlcpy(sl.meta.password,Profiles::Login::KeyMarker,sizeof sl.meta.password);
  Result r=sl.sess.start(host.text,number,user.text,alias.text,useSaved,useKeyAuth,millis());
  if(r.status!=Status::Pending){
    if(!anySshActive())wifiLatency(false);
    notice(r.message,Accounts);
    return r;
  }
  pendingSlot=slotIdx;
  Sound::play(Sound::Confirm);
  go(Connecting);
  return r;
}
static bool switchPcMode(bool enable){
  if(enable==pc)return false;
  // Entry is allowed from Home, Tutor, or PinUnlock after a physical KEY gesture.
  if(enable && ((page!=Home && page!=TutorPage && page!=PinUnlock && page!=PinResetConfirm) ||
                anySshActive()))return false;
  pc=enable;
  prefix.reset();Tutor::prefix.reset();searching=scrollSearching=false;searchField.clear();
  pcFeedback.clear();
  if(scriptPlan.valid){
    scriptPlan.clear();
    scriptSshOp=0;
    scriptOp.update(scriptOp.serial,Status::Cancelled,"Cancelled");
  }
  secret.clear();resume=Home;selected=0;row=0;
  if(anySshActive())stopAll();
  else if(page==PinUnlock || page==PinResetConfirm){
    // Never bypass PIN lock when toggling PC keyboard mode; remain locked.
    if(pc){
      if(page==PinResetConfirm)pcFeedback.emitRaw("CONFIRM Erase all data & PIN? (Y/N)\r\n");
      else emitPcPinPrompt();
    }
    redraw=true;
  }else if(pc && Profiles::hasPin()){
    // V1.6 security gate: entering PC terminal mode requires PIN login when PIN is enabled.
    if(page==Scan || page==Joining){wireless.cancel();Net::idle();}
    if(page==Networks)releaseScan();
    startPinLock(page==TutorPage?TutorPage:Home);
  }else{
    if(page==Scan || page==Joining){wireless.cancel();Net::idle();}
    if(page==Networks)releaseScan();
    go(Home);
  }
  return true;
}
bool setPcMode(bool enable){
  return local(LocalOp::PcMode,[=]{return switchPcMode(enable);});
}
static constexpr int ViewCols=46,ViewRows=10;
static CT::Storage::Error loadSdDir(const char *relDir){
  size_t cnt=0;
  bool trunc=false;
  listingOwner=Home;
  sdCount=0;
  auto err=CT::Storage::listDir(relDir,sdEntries,CT::Storage::MaxEntries,cnt,trunc);
  if(err!=CT::Storage::Error::Ok)return err;
  listingOwner=SdBrowser;
  if(relDir!=sdDir){
    strlcpy(sdDir,relDir?relDir:"",sizeof sdDir);
    dirSearch={};
  }
  sdCount=cnt;sdTruncated=trunc;
  if(sdRow>=int(sdCount))sdRow=sdCount?int(sdCount)-1:0;
  return CT::Storage::Error::Ok;
}
static CT::Storage::Error loadBackupEntries(){
  listingOwner=Home;backupCount=0;
  size_t count=0;bool truncated=false;
  auto err=CT::Storage::listDir("cyberterm/backups",sdEntries,CT::Storage::MaxEntries,count,truncated);
  if(err!=CT::Storage::Error::Ok)return err;
  for(size_t i=0;i<count;i++){
    const auto &entry=sdEntries[i];
    size_t len=strlen(entry.name);
    if(!entry.isDir && len>6 && !strcmp(entry.name+len-6,".ctbak")){
      if(backupCount!=i)sdEntries[backupCount]=entry;
      ++backupCount;
    }
  }
  listingOwner=BackupListPage;
  backupRow=Vi::clamp(backupRow,int(backupCount));
  return err;
}
static bool ensureViewChunk(size_t offset){
  if(viewFileSize && offset>=viewFileSize)return true;
  if(viewChunkLen && offset>=viewChunkStart && offset<viewChunkStart+viewChunkLen)
    return true;
  // Align reverse scans too: do not re-read a whole block per preceding byte.
  offset-=offset%sizeof viewChunk;
  size_t got=0,fs=0;
  auto err=CT::Storage::readChunk(viewPath,offset,viewChunk,sizeof viewChunk,got,fs);
  if(err!=CT::Storage::Error::Ok)return false;
  viewChunkStart=offset;viewChunkLen=got;viewFileSize=fs;
  return true;
}
static size_t viewLineStep(size_t offset,char *out,size_t outCap,bool &ioOk){
  ioOk=true;
  if(out && outCap)out[0]=0;
  if(offset>=viewFileSize)return viewFileSize;
  if(!ensureViewChunk(offset)){ioOk=false;return offset;}
  size_t cur=offset,len=0;
  int col=0;
  while(cur<viewFileSize && col<ViewCols){
    if(cur>=viewChunkStart+viewChunkLen){
      if(!ensureViewChunk(cur)){ioOk=false;return offset;}
      if(cur>=viewChunkStart+viewChunkLen)break;
    }
    unsigned char ch=(unsigned char)viewChunk[cur-viewChunkStart];
    if(ch=='\n'){++cur;break;}
    if(ch=='\r'){
      ++cur;
      if(cur<viewFileSize){
        if(cur>=viewChunkStart+viewChunkLen)ensureViewChunk(cur);
        if(cur<viewChunkStart+viewChunkLen && viewChunk[cur-viewChunkStart]=='\n')++cur;
      }
      break;
    }
    if(ch=='\t'){
      int spaces=(col+2<=ViewCols)?2:(ViewCols-col);
      for(int s=0;s<spaces;++s){
        if(out && len+1<outCap)out[len++]=' ';
        ++col;
      }
      ++cur;
      continue;
    }
    char printable=(ch>=32 && ch<=126)?char(ch):'.';
    if(out && len+1<outCap)out[len++]=printable;
    ++col;++cur;
  }
  if(out && outCap)out[len]=0;
  return cur;
}
static size_t viewPrevLine(size_t offset,bool &ioOk){
  ioOk=true;
  if(!offset)return 0;
  size_t base=offset>1024?offset-1024:0;
  if(!ensureViewChunk(base)){ioOk=false;return offset;}
  if(base>0){
    // Align to the next newline so visual line wrapping matches forward scan.
    while(base<offset){
      if(base>=viewChunkStart+viewChunkLen && !ensureViewChunk(base)){ioOk=false;return offset;}
      if(base>=viewChunkStart+viewChunkLen)break;
      char c=viewChunk[base-viewChunkStart];
      ++base;
      if(c=='\n')break;
    }
    if(base>=offset)base=offset>ViewCols?offset-ViewCols:0;
  }
  size_t cur=base,prev=base;
  while(cur<offset){
    prev=cur;
    size_t next=viewLineStep(cur,nullptr,0,ioOk);
    if(!ioOk || next<=cur)break;
    cur=next;
  }
  return prev;
}
static void viewJumpEnd(bool &ioOk){
  ioOk=true;
  if(!viewFileSize){viewOffset=0;return;}
  size_t base=viewFileSize>2048?viewFileSize-2048:0;
  if(!ensureViewChunk(base)){ioOk=false;return;}
  if(base>0){
    while(base<viewFileSize){
      if(base>=viewChunkStart+viewChunkLen && !ensureViewChunk(base)){ioOk=false;return;}
      if(base>=viewChunkStart+viewChunkLen)break;
      char c=viewChunk[base-viewChunkStart];
      ++base;
      if(c=='\n')break;
    }
  }
  size_t ring[ViewRows]{};
  size_t count=0,cur=base;
  while(cur<viewFileSize){
    ring[count%ViewRows]=cur;
    ++count;
    size_t next=viewLineStep(cur,nullptr,0,ioOk);
    if(!ioOk || next<=cur)break;
    cur=next;
  }
  if(count<=size_t(ViewRows))viewOffset=count?ring[0]:0;
  else viewOffset=ring[count%ViewRows];
}
static CT::Storage::Error openSdViewer(const char *relPath,bool fromBrowser){
  bool isDir=false;
  size_t fs=0;
  auto err=CT::Storage::statPath(relPath,isDir,fs);
  if(err!=CT::Storage::Error::Ok)return err;
  if(isDir)return CT::Storage::Error::NotFile;
  strlcpy(viewPath,relPath,sizeof viewPath);
  viewFromBrowser=fromBrowser;
  viewFileSize=fs;
  viewOffset=0;
  viewChunkStart=0;viewChunkLen=0;
  fileSearch={};viewSearchPos=0;
  if(fs && !ensureViewChunk(0))return CT::Storage::Error::IoError;
  return CT::Storage::Error::Ok;
}
static bool viewFindMatch(const char *query,bool forward,bool restart,bool &ioOk){
  ioOk=true;
  if(!query || !*query || !viewFileSize)return false;
  size_t qlen=strlen(query);
  if(qlen>32)qlen=32;
  if(qlen>viewFileSize)return false;
  auto matchAt=[&](size_t pos)->bool{
    for(size_t i=0;i<qlen;++i){
      size_t idx=pos+i;
      if(idx>=viewFileSize)return false;
      if(idx<viewChunkStart || idx>=viewChunkStart+viewChunkLen){
        if(!ensureViewChunk(idx)){ioOk=false;return false;}
        if(idx>=viewChunkStart+viewChunkLen)return false;
      }
      if(tolower((unsigned char)viewChunk[idx-viewChunkStart])!=tolower((unsigned char)query[i]))
        return false;
    }
    return true;
  };
  size_t found=viewFileSize;
  if(forward){
    size_t start=restart?viewOffset:(viewSearchPos+1);
    if(start>=viewFileSize)start=0;
    for(size_t p=start;p+qlen<=viewFileSize;++p){
      if(matchAt(p)){found=p;break;}
      if(!ioOk)return false;
    }
    if(found>=viewFileSize && start>0){
      for(size_t p=0;p<start && p+qlen<=viewFileSize;++p){
        if(matchAt(p)){found=p;break;}
        if(!ioOk)return false;
      }
    }
  }else{
    size_t start=restart?viewOffset:(viewSearchPos?viewSearchPos-1:viewFileSize-qlen);
    if(start+qlen>viewFileSize)start=viewFileSize-qlen;
    for(size_t p=start+1;p>0;--p){
      if(matchAt(p-1)){found=p-1;break;}
      if(!ioOk)return false;
    }
    if(found>=viewFileSize){
      for(size_t p=viewFileSize-qlen+1;p>start+1;--p){
        if(matchAt(p-1)){found=p-1;break;}
        if(!ioOk)return false;
      }
    }
  }
  if(found>=viewFileSize)return false;
  // Keep the hit in the first visual row even on long wrapped lines.
  size_t lineStart=found;
  while(lineStart && found-lineStart<size_t((ViewCols-1)/2)){
    size_t prev=lineStart-1;
    if(!ensureViewChunk(prev)){ioOk=false;return false;}
    char ch=viewChunk[prev-viewChunkStart];
    if(ch=='\n' || ch=='\r')break;
    --lineStart;
  }
  viewSearchPos=found;
  viewOffset=lineStart;
  return true;
}
static unsigned loopStackSpare(){
#ifdef ARDUINO_ARCH_ESP32
  return unsigned(uxTaskGetStackHighWaterMark(nullptr)*sizeof(StackType_t));
#else
  return 0;
#endif
}
static void formatUptime(char *out,size_t cap){
  uint32_t s=millis()/1000;
  unsigned h=unsigned(s/3600);
  unsigned m=unsigned((s%3600)/60);
  unsigned sec=unsigned(s%60);
  if(h)snprintf(out,cap,"%uh%02um",h,m);
  else if(m)snprintf(out,cap,"%um%02us",m,sec);
  else snprintf(out,cap,"%us",sec);
}
static bool shellPrinted=false;
static void shellWrite(const char *s){
  if(!s || !*s)return;
  if(shellTerm)shellTerm->receive(s,strlen(s));
  if(pc)pcFeedback.emitRaw(s);
  redraw=true;
}
static void shellWriteLn(const char *s){
  if(s && *s)shellWrite(s);
  shellWrite("\r\n");
}
static void shellPrompt(){
  shellWrite("ct> ");
}
static void shellRedrawInput(){
  if(shellTerm){
    char line[96];
    size_t len=strlen(shellField.text);
    if(len>64)len=64;
    int n=snprintf(line,sizeof line,"\r\x1b[Kct> %.*s",int(len),shellField.text);
    if(n>0)shellTerm->receive(line,size_t(n));
    if(shellField.pos<len){
      int m=snprintf(line,sizeof line,"\x1b[%uD",unsigned(len-shellField.pos));
      if(m>0)shellTerm->receive(line,size_t(m));
    }
  }
  if(pc)pcFeedback.echoLine(shellField.text,shellField.pos,"ct> ");
  redraw=true;
}
static bool ensureShellTerm(){
  if(shellTerm)return true;
  shellTerm=new(std::nothrow) Terminal();
  if(!shellTerm)return false;
  shellTerm->begin(allocator);
  return true;
}
static Result openLocalShell(){
  if(!ensureShellTerm())return {Status::Failed,"Out of memory"};
  if(page!=LocalShellPage){
    Page ret=(page==Settings)?resume:page;
    if(ret==Splash || ret==PinUnlock || ret==StandbyPage || ret==SdDeleteConfirm || ret==ScriptConfirm)ret=Home;
    shellReturn=ret;
  }
  shellField.clear();shellHistPos=-1;
  Sound::play(Sound::Confirm);
  go(LocalShellPage);
  if(!shellStarted){
    shellStarted=true;
    shellWrite("CyberTerm " CT_VERSION " Local Shell\r\nType 'help' or 'exit'.\r\n");
  }
  shellPrompt();
  return {};
}
static void printInfoToShell(){
  char b[80],up[20];
  formatUptime(up,sizeof up);
  snprintf(b,sizeof b,"ESP32-S3 %uMHz Flash %uMiB %s",
           unsigned(ESP.getCpuFreqMHz()),unsigned(ESP.getFlashChipSize()>>20),version);
  shellWriteLn(b);
  if(Net::online()){
    snprintf(b,sizeof b,"Wi-Fi: %s IP %s %ddBm",Net::ssid,WiFi.localIP().toString().c_str(),int(WiFi.RSSI()));
  }else{
    snprintf(b,sizeof b,"Wi-Fi: %s",wifiStatus());
  }
  shellWriteLn(b);
  snprintf(b,sizeof b,"BLE: %.18s (%s)",keyboardName(),keyboardStatus());
  shellWriteLn(b);
  snprintf(b,sizeof b,"Heap KiB: free %u low %u max %u",
           unsigned(ESP.getFreeHeap()/1024),unsigned(ESP.getMinFreeHeap()/1024),
           unsigned(ESP.getMaxAllocHeap()/1024));
  shellWriteLn(b);
  snprintf(b,sizeof b,"PSRAM KiB: free %u / %u",
           unsigned(ESP.getFreePsram()/1024),unsigned(ESP.getPsramSize()/1024));
  shellWriteLn(b);
  snprintf(b,sizeof b,"Stack HWM: loop %uB ssh %uB  Up %s",
           loopStackSpare(),Remote::stackSpare(),up);
  shellWriteLn(b);
  snprintf(b,sizeof b,"Saved: Wi-Fi %d/6 SSH %d/%d",
           Profiles::wifi.count,Profiles::ssh.count,Profiles::ssh.capacity);
  shellWriteLn(b);
}
static void cancelScript(){
  scriptPlan.clear();
  scriptSshOp=0;
  scriptAppliedNote[0]=0;
  scriptOp.update(scriptOp.serial,Status::Cancelled,"Cancelled");
  go(scriptReturn);
  if(scriptReturn==LocalShellPage){shellWriteLn("Cancelled");shellPrompt();}
}
static void setFields(const Profiles::Login &t);
static void confirmScript(){
  if(!scriptPlan.valid){cancelScript();return;}
  CT::commands.submit(LocalOp::ScriptConfirm,context(),[&]()->Result{
    scriptAppliedNote[0]=0;
    for(size_t i=0;i<scriptPlan.stepCount;++i){
      Result sr=CT::commands.submit({scriptPlan.steps[i].name,scriptPlan.steps[i].arg,CT::Origin::Script},context());
      if(!sr.ok()){
        scriptPlan.clear();
        scriptOp.update(scriptOp.serial,sr.status,sr.message);
        hint=sr.message?sr.message:"Script failed";
        Sound::play(Sound::Error);
        go(scriptReturn);
        if(scriptReturn==LocalShellPage){
          shellWrite("ERR: ");shellWriteLn(hint);shellPrompt();
        }
        return sr;
      }
    }
    if(scriptPlan.hasSound){
      snprintf(scriptAppliedNote,sizeof scriptAppliedNote,"Sound: %s",scriptPlan.soundOn?"On":"Off");
    }
    if(!scriptPlan.hasSsh){
      scriptPlan.clear();
      scriptOp.update(scriptOp.serial,Status::Ok);
      Sound::play(Sound::Confirm);
      go(scriptReturn);
      hint="Script applied";
      if(scriptReturn==LocalShellPage){
        shellWriteLn(scriptAppliedNote[0]?scriptAppliedNote:"Script applied");
        shellPrompt();
      }
      return {};
    }
    setFields(scriptPlan.target);
    scriptPlan.clear();
    useSaved=true;
    Result r=connect();
    if(r.status==Status::Pending){
      scriptSshOp=r.operation;
      scriptOp.update(scriptOp.serial,Status::Pending);
    }else{
      scriptOp.update(scriptOp.serial,r.status,r.message);
      if(scriptAppliedNote[0]){
        static char failBuf[96];
        snprintf(failBuf,sizeof failBuf,"%s (%s)",r.message?r.message:"SSH failed",scriptAppliedNote);
        scriptAppliedNote[0]=0;
        notice(failBuf,Accounts);
      }
    }
    return r;
  });
}
static void back(bool audible=true){
  switch(page){
    case Cable:case Shell:case Splash:case Closing:case Home:return;
    case SessionConfirm:finishSessionRequest(false);return;
    case Settings:if(audible)Sound::play(Sound::Back);go(resume);return;
    case SdBrowser:if(audible)Sound::play(Sound::Back);CT::Storage::unmount();go(sdReturn);return;
    case SdViewer:
      if(audible)Sound::play(Sound::Back);
      if(viewFromBrowser)go(SdBrowser);
      else{CT::Storage::unmount();go(sdReturn);}
      return;
    case ScriptConfirm:if(audible)Sound::play(Sound::Back);cancelScript();return;
    case SdDeleteConfirm:
      if(audible)Sound::play(Sound::Back);
      go(sdDeleteReturn);
      if(sdDeleteReturn==LocalShellPage){shellWriteLn("Cancelled");shellPrompt();}
      return;
    case LocalShellPage:
      if(audible)Sound::play(Sound::Back);
      go(shellReturn);
      return;
    case BackupSavePage:
      if(audible)Sound::play(Sound::Back);
      CT::Storage::unmount();
      go(backupReturn);
      if(backupReturn==LocalShellPage){shellWriteLn("Cancelled");shellPrompt();}
      return;
    case BackupListPage:
      if(audible)Sound::play(Sound::Back);
      CT::Storage::unmount();
      go(backupReturn);
      if(backupReturn==LocalShellPage)shellPrompt();
      return;
    case BackupLoadPage:
      if(audible)Sound::play(Sound::Back);
      if(backupFromList)go(BackupListPage);
      else{
        CT::Storage::unmount();
        go(backupReturn);
        if(backupReturn==LocalShellPage){shellWriteLn("Cancelled");shellPrompt();}
      }
      return;
    case Leave:case Info:case Bluetooth:case Wireless:case PowerSettings:case PinSetup:case MoreSettings:if(audible)Sound::play(Sound::Back);go(Settings);return;
    case PinResetConfirm:if(audible)Sound::play(Sound::Back);go(PinUnlock);return;
    case PinUnlock:return;
    case StandbyPage:wakeKey();return;
    case TutorPage:if(audible)Sound::play(Sound::Back);finishTutor(Tutor::ExitHome);return;
    case Reconnect:case ForgetBt:if(audible)Sound::play(Sound::Back);go(Bluetooth);return;
    case SavedWifi:case Network:if(audible)Sound::play(Sound::Back);go(Wireless);return;
    case ForgetWifi:if(audible)Sound::play(Sound::Back);go(SavedWifi);return;
    case Scan:case Joining:
      if(audible)Sound::play(Sound::Back);
      local(LocalOp::CancelNetwork,[]{wireless.cancel();return true;});go(Wireless);return;
    case Networks:if(audible)Sound::play(Sound::Back);releaseScan();go(Wireless);return;
    case WifiPass:case Manual:if(audible)Sound::play(Sound::Back);go(Wireless);return;
    case Address:
      host.clear();user.clear();alias.clear();port.clear();
      go(addressReturn);return;
    case Details:case KeyInfo:case Disconnected:if(audible)Sound::play(Sound::Back);go(Accounts);return;
    case RegenKey:case ForgetKey:if(audible)Sound::play(Sound::Back);go(KeyInfo);return;
    case Forget:
      if(audible)Sound::play(Sound::Back);
      row=previousRow;go(deleteReturn);
      if(page==LocalShellPage){shellWriteLn("Cancelled");shellPrompt();}
      return;
    case Intro:go(introReturn);return;
    case Help:if(audible)Sound::play(Sound::Back);go(helpReturn);return;
    case Notice:if(audible)Sound::play(Sound::Back);go(afterNotice);return;
    case Connecting:case Verify:case Password:case Login:if(audible)Sound::play(Sound::Back);stop();return;
    default:if(audible)Sound::play(Sound::Back);go(Home);return;
  }
}
static void openSettings(){
  resume=page;option=0;Sound::play(Sound::Confirm);go(Settings);
}
static const char *const normalHelp[]={
        "NORMAL MODE (local buffers)",
        "  j/k  gg/G     Down/up  First/last",
        "  h/l  Enter    Back/open  Primary action",
        "  i/o           Edit/new SSH account",
        "  dd            Delete record, y confirms",
        "  / ?  n N      Find down/up, repeat/reverse",
        "  ^F ^B  ^D ^U  Full / half pages",
        "  Esc           Cancel pending action / back",
        "COMMAND MODE (: or F12 then : in terminal)",
        "  Exact names first. Prefixes need 2+ chars.",
      };
static const char *const scrollHelp[]={
        "SCROLLBACK (Shift+PgUp or F12 > [)",
        "  j/k  ^U/^D  ^B/^F  gg/G  Scroll history",
        "  /text  ?text  n/N       Search & repeat",
        "  q / Esc / Shift+End     Return live",
        "TEXT INPUT: ^A ^E ^W ^K ^H ^U",
      };
static constexpr int normalCount=sizeof normalHelp/sizeof *normalHelp;
static constexpr int helpVisible=9;
static int helpCount(){return normalCount+int(CT::commands.count)+int(sizeof scrollHelp/sizeof *scrollHelp);}
static void openHelp(){
  if(page!=Help && !(page==Intro && introReturn==Help))helpReturn=page;
  helpMatch=-1;helpSearch={};helpScroll=0;Sound::play(Sound::Confirm);go(Help);
}
static void options(){
  switch(option){
    case 0:menu("wifi");break;
    case 1:menu("bt");break;
    case 2:menu("info");break;
    case 3:moreOpt=0;Sound::play(Sound::Confirm);go(MoreSettings);break;
  }
}
static void moreOptions(){
  switch(moreOpt){
    case 0:menu("sound","toggle");break;
    case 1:powerOpt=0;Sound::play(Sound::Confirm);go(PowerSettings);break;
    case 2:menu("pin");break;
    case 3:menu("tutor");break;
    case 4:if(remote){diagOpt=0;Sound::play(Sound::Confirm);go(Leave);}break;
  }
}
static void setFields(const Profiles::Login &t){
  char number[6];snprintf(number,sizeof number,"%u",t.port);
  host.set(t.host);user.set(t.user);port.set(number);alias.set(t.alias);
  useKeyAuth=t.usesKey();
}
static void showSessionStep(Result result){
  if(result.status==Status::Denied || result.status==Status::Failed){
    keyChanged=result.status==Status::Denied;
    stop(result.status);
    return;
  }
  if(pendingSlot<0)return;
  auto &s=sshSlots[pendingSlot].sess;
  canSave=s.canSave;
  if(s.step==CT::Session::Step::Verify)go(Verify);
  else if(s.step==CT::Session::Step::Password)go(Password);
  else if(s.step==CT::Session::Step::Login)go(Login);
}
static bool isPlain(uint8_t m){return !(m&0x77);}
static bool isShiftOnly(uint8_t m){return (m&0x22) && !(m&0x55);}
static bool isBackKey(uint8_t k,uint8_t m){return isPlain(m) && (k==11 || k==20);} // h or q
static bool moveRow(uint8_t k,uint8_t m,char c,int &index,int total,int visible=0){
  if(!total)return false;
  int step=visible?Vi::pageStep(k,m,visible):0;
  if(k==82 || (k==43 && (m&0x22)) || (isPlain(m) && c=='k'))step=-1;
  if(k==81 || (k==43 && !(m&0x22)) || (isPlain(m) && c=='j'))step=1;
  if(k==74)index=0;
  else if(k==77)index=total-1;
  else if(step)index=Vi::clamp(index+step,total);
  else return false;
  Sound::play(Sound::Move);
  return true;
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
static void openAccounts(){
  row=0;accountSearch={};go(Accounts);
}
static void launch(){
  if(selected==0)menu("tty");
  else if(selected==1)menu("accounts");
  else if(selected==2)menu("shell");
  else openSettings();
}
static bool enterScrollOn(Page target){
  Terminal *t=target==Cable?localTerm:target==Shell?remote:target==LocalShellPage?shellTerm:nullptr;
  if(!t){hint="No active terminal session";Sound::play(Sound::Error);return false;}
  if(t->inAltScreen()){hint="Scroll disabled in full-screen app";Sound::play(Sound::Error);return false;}
  if(!t->enterScroll(0)){hint="Scroll buffer unavailable";Sound::play(Sound::Error);return false;}
  scrollSearching=false;searchField.clear();
  scrollBarDirty=true;
  if(page!=target)go(target);
  Sound::play(Sound::Move);
  return true;
}
static void pushHistory(const char *cmd){
  if(!cmd || !*cmd)return;
  if(cmdHistCount && !strcmp(cmdHist[0],cmd))return;
  int lim=cmdHistCount<8?cmdHistCount:7;
  for(int i=lim;i>0;i--)strlcpy(cmdHist[i],cmdHist[i-1],sizeof cmdHist[i]);
  strlcpy(cmdHist[0],cmd,sizeof cmdHist[0]);
  if(cmdHistCount<8)++cmdHistCount;
}
// Resolve navigation in the UI adapter. The engine and modules know no pages.
static Result perform(CT::Action action,const char *args){
  using A=CT::Action;
  auto display=[](Page target)->Result{Sound::play(Sound::Confirm);go(target);return {};};
  switch(action){
    case A::Help:
      if(shellActive){
        for(size_t i=0;i<CT::commands.count;++i)shellWriteLn(CT::commands.entries[i].usage);
        shellWriteLn("clear / exit / Ctrl+C / Shift+PgUp");
        shellPrinted=true;return {};
      }
      openHelp();return {};
    case A::Quit:
      if(fgSlot>=0 && sshSlots[fgSlot].sess.isLive() && (page==Settings || page==Leave)){
        Sound::play(Sound::Confirm);
        return askSession(fgSlot);
      }
      back();return {};
    case A::Home:return display(Home);
    case A::Tty:
      if(pc)return {Status::Denied,"Hold KEY to return USB to TTY mode"};
      return display(Cable);
    case A::LocalShell:
      return openLocalShell();
    case A::Accounts:
      if(shellActive){
        if(!Profiles::ssh.count)shellWriteLn("(no saved SSH accounts)");
        else{
          char line[80];
          for(int i=0;i<Profiles::ssh.count;++i){
            Profiles::Login t{};
            if(!Profiles::ssh.read(i,t))continue;
            if(t.alias[0])
              snprintf(line,sizeof line,"%2d. %-10.10s %.12s@%.18s:%u %s",
                       i+1,t.alias,t.user,t.host,t.port,t.usesKey()?"[K]":"[P]");
            else
              snprintf(line,sizeof line,"%2d. %.14s@%.20s:%u %s",
                       i+1,t.user,t.host,t.port,t.usesKey()?"[K]":"[P]");
            shellWriteLn(line);
          }
        }
        shellPrinted=true;return {};
      }
      Sound::play(Sound::Confirm);openAccounts();return {};
    case A::Intro:
      if(shellActive){
        shellWriteLn("CyberTerm " CT_VERSION);
        shellWriteLn("USB TTY, SSH and local shell");
        shellWriteLn("help for reference   tutor to practice");
        shellPrinted=true;return {};
      }
      if(page!=Intro && !(page==Help && helpReturn==Intro))introReturn=page;
      return display(Intro);
    case A::Info:
      if(shellActive){printInfoToShell();shellPrinted=true;return {};}
      return display(Info);
    case A::Uname:{
      if(!*args){
        if(shellActive){shellWriteLn("CyberTerm");shellPrinted=true;return {};}
        return {Status::Ok,"CyberTerm"};
      }
      if(!strcmp(args,"-a")){
        const char *verNum=(version[0]=='V' || version[0]=='v')?version+1:version;
        static char full[48];
        snprintf(full,sizeof full,"CyberTerm %s.0 xtensa",verNum);
        if(shellActive){
          shellWriteLn(full);
          shellWriteLn("");
          shellWriteLn("Hello, time traveler.");
          shellWriteLn("Born in 2026. A soul from 1969.");
          shellPrinted=true;
          return {};
        }
        return {Status::Ok,full};
      }
      return {Status::Invalid,"Usage: :uname [-a]"};
    }
    case A::DeviceKey:
      if(remote)return askSession(fgSlot,true);
      loadKeyView();return display(KeyInfo);
    case A::Scroll:{
      Page target=(page==LocalShellPage)?LocalShellPage:resume;
      if(target!=Cable && target!=Shell && target!=LocalShellPage)
        return {Status::Denied,"Open TTY, SSH or Shell first"};
      return enterScrollOn(target)?Result{}:Result{Status::Failed,hint};
    }
    case A::Bluetooth:
      if(shellActive){
        char line[72];
        snprintf(line,sizeof line,"BLE: %.20s (%s)",keyboardName(),keyboardStatus());
        shellWriteLn(line);
        shellWriteLn("Use: bt reconnect | bt forget");
        shellPrinted=true;return {};
      }
      btOpt=0;return display(Bluetooth);
    case A::Reconnect:display(Reconnect);return {Status::Confirm};
    case A::ForgetBt:display(ForgetBt);return {Status::Confirm};
    case A::Wireless:
      if(shellActive){
        char line[72];
        if(Net::online())
          snprintf(line,sizeof line,"Wi-Fi: %s  IP %s  %ddBm",Net::ssid,WiFi.localIP().toString().c_str(),int(WiFi.RSSI()));
        else
          snprintf(line,sizeof line,"Wi-Fi: %s",wifiStatus());
        shellWriteLn(line);
        shellWriteLn("Use: wifi on|off|scan|saved");
        shellPrinted=true;return {};
      }
      wifiOpt=0;return display(Wireless);
    case A::SavedWifi:row=0;wifiSearch={};return display(SavedWifi);
    case A::Scan:{
      Result r=wireless.scan(millis());
      if(r.status==Status::Pending)display(Scan);
      else if(r.status==Status::Failed)notice(r.message,Wireless);
      return r;
    }
    case A::WifiOn:Net::idle();Sound::play(Sound::Confirm);return {};
    case A::WifiOff:wireless.cancel();Sound::play(Sound::Confirm);return {};
    case A::Tutorial:startTutor();return {};
    case A::Sleep:case A::Lock:{
      Page ret=page==Settings?resume:page;
      if(ret==StandbyPage || ret==PinUnlock || ret==Splash)ret=Home;
      if(action==A::Lock && !Profiles::hasPin())return {Status::Denied,"Set a PIN first (:pin)"};
      Sound::play(Sound::Confirm);
      if(action==A::Lock)startPinLock(ret);else enterStandby(ret);
      return {};
    }
    case A::Pin:openPinSetup();return {};
    case A::AccountsChanged:
      Sound::play(Sound::Confirm);return {};
    case A::EditAccount:case A::Login:{
      if(action==A::Login && *args && !strchr(args,'@') && !strchr(args,' ')){
        int idx=Profiles::accountByAlias(args);
        Profiles::Login t{};
        if(idx<0 || !Profiles::ssh.read(idx,t))
          return {Status::Failed,"Alias not found. Use :ssh <alias|user@host>"};
        setFields(t);useSaved=true;
      }else{
        bool kf=false;char a[25]{},u[49]{},h[97]{},p[6]{};
        if(!CT::parseSshSpec(args,kf,a,sizeof a,u,sizeof u,h,sizeof h,p,sizeof p))
          return {Status::Invalid,"Usage: :ssh [-k] <alias|user@host[:port]>"};
        host.set(h);port.set(p);user.set(u);alias.set(a);useKeyAuth=kf;
        if(action==A::EditAccount){addressReturn=Accounts;focus=0;return display(Address);}
        useSaved=Profiles::account(host.text,parsePort(port.text),user.text)>=0;
      }
      return connect();
    }
    case A::DeleteAccount:{
      int idx=CT::resolveAccountArg(args);
      Profiles::Login target{};
      if(idx<0 || !Profiles::ssh.read(idx,target))return {Status::Failed,"Account not found"};
      deleteReturn=page;
      previousRow=row;deleteOrder=target.order;row=idx;
      display(Forget);return {Status::Confirm};
    }
    case A::SdBrowse:{
      Page ret=(page==SdBrowser || page==SdViewer || page==ScriptConfirm)?sdReturn:page;
      static char target[CT::Storage::MaxPath];
      target[0]=0;
      if(*args){
        if(!CT::Storage::normalizePath(args,target,sizeof target))
          return {Status::Invalid,CT::Storage::errorMessage(CT::Storage::Error::InvalidPath)};
      }
      sdRow=0;
      auto err=loadSdDir(target);
      if(err!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(err)};
      if(shellActive){
        char hdr[64];
        snprintf(hdr,sizeof hdr,"/%s%s (%u)",sdDir,sdDir[0]?"/":"",unsigned(sdCount));
        shellWriteLn(hdr);
        if(!sdCount)shellWriteLn("  (empty)");
        else{
          char line[72];
          for(size_t i=0;i<sdCount;++i){
            const auto &e=sdEntries[i];
            if(e.isDir)snprintf(line,sizeof line,"[D] %.42s/",e.name);
            else if(e.size>=1024)snprintf(line,sizeof line,"[F] %-36.36s %4uK",e.name,unsigned((e.size+512)/1024));
            else snprintf(line,sizeof line,"[F] %-36.36s %4uB",e.name,unsigned(e.size));
            shellWriteLn(line);
          }
        }
        shellPrinted=true;return {};
      }
      sdReturn=ret;sdDepth=0;
      Sound::play(Sound::Confirm);go(SdBrowser);return {};
    }
    case A::SdView:{
      if(!*args)return {Status::Invalid,"Usage: :view <path>"};
      static char norm[CT::Storage::MaxPath];
      norm[0]=0;
      auto rerr=CT::Storage::resolveReadPath(args,norm,sizeof norm);
      if(rerr!=CT::Storage::Error::Ok)
        return {rerr==CT::Storage::Error::InvalidPath?Status::Invalid:Status::Failed,
                CT::Storage::errorMessage(rerr)};
      if(shellActive){
        size_t got=0,fs=0;
        auto err=CT::Storage::readChunk(norm,0,viewChunk,sizeof viewChunk-1,got,fs);
        if(err!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(err)};
        viewChunk[got]=0;
        if(!fs){shellWriteLn("(empty file)");}
        else{
          char lineBuf[96];
          size_t lp=0;
          for(size_t i=0;i<got;++i){
            char ch=viewChunk[i];
            if(ch=='\r')continue;
            if(ch=='\n' || lp>=sizeof(lineBuf)-2){
              lineBuf[lp]=0;
              shellWriteLn(lineBuf);
              lp=0;
              if(ch!='\n')lineBuf[lp++]=ch;
            }else{
              lineBuf[lp++]=(((unsigned char)ch)>=32 || ch=='\t')?ch:'.';
            }
          }
          if(lp){lineBuf[lp]=0;shellWriteLn(lineBuf);}
          if(fs>got)shellWriteLn("... (truncated, use :view in menu for full)");
        }
        shellPrinted=true;return {};
      }
      Page ret=(page==SdBrowser || page==SdViewer || page==ScriptConfirm)?sdReturn:page;
      auto err=openSdViewer(norm,false);
      if(err!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(err)};
      sdReturn=ret;
      Sound::play(Sound::Confirm);go(SdViewer);return {};
    }
    case A::SdSource:{
      if(!*args)return {Status::Invalid,"Usage: :source <path|%>"};
      const char *target=args;
      if(!strcmp(args,"%")){
        if(page!=SdViewer || !viewPath[0])return {Status::Invalid,"No file open for %"};
        target=viewPath;
      }
      static CT::Script::Plan draftPlan;
      draftPlan.clear();
      Result r=CT::Script::check(target,context(),Net::online(),ESP.getFreePsram(),draftPlan);
      if(!r.ok())return r;
      if(scriptOp.active())scriptOp.update(scriptOp.serial,Status::Cancelled,"Replaced");
      scriptPlan=draftPlan;
      draftPlan.clear();
      scriptSshOp=0;
      scriptAppliedNote[0]=0;
      scriptReturn=(page==ScriptConfirm)?scriptReturn:page;
      scriptOp.begin(millis());
      scriptOp.update(scriptOp.serial,Status::Confirm,"Confirm on device");
      Sound::play(Sound::Confirm);
      go(ScriptConfirm);
      return scriptOp.result;
    }
    case A::SdMkdir:case A::SdTouch:{
      if(!*args)return {Status::Invalid,action==A::SdMkdir?"Usage: :mkdir <path>":"Usage: :touch <path>"};
      static char resolved[CT::Storage::MaxPath];
      resolved[0]=0;
      if(args[0]!='/' && args[0]!='~' && page==SdBrowser && sdDir[0]){
        static char joined[CT::Storage::MaxPath*2];
        int n=snprintf(joined,sizeof joined,"%s/%s",sdDir,args);
        if(n<=0 || size_t(n)>=sizeof joined || !CT::Storage::normalizePath(joined,resolved,sizeof resolved))
          return {Status::Invalid,CT::Storage::errorMessage(CT::Storage::Error::InvalidPath)};
      }else if(!CT::Storage::normalizePath(args,resolved,sizeof resolved) || !resolved[0]){
        return {Status::Invalid,CT::Storage::errorMessage(CT::Storage::Error::InvalidPath)};
      }
      auto err=(action==A::SdMkdir)?CT::Storage::makeDir(resolved):CT::Storage::touchFile(resolved);
      if(err!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(err)};
      if(page==SdBrowser)loadSdDir(sdDir);
      Sound::play(Sound::Confirm);
      return {Status::Ok,action==A::SdMkdir?"Folder created":"File created"};
    }
    case A::SdRemove:{
      if(!*args)return {Status::Invalid,"Usage: :sdrm <path>"};
      static char resolved[CT::Storage::MaxPath];
      resolved[0]=0;
      if(args[0]!='/' && args[0]!='~' && page==SdBrowser && sdDir[0]){
        static char joined[CT::Storage::MaxPath*2];
        int n=snprintf(joined,sizeof joined,"%s/%s",sdDir,args);
        if(n<=0 || size_t(n)>=sizeof joined || !CT::Storage::normalizePath(joined,resolved,sizeof resolved))
          return {Status::Invalid,CT::Storage::errorMessage(CT::Storage::Error::InvalidPath)};
      }else{
        auto rerr=CT::Storage::resolveReadPath(args,resolved,sizeof resolved);
        if(rerr!=CT::Storage::Error::Ok)
          return {rerr==CT::Storage::Error::InvalidPath?Status::Invalid:Status::Failed,
                  CT::Storage::errorMessage(rerr)};
      }
      bool isDir=false;size_t fs=0;
      auto st=CT::Storage::statPath(resolved,isDir,fs);
      if(st!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(st)};
      strlcpy(sdDeletePath,resolved,sizeof sdDeletePath);
      sdDeleteIsDir=isDir;sdDeleteSize=fs;
      sdDeleteReturn=(page==SdDeleteConfirm)?sdDeleteReturn:page;
      Sound::play(Sound::Confirm);
      go(SdDeleteConfirm);
      return {Status::Confirm,"Confirm delete on device"};
    }
    case A::SdRename:{
      if(!*args)return {Status::Invalid,"Usage: :mv <old> <new>"};
      const char *sp=strchr(args,' ');
      if(!sp)return {Status::Invalid,"Usage: :mv <old> <new>"};
      size_t oldLen=size_t(sp-args);
      while(*sp==' ')++sp;
      if(!oldLen || !*sp || strchr(sp,' '))return {Status::Invalid,"Usage: :mv <old> <new>"};
      static char oldArg[CT::Storage::MaxPath],oldRes[CT::Storage::MaxPath],newRes[CT::Storage::MaxPath];
      if(oldLen>=sizeof oldArg)return {Status::Invalid,CT::Storage::errorMessage(CT::Storage::Error::InvalidPath)};
      memcpy(oldArg,args,oldLen);oldArg[oldLen]=0;
      auto resolveWrite=[](const char *arg,char *out,size_t outLen)->bool{
        if(arg[0]!='/' && arg[0]!='~' && page==SdBrowser && sdDir[0]){
          static char joined[CT::Storage::MaxPath*2];
          int n=snprintf(joined,sizeof joined,"%s/%s",sdDir,arg);
          return n>0 && size_t(n)<sizeof joined && CT::Storage::normalizePath(joined,out,outLen) && out[0];
        }
        return CT::Storage::normalizePath(arg,out,outLen) && out[0];
      };
      if(!resolveWrite(oldArg,oldRes,sizeof oldRes) || !resolveWrite(sp,newRes,sizeof newRes))
        return {Status::Invalid,CT::Storage::errorMessage(CT::Storage::Error::InvalidPath)};
      auto err=CT::Storage::renamePath(oldRes,newRes);
      if(err!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(err)};
      if(page==SdBrowser)loadSdDir(sdDir);
      Sound::play(Sound::Confirm);
      return {Status::Ok,"Renamed"};
    }
    case A::SshPs:{
      Result r=listSessions(shellActive);
      if(shellActive)shellPrinted=true;
      return r;
    }
    case A::SshFg:{
      int idx=-1;
      if(*args){
        idx=parseSidArg(args);
        if(idx<0)return {Status::Invalid,"Usage: :fg [1-4]"};
      }else{
        if(fgSlot>=0 && sshSlots[fgSlot].sess.isLive())idx=fgSlot;
        else if(prevSlot>=0 && sshSlots[prevSlot].sess.isLive())idx=prevSlot;
        else idx=findNextLiveSlot(-1,+1);
      }
      if(idx<0 || !switchToSlot(idx))return {Status::Failed,"No active SSH session"};
      return {};
    }
    case A::SshBg:
      return backgroundCurrent();
    case A::SshKill:{
      if(!strcmp(args,"all")){
        if(!anySshActive())return {Status::Failed,"No active SSH session"};
        return askSession(-1);
      }
      int idx=-1;
      if(*args){
        idx=parseSidArg(args);
        if(idx<0)return {Status::Invalid,"Usage: :kill [1-4|all]"};
      }else{
        idx=(fgSlot>=0 && sshSlots[fgSlot].sess.isLive())?fgSlot:-1;
      }
      if(idx<0 || sshSlots[idx].sess.isIdle())return {Status::Failed,"Session not active"};
      return askSession(idx);
    }
    case A::SshBuf:{
      if(!*args){
        Result r=listSessions(shellActive);
        if(shellActive)shellPrinted=true;
        return r;
      }
      if(!strcmp(args,"#")){
        int target=(prevSlot>=0 && prevSlot!=fgSlot && sshSlots[prevSlot].sess.isLive())?prevSlot:
                   (page!=Shell && fgSlot>=0 && sshSlots[fgSlot].sess.isLive()?fgSlot:-1);
        if(target<0 || !switchToSlot(target))return {Status::Failed,"No alternate SSH session"};
        return {};
      }
      int idx=parseSidArg(args);
      if(idx<0)return {Status::Invalid,"Usage: :b [1-4|#]"};
      if(!switchToSlot(idx))return {Status::Failed,"Session not active"};
      return {};
    }
    case A::SshNext:{
      int next=findNextLiveSlot(fgSlot>=0?fgSlot:-1,+1);
      if(next<0)return {Status::Failed,"No active SSH session"};
      switchToSlot(next);
      return {};
    }
    case A::SshPrev:{
      int prev=findNextLiveSlot(fgSlot>=0?fgSlot:0,-1);
      if(prev<0)return {Status::Failed,"No active SSH session"};
      switchToSlot(prev);
      return {};
    }
    case A::SshAlt:{
      int target=(prevSlot>=0 && prevSlot!=fgSlot && sshSlots[prevSlot].sess.isLive())?prevSlot:
                 (page!=Shell && fgSlot>=0 && sshSlots[fgSlot].sess.isLive()?fgSlot:-1);
      if(target<0 || !switchToSlot(target))return {Status::Failed,"No alternate SSH session"};
      return {};
    }
    case A::BackupSave:{
      uint32_t nowUtc=0;
#ifdef ARDUINO_ARCH_ESP32
      time_t tnow=time(nullptr);
      if(tnow>=1700000000)nowUtc=uint32_t(tnow);
#endif
      auto st=CT::Backup::resolveSavePath(args,nowUtc,backupPath,sizeof backupPath);
      if(st!=CT::Backup::Status::Ok)
        return {st==CT::Backup::Status::InvalidName?Status::Invalid:Status::Failed,
                CT::Backup::statusMessage(st)};
      backupReturn=(page==BackupSavePage || page==BackupListPage || page==BackupLoadPage)?backupReturn:page;
      backupStep=0;
      secret.clear();
      Profiles::wipe(backupPassDraft,sizeof backupPassDraft);
      Sound::play(Sound::Confirm);
      go(BackupSavePage);
      return {Status::Confirm,"Enter backup passphrase on device"};
    }
    case A::BackupLoad:{
      backupSearch={};
      Page ret=(page==BackupSavePage || page==BackupListPage || page==BackupLoadPage)?backupReturn:page;
      if(*args){
        auto rst=CT::Backup::resolveLoadPath(args,backupPath,sizeof backupPath);
        if(rst!=CT::Backup::Status::Ok)
          return {rst==CT::Backup::Status::InvalidName?Status::Invalid:Status::Failed,
                  CT::Backup::statusMessage(rst)};
        auto ist=CT::Backup::inspect(backupPath,backupMeta);
        if(ist!=CT::Backup::Status::Ok)
          return {Status::Failed,CT::Backup::statusMessage(ist)};
        backupReturn=ret;backupFromList=false;
        secret.clear();
        Sound::play(Sound::Confirm);
        go(BackupLoadPage);
        return {Status::Confirm,"Enter backup passphrase on device"};
      }
      auto merr=CT::Storage::ensureMounted();
      if(merr!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(merr)};
      auto lerr=loadBackupEntries();
      if(lerr!=CT::Storage::Error::Ok || !backupCount){
        if(page==SdBrowser)loadSdDir(sdDir);
        return {Status::Failed,"No backups in ~/backups/"};
      }
      backupReturn=ret;backupRow=int(backupCount)-1; // newest at bottom/end
      Sound::play(Sound::Confirm);
      go(BackupListPage);
      return {};
    }
  }
  return {Status::Invalid};
}
Result execCommand(const char *raw){
  while(*raw==' ')++raw;
  if(!*raw)return {};
  if(strlen(raw)<=64 && !context().locked)pushHistory(raw);
  return present(CT::commands.parse(raw,context()));
}
Result execShellLine(const char *raw){
  if(!raw)return {};
  while(*raw==' ')++raw;
  if(!*raw)return {};
  char line[65]{};
  size_t len=strlen(raw);
  if(len>64)len=64;
  memcpy(line,raw,len);line[len]=0;
  while(len && line[len-1]==' ')line[--len]=0;
  if(!len)return {};
  const char *cmd=(line[0]==':')?(line+1):line;
  while(*cmd==' ')++cmd;
  if(!*cmd)return {};
  if(!context().locked)pushHistory(cmd);
  if(!strcmp(cmd,"exit") || !strcmp(cmd,"quit") || !strcmp(cmd,"q") || !strcmp(cmd,"q!")){
    Sound::play(Sound::Back);
    go(shellReturn);
    if(pc)pcFeedback.emitRaw("OK\r\n");
    return {};
  }
  if(!strcmp(cmd,"clear") || !strcmp(cmd,"cls")){
    shellWrite("\x1b[2J\x1b[H");
    return {};
  }
  shellActive=true;
  shellPrinted=false;
  Result r=CT::commands.parse(cmd,context(),CT::Origin::Shell);
  shellActive=false;
  if(page==LocalShellPage){
    if(!r.ok() && r.status!=Status::Confirm && r.status!=Status::Pending){
      shellWrite("ERR: ");
      shellWriteLn((r.message && *r.message)?r.message:"Failed");
      Sound::play(Sound::Error);
    }else if(r.message && *r.message){
      shellWriteLn(r.message);
    }else if(r.ok() && !shellPrinted){
      shellWriteLn("OK");
    }
  }
  return r;
}
static void requestLogin(){
  // Form fields may exceed the 64-byte Vi input buffer. Do not serialize them.
  present(CT::commands.submit(LocalOp::LoginForm,context(),[]{return connect();}));
}
static void requestDelete(int index){
  char number[12];
  snprintf(number,sizeof number,"%d",index+1);
  menu("del",number);
}
static void startJoin(const char *name,const char *password){
  auto r=CT::commands.submit(LocalOp::JoinNetwork,context(),[&]{return wireless.join(name,password,millis());});
  if(r.status==Status::Pending){Sound::play(Sound::Confirm);go(Joining);}
  else present(r);
}

static const char *helpLine(int index){
  if(index<normalCount)return normalHelp[index];
  index-=normalCount;
  if(index<int(CT::commands.count))return CT::commands.entries[index].usage;
  return scrollHelp[index-CT::commands.count];
}
static Search *activeSearch(){
  switch(page){
    case Accounts:return &accountSearch;
    case SavedWifi:return &wifiSearch;
    case SdBrowser:return &dirSearch;
    case BackupListPage:return &backupSearch;
    case Help:return &helpSearch;
    case SdViewer:return &fileSearch;
    default:return nullptr;
  }
}
static bool findText(const char *q,bool reverse,bool restart){
  if(page==SdViewer){
    bool ok=true;
    bool found=viewFindMatch(q,!reverse,restart,ok);
    if(!ok)hint=CT::Storage::errorMessage(CT::Storage::Error::IoError);
    return found && ok;
  }
  int *cursor=&row,total=0;
  switch(page){
    case Accounts:total=Profiles::ssh.count;break;
    case SavedWifi:total=Profiles::wifi.count;break;
    case SdBrowser:cursor=&sdRow;total=int(sdCount);break;
    case BackupListPage:cursor=&backupRow;total=int(backupCount);break;
    case Help:cursor=&helpScroll;total=helpCount();break;
    default:return false;
  }
  int start=*cursor;
  if(page==Help)start=(!restart && helpMatch>=0)?helpMatch:start+(reverse?1:-1);
  int hit=Vi::find(total,start,reverse,[&](int i){
    if(page==Help)return ciContains(helpLine(i),q);
    if(page==Accounts){
      Profiles::Login t{};
      return Profiles::ssh.read(i,t) &&
             (ciContains(t.alias,q) || ciContains(t.user,q) || ciContains(t.host,q));
    }
    if(page==SavedWifi){
      Profiles::Wifi w{};
      return Profiles::wifi.read(i,w) && ciContains(w.name,q);
    }
    return ciContains(sdEntries[i].name,q);
  });
  if(hit<0)return false;
  if(page==Help){
    helpMatch=hit;helpScroll=Vi::clamp(hit,total-helpVisible+1);
  }else *cursor=hit;
  return true;
}
// The draft is private to the current input owner. Only Enter commits it.
static bool searchKey(uint8_t k,uint8_t m,char c,Terminal *term=nullptr){
  Search *state=term?nullptr:activeSearch();
  if(!term && !state)return false;
  bool &editing=term?scrollSearching:searching;
  bool restart=editing;
  if(editing){
    if(k==41 || (k==42 && !*searchField.text)){
      editing=false;searchField.clear();
      if(pc)pcFeedback.echoCancel();
      return true;
    }
    if(k!=40 && k!=88){
      searchField.edit(k,m,c,32);
      if(pc)pcFeedback.echoLine(searchField.text,searchField.pos,reverseDraft?"?":"/");
      return true;
    }
    editing=false;
    if(pc)pcFeedback.echoSubmit();
  }else{
    if(m&0x55)return false;
    if(c=='/' || c=='?'){
      Terminal::inputChanged();
      reverseDraft=c=='?';editing=true;searchField.clear();
      if(pc)pcFeedback.echoLine("",0,reverseDraft?"?":"/");
      return true;
    }
    if(c!='n' && c!='N')return false;
  }
  const char *last=term?term->searchQuery():state->text;
  const char *q=(restart && searchField.text[0])?searchField.text:last;
  bool reverse=restart?reverseDraft:((term?term->searchOlder:state->reverse) != (c=='N'));
  bool found=false;
  if(!*q)hint="Use / or ? to search first";
  else if(term)found=term->search(q,reverse,restart);
  else{
    if(restart){
      if(q!=last)strlcpy(state->text,q,sizeof state->text);
      state->reverse=reverse;
    }
    found=findText(q,reverse,restart);
  }
  searchField.clear();
  if(!found && !*hint)hint="Pattern not found";
  if(pc && !found)pcFeedback.emitRaw("No match\r\n");
  Sound::play(found?Sound::Confirm:Sound::Error);
  return true;
}
static bool handleScrollKey(Terminal *t,uint8_t k,uint8_t m,char c){
  scrollBarDirty=true;redraw=true;hint="";
  if(!scrollSearching){
    if(Terminal::dispatchingRepeat && (c=='g' || c=='G' || c=='/' || c=='?'))return true;
    if(!prefix.pending && k==77 && (m&0x22)){Terminal::inputChanged();t->exitScroll();return true;}
    switch(prefix.feed(k,m,c,true,false)){
      case Vi::Action::Consumed:return true;
      case Vi::Action::First:t->scrollTop();return true;
      case Vi::Action::Last:t->scrollBottom();return true;
      default:break;
    }
  }
  if(searchKey(k,m,c,t))return true;
  if(k==41 || (isPlain(m) && c=='q')){
    Terminal::inputChanged();t->exitScroll();Sound::play(Sound::Back);return true;
  }
  if(k==81 || (isPlain(m) && c=='j'))t->scrollBy(-1);
  else if(k==82 || (isPlain(m) && c=='k'))t->scrollBy(1);
  else t->scrollBy(-Vi::pageStep(k,m,Terminal::rows));
  return true;
}
static bool isTextInputPage(Page p){
  return p==Manual || p==WifiPass || p==Password || p==Address || p==PinUnlock || p==PinSetup ||
         p==BackupSavePage || p==BackupLoadPage;
}
static bool confirmation(Page p){
  switch(p){
    case Reconnect:case ForgetBt:case ForgetWifi:case Forget:case RegenKey:case ForgetKey:
    case Verify:case ScriptConfirm:case SdDeleteConfirm:case SessionConfirm:return true;
    default:return false;
  }
}
static bool canJump(){
  switch(page){
    case Home:case Settings:case MoreSettings:case PowerSettings:case Bluetooth:case Wireless:
    case Networks:case Leave:case Help:case SdViewer:return true;
    case SavedWifi:return Profiles::wifi.count>0;
    case Accounts:return Profiles::ssh.count>0;
    case BackupListPage:return backupCount>0;
    case SdBrowser:return sdCount>0;
    default:return false;
  }
}
static bool canDelete(){
  switch(page){
    case Accounts:case Details:return row>=0 && row<Profiles::ssh.count;
    case SavedWifi:return row>=0 && row<Profiles::wifi.count;
    case KeyInfo:return keyLoaded;
    case SdBrowser:return sdRow>=0 && sdRow<int(sdCount);
    case BackupListPage:return backupRow>=0 && backupRow<int(backupCount);
    default:return false;
  }
}
// Profiles can be re-ordered while waiting for a second keystroke.
// Keep just the order tag, never a copy of the selected credentials.
static bool sameDeleteTarget(bool first){
  uint32_t order;
  if(page==Accounts || page==Details){
    Profiles::Login record{};
    if(!Profiles::ssh.read(row,record))return false;
    order=record.order;
  }else if(page==SavedWifi){
    Profiles::Wifi record{};
    if(!Profiles::wifi.read(row,record))return false;
    order=record.order;
  }else return true;
  if(first)deleteOrder=order;
  return order==deleteOrder;
}
static void chooseAccount(uint8_t k,uint8_t m,char c,bool enter,bool deleting){
  if(page==Accounts){
    if(moveRow(k,m,c,row,Profiles::ssh.count,6))return;
    if(isPlain(m) && c=='o'){
      addressReturn=Accounts;
      host.clear();user.clear();alias.clear();port.set("22");useKeyAuth=false;focus=0;
      Sound::play(Sound::Confirm);go(Address);return;
    }
  }
  if(row<0 || row>=Profiles::ssh.count)return;
  if(deleting){requestDelete(row);return;}
  if(page==Accounts && (k==79 || (isPlain(m) && c=='l'))){
    Sound::play(Sound::Confirm);go(Details);return;
  }
  if((isPlain(m) && c=='i') || enter){
    Profiles::Login t{};
    if(!Profiles::ssh.read(row,t))return;
    setFields(t);focus=0;useSaved=enter;
    if(enter)requestLogin();
    else{addressReturn=page;Sound::play(Sound::Confirm);go(Address);}
  }
}
bool key(uint8_t k,uint8_t m,char c){
  if(page==Splash)return true;
  if(Terminal::dispatchingRepeat && (confirmation(page) || page==PinResetConfirm || page==StandbyPage))return true;
  if(page==StandbyPage){wakeKey();return true;}
  touchActivity();
  if(page==TutorPage){
    if(Terminal::dispatchingRepeat && (c=='d' || c=='g' || c=='y') &&
       !Tutor::editing && !Tutor::t5Searching && !Tutor::t3CmdOpen && Tutor::stage!=4)return true;
    redraw=true;
    bool typing=Tutor::editing || Tutor::t5Searching || Tutor::t3CmdOpen;
    auto res=Tutor::key(k,m,c);
    if(typing!=(Tutor::editing || Tutor::t5Searching || Tutor::t3CmdOpen))Terminal::inputChanged();
    if(res!=Tutor::Stay)finishTutor(res);
    return true;
  }
  if(page==PinUnlock || page==PinResetConfirm){
    redraw=true;hint="";
    bool enter=k==40 || k==88;
    if(page==PinResetConfirm){
      if(isPlain(m) && k==28){
        if(local(LocalOp::Reset,[]{return Profiles::factoryReset();})){
          pinFails=0;pinLockUntil=0;
          Sound::play(Sound::Confirm);
          if(pc)pcFeedback.emitRaw("OK Factory reset\r\n");
          notice("All saved data & PIN erased.",Home,false);
        }else{
          hint="Factory reset failed";Sound::play(Sound::Error);
          if(pc)pcFeedback.emitRaw("ERROR Factory reset failed\r\n");
        }
      }else if(k==41 || k==17 || isBackKey(k,m)){
        back();
        if(pc){pcFeedback.emitRaw("ERROR Cancelled\r\n");emitPcPinPrompt();}
      }
      return true;
    }
    if(pinLockUntil && int32_t(millis()-pinLockUntil)<0){
      Sound::play(Sound::Error);
      if(pc && enter)emitPcPinPrompt();
      return true;
    }
    if(c=='F' && !(m&0x55)){
      secret.clear();Sound::play(Sound::Confirm);go(PinResetConfirm);
      if(pc)pcFeedback.emitRaw("\r\nCONFIRM Erase all data & PIN? (Y/N)\r\n");
      return true;
    }
    if(enter){
      if(local(LocalOp::Unlock,[]{return Profiles::verifyPin(secret.text);})){
        secret.clear();pinFails=0;pinLockUntil=0;
        Sound::play(Sound::Confirm);
        if(pc)pcFeedback.emitRaw("\r\nOK Unlocked\r\n");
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
          if(pc){pcFeedback.emitRaw("\r\n");emitPcPinPrompt();}
        }else{
          hint="Wrong PIN. Try again.";
          if(pc)pcFeedback.emitRaw("\r\nERROR Wrong PIN\r\nPIN: ");
        }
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
    prefix.reset();
    if(page==Cable || page==Shell || page==LocalShellPage || page==Home)openSettings();
    else back();
    return true;
  }
  if(page==Cable){
    if(localTerm && localTerm->inScrollMode())return handleScrollKey(localTerm,k,m,c);
    if(k==75 && isShiftOnly(m) && localTerm && !localTerm->inAltScreen() && localTerm->enterScroll(9)){
      prefix.reset();scrollSearching=false;searchField.clear();scrollBarDirty=true;redraw=true;
      Sound::play(Sound::Move);return true;
    }
    return false;
  }
  if(page==Shell){
    if(remote && remote->inScrollMode())return handleScrollKey(remote,k,m,c);
    if(k==75 && isShiftOnly(m) && remote && !remote->inAltScreen() && remote->enterScroll(9)){
      prefix.reset();scrollSearching=false;searchField.clear();scrollBarDirty=true;redraw=true;
      Sound::play(Sound::Move);return true;
    }
    size_t before=remote->pending();
    remote->sendKey(k,m,c);
    if(remote->pending()>before){
      lastPress=pc?micros():keyboardReportAt();
      if(!waiting || uint32_t(lastPress-waitingSince)>2000000){
        queueMs=uint32_t(micros()-lastPress)/1000;
        waitingSince=lastPress;waiting=true;measured=paintPending=false;
        if(fgSlot>=0)Remote::markKey(sshSlots[fgSlot].sess.remoteId);
      }
    }
    return true;
  }
  if(page==LocalShellPage){
    if(shellTerm && shellTerm->inScrollMode())return handleScrollKey(shellTerm,k,m,c);
    if(k==75 && isShiftOnly(m) && shellTerm && !shellTerm->inAltScreen() && shellTerm->enterScroll(9)){
      prefix.reset();scrollSearching=false;searchField.clear();scrollBarDirty=true;redraw=true;
      Sound::play(Sound::Move);return true;
    }
    if((m&0x11) && k==6){ // Ctrl+C
      shellField.clear();shellHistPos=-1;
      if(pc)pcFeedback.echoCancel();
      shellWrite("^C\r\n");
      shellPrompt();
      Sound::play(Sound::Back);
      return true;
    }
    if((m&0x11) && k==7 && !shellField.text[0]){ // Ctrl+D on empty line
      if(pc)pcFeedback.echoCancel();
      shellWriteLn("exit");
      Sound::play(Sound::Back);
      go(shellReturn);
      return true;
    }
    if((m&0x11) && k==15){ // Ctrl+L
      shellWrite("\x1b[2J\x1b[H");
      shellRedrawInput();
      return true;
    }
    if(up){
      if(cmdHistCount && shellHistPos+1<cmdHistCount){
        ++shellHistPos;shellField.set(cmdHist[shellHistPos]);
        shellRedrawInput();
      }
      return true;
    }
    if(down){
      if(shellHistPos>0){
        --shellHistPos;shellField.set(cmdHist[shellHistPos]);
      }else{
        shellHistPos=-1;shellField.clear();
      }
      shellRedrawInput();
      return true;
    }
    if(enter){
      char line[65];
      strlcpy(line,shellField.text,sizeof line);
      shellField.clear();shellHistPos=-1;
      if(shellTerm)shellTerm->receive("\r\n",2);
      if(pc)pcFeedback.echoSubmit();
      execShellLine(line);
      if(page==LocalShellPage)shellPrompt();
      return true;
    }
    shellField.edit(k,m,c,64);
    shellRedrawInput();
    return true;
  }
  redraw=true;hint="";
  if(cmdMode){
    if(k==41){
      cmdMode=false;cmdField.clear();cmdHistPos=-1;
      if(pc)pcFeedback.echoCancel();
      Sound::play(Sound::Back);return true;
    }
    if(k==42 && !cmdField.text[0]){
      cmdMode=false;cmdHistPos=-1;
      if(pc)pcFeedback.echoCancel();
      return true;
    }
    if(up && cmdHistCount){
      if(cmdHistPos+1<cmdHistCount)++cmdHistPos;
      cmdField.set(cmdHist[cmdHistPos]);inputOverflow=false;
      if(pc)pcFeedback.echoLine(cmdField.text,cmdField.pos);
      return true;
    }
    if(down){
      if(cmdHistPos>0){--cmdHistPos;cmdField.set(cmdHist[cmdHistPos]);inputOverflow=false;}
      else{cmdHistPos=-1;cmdField.clear();inputOverflow=false;}
      if(pc)pcFeedback.echoLine(cmdField.text,cmdField.pos);
      return true;
    }
    if(enter){
      char cmd[65];strlcpy(cmd,cmdField.text,sizeof cmd);
      cmdMode=false;cmdField.clear();cmdHistPos=-1;
      if(pc)pcFeedback.echoSubmit();
      Result r=inputOverflow?present({Status::Invalid,"Command too long"}):execCommand(cmd);
      if(pc && !context().locked && (*cmd || inputOverflow))pcFeedback.track(r);
      return true;
    }
    if(c>=32 && !(m&0x55) && strlen(cmdField.text)>=64){
      inputOverflow=true;
      Sound::play(Sound::Error);
    }
    cmdField.edit(k,m,c,64);
    if(!*cmdField.text)inputOverflow=false;
    if(pc)pcFeedback.echoLine(cmdField.text,cmdField.pos);
    return true;
  }
  bool deleting=false;
  bool normal=!isTextInputPage(page) && !confirmation(page) && page!=Connecting &&
              page!=Login && page!=Closing && page!=Scan && page!=Joining;
  if(normal){
    if(!searching){
      if(Terminal::dispatchingRepeat && !(m&0x11) && k!=81 && k!=82 && k!=75 && k!=78 &&
          c!='j' && c!='k')return true;
      auto action=prefix.feed(k,m,c,canJump(),canDelete());
      if((prefix.pending=='d' || action==Vi::Action::Delete) &&
         !sameDeleteTarget(prefix.pending=='d')){
        prefix.reset();hint="Selection changed. Try again.";Sound::play(Sound::Error);
        return true;
      }
      if(action==Vi::Action::Consumed)return true;
      if(action==Vi::Action::First)k=74;
      if(action==Vi::Action::Last)k=77;
      deleting=action==Vi::Action::Delete;
    }
    if(!deleting && searchKey(k,m,c))return true;
    if(c==':' && !(m&0x55)){
      Terminal::inputChanged();
      cmdMode=true;inputOverflow=false;cmdField.clear();cmdHistPos=-1;
      if(pc)pcFeedback.echoLine(cmdField.text,cmdField.pos);
      return true;
    }
  }
  if(k==41){back();return true;}
  if(confirmation(page) && enter && page!=Verify){back();return true;}
  bool open=enter || k==79 || (isPlain(m) && c=='l');
  switch(page){
    case Home:
      if(moveRow(k,m,c,selected,4))break;
      if(c>='1' && c<='4'){selected=c-'1';launch();}
      else if(enter || (isPlain(m) && k==15) || k==79)launch();
      break;
    case Settings:
      if(moveRow(k,m,c,option,4))break;
      if(isBackKey(k,m)){back();break;}
      if(c>='1' && c<='4'){option=c-'1';options();}
      else if(enter || (isPlain(m) && k==15) || k==79)options();
      else if((resume==Cable || resume==Shell || resume==LocalShellPage) && c=='[' && !(m&0x55))menu("scroll");
      break;
    case MoreSettings:{
      int count=remote?5:4;
      if(moveRow(k,m,c,moreOpt,count))break;
      if(isBackKey(k,m)){back();break;}
      if(c>='1' && c<=char('0'+count)){moreOpt=c-'1';moreOptions();}
      else if(enter || (isPlain(m) && k==15) || k==79)moreOptions();
      break;
    }
    case PowerSettings:{
      static constexpr uint8_t timeouts[]={0,3,5,10,15};
      if(isPlain(m) && c=='h')k=80;
      if(isPlain(m) && c=='q'){back();break;}
      if(moveRow(k,m,c,powerOpt,3))break;
      if(enter || k==79 || k==80 || k==44 || (isPlain(m) && k==15)){
        if(powerOpt==0){
          int idx=0;for(int i=0;i<5;i++)if(timeouts[i]==idleMin)idx=i;
          int delta=(k==80)?4:1;
          if(local(LocalOp::SaveIdle,[&]{
            idleMin=timeouts[(idx+delta)%5];
            return Profiles::saveIdleMinutes(idleMin);
          }))Sound::play(Sound::Confirm);
          else hint="Timeout not saved";
        }else if(powerOpt==1){
          if(local(LocalOp::SaveStyle,[]{
            stbStyle=(stbStyle==0)?1:0;
            return Profiles::saveStandbyStyle(stbStyle);
          }))Sound::play(Sound::Confirm);
          else hint="Standby style not saved";
        }else{
          menu("clock");
        }
      }
      break;
    }
    case PinSetup:{
      if(enter){
        if(pinSetupStep==0){
          if(!local(LocalOp::VerifyPin,[]{return Profiles::verifyPin(secret.text);})){
            secret.clear();hint="Current PIN incorrect";Sound::play(Sound::Error);break;
          }
          secret.clear();pinSetupStep=1;Sound::play(Sound::Confirm);break;
        }
        if(pinSetupStep==1){
          size_t len=strlen(secret.text);
          if(len==0){
            if(local(LocalOp::ClearPin,[]{return Profiles::clearPin();})){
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
          bool ok=local(LocalOp::SavePin,[]{return Profiles::savePin(pinDraft);});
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
      if(moveRow(k,m,c,btOpt,2))break;
      if(open)menu("bt",btOpt?"forget":"reconnect");
      break;
    case Reconnect:
      if(isPlain(m) && k==28){
        bool accepted=local(LocalOp::ConfirmReconnect,[]{return keyboardReconnect();});go(Bluetooth);
        if(!accepted){hint="Reconnect unavailable";Sound::play(Sound::Error);}
        else Sound::play(Sound::Confirm);
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case ForgetBt:
      if(isPlain(m) && k==28){
        bool accepted=local(LocalOp::ConfirmForget,[]{return keyboardForget();});go(Bluetooth);
        if(!accepted){hint="Forget unavailable";Sound::play(Sound::Error);}
        else Sound::play(Sound::Confirm);
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case Wireless:{
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,wifiOpt,4))break;
      static const char *const verbs[]={"scan","saved","on","off"};
      if(open)menu("wifi",verbs[wifiOpt]);
      break;
    }
    case SavedWifi:{
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,row,Profiles::wifi.count))break;
      Profiles::Wifi w{};
      if(!Profiles::wifi.count || !Profiles::wifi.read(row,w))break;
      if(deleting){deleteOrder=w.order;Sound::play(Sound::Confirm);go(ForgetWifi);}
      else if(enter || (isPlain(m) && k==15) || k==79){
        strlcpy(ssid,w.name,sizeof ssid);
        startJoin(w.name,w.password);
      }
      break;
    }
    case ForgetWifi:
      if(isPlain(m) && k==28){
        Profiles::Wifi w{};
        if(local(LocalOp::ForgetNetwork,[&]{
          if(!Profiles::wifi.read(row,w) || w.order!=deleteOrder || !Profiles::wifi.erase(row))return false;
          if(!strcmp(w.name,Net::ssid)){Net::off();Net::idle();}
          Net::next=0;return true;
        })){
          go(SavedWifi);hint="Network forgotten";
        }else{hint="Could not delete network";Sound::play(Sound::Error);}
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case Networks:
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,focus,nets+2,8))break;
      if(open && focus==nets+1){releaseScan();menu("wifi","scan");break;}
      if(open && focus==nets){
        releaseScan();Sound::play(Sound::Confirm);go(Manual);break;
      }
      if(enter || (isPlain(m) && k==15) || k==79){
        auto mode=WiFi.encryptionType(focus);
        protectedAP=mode!=WIFI_AUTH_OPEN;
        if(protectedAP && mode!=WIFI_AUTH_WPA2_PSK && mode!=WIFI_AUTH_WPA_WPA2_PSK &&
           mode!=WIFI_AUTH_WPA3_PSK && mode!=WIFI_AUTH_WPA2_WPA3_PSK){
          hint="Use WPA2/WPA3 Personal or open Wi-Fi";Sound::play(Sound::Error);break;
        }
        strlcpy(ssid,WiFi.SSID(focus).c_str(),sizeof ssid);
        releaseScan();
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
        startJoin(ssid,protectedAP?secret.text:"");
      }else if(protectedAP)secret.edit(k,m,c,63);
      break;
    case Network:
      if(enter){Sound::play(Sound::Confirm);go(Home);}
      else if(isBackKey(k,m))back();
      break;
    case Accounts:case Details:
      if(isBackKey(k,m)){back();break;}
      chooseAccount(k,m,c,enter,deleting);break;
    case Forget:
      if(isPlain(m) && k==28){
        if(local(LocalOp::DeleteAccount,[]{
          Profiles::Login target{};
          return Profiles::ssh.read(row,target) && target.order==deleteOrder && Profiles::ssh.erase(row);
        })){host.clear();user.clear();port.set("22");Sound::play(Sound::Confirm);
          if(deleteReturn==LocalShellPage){go(LocalShellPage);shellWriteLn("Deleted");shellPrompt();}
          else{go(Accounts);hint="Deleted";}
        }
        else{hint="Could not delete account";Sound::play(Sound::Error);}
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case KeyInfo:
      if(isBackKey(k,m)){back();break;}
      if(enter){
        if(!keyLoaded){
          if(local(LocalOp::CreateKey,createDeviceKey))Sound::play(Sound::Confirm);
          else{hint="Could not generate SSH key";Sound::play(Sound::Error);}
        }else{Sound::play(Sound::Confirm);go(RegenKey);}
      }else if(deleting && keyLoaded){Sound::play(Sound::Confirm);go(ForgetKey);}
      break;
    case RegenKey:
      if(isPlain(m) && k==28){
        if(local(LocalOp::CreateKey,createDeviceKey)){Sound::play(Sound::Confirm);go(KeyInfo);}
        else{go(KeyInfo);hint="Could not save new SSH key";Sound::play(Sound::Error);}
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case ForgetKey:
      if(isPlain(m) && k==28){
        if(local(LocalOp::EraseKey,[]{return Profiles::eraseKey();})){loadKeyView();Sound::play(Sound::Confirm);go(KeyInfo);}
        else{go(KeyInfo);hint="Could not delete SSH key";Sound::play(Sound::Error);}
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case Address:{
      Field *fields[]={&alias,&host,&port,&user};
      if(k==43 || up || down){focus=(focus+((up || (k==43 && (m&0x22)))?4:1))%5;Sound::play(Sound::Move);}
      else if(focus==4 && (k==79 || k==80 || k==44 || (isPlain(m) && (k==11 || k==15)))){useKeyAuth=!useKeyAuth;Sound::play(Sound::Move);}
      else if(enter){if(focus<3){focus++;Sound::play(Sound::Move);}else {useSaved=false;requestLogin();}}
      else if(focus<4)fields[focus]->edit(k,m,c,focus==0?24:focus==1?96:focus==2?5:48);
      break;
    }
    case Verify:
      if(isPlain(m) && k==28 && pendingSlot>=0){
        Sound::play(Sound::Confirm);
        showSessionStep(CT::commands.submit(LocalOp::Authenticate,context(),[]{
          return sshSlots[pendingSlot].sess.acceptHost(millis());
        }));
      }else if(k==17 || isBackKey(k,m))back(); // explicit Y only; Enter must not accept
      break;
    case Password:
      if(enter && secret.text[0] && pendingSlot>=0){
        Sound::play(Sound::Confirm);
        showSessionStep(CT::commands.submit(LocalOp::Authenticate,context(),[]{
          return sshSlots[pendingSlot].sess.password(secret.text,millis());
        }));
      }else secret.edit(k,m,c);
      break;
    case SessionConfirm:
      if(isPlain(m) && c=='y')finishSessionRequest(true);
      else if(isBackKey(k,m) || c=='n' || c=='N')back();
      break;
    case Intro:
      if(isBackKey(k,m) || enter)back();
      break;
    case Leave:
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,diagOpt,3))break;
      if(open){
        if(diagOpt==2)menu("q");
        else if(diagOpt==0)local(LocalOp::SetLatency,[]{wifiLatency(!fastWifi);return true;});
        else local(LocalOp::ShareRadio,[]{
          shareRadio=!shareRadio;keyboardShareRadio(shareRadio);resetTiming();return true;
        });
      }
      break;
    case Disconnected:
      if(enter){useSaved=true;requestLogin();}
      else if(isBackKey(k,m))back();
      break;
    case Help:{
      if(isBackKey(k,m) || enter){back();break;}
      if(moveRow(k,m,c,helpScroll,helpCount()-helpVisible+1,helpVisible))helpMatch=-1;
      break;
    }
    case Notice:if(enter || isBackKey(k,m))back();break;
    case SdBrowser:{
      if(isPlain(m) && k==20){back();break;} // q closes browser
      if(c=='~' && !(m&0x55)){ // ~ jumps to /cyberterm/
        sdRow=0;sdDepth=0;
        auto err=loadSdDir("cyberterm");
        if(err!=CT::Storage::Error::Ok){
          hint=CT::Storage::errorMessage(err);Sound::play(Sound::Error);
        }else Sound::play(Sound::Confirm);
        break;
      }
      if(k==80 || (isPlain(m) && k==11)){ // Left or h: go up one dir or close at root
        if(!sdDir[0]){back();break;}
        char parent[CT::Storage::MaxPath]{};
        CT::Storage::parentPath(sdDir,parent,sizeof parent);
        int restoreRow=(sdDepth>0)?sdRowStack[--sdDepth]:0;
        sdRow=restoreRow;
        auto err=loadSdDir(parent);
        if(err!=CT::Storage::Error::Ok){
          hint=CT::Storage::errorMessage(err);Sound::play(Sound::Error);
        }else Sound::play(Sound::Back);
        break;
      }
      if(moveRow(k,m,c,sdRow,int(sdCount),8))break;
      if(deleting && sdCount && sdRow>=0 && sdRow<int(sdCount)){
        char delPath[CT::Storage::MaxPath]{};
        const auto &entry=sdEntries[sdRow];
        if(!CT::Storage::joinPath(sdDir,entry.name,delPath,sizeof delPath)){
          hint=CT::Storage::errorMessage(CT::Storage::Error::InvalidPath);
          Sound::play(Sound::Error);break;
        }
        strlcpy(sdDeletePath,delPath,sizeof sdDeletePath);
        sdDeleteIsDir=entry.isDir;sdDeleteSize=entry.size;
        sdDeleteReturn=SdBrowser;
        Sound::play(Sound::Confirm);
        go(SdDeleteConfirm);
        break;
      }
      if((enter || k==79 || (isPlain(m) && k==15)) && sdCount && sdRow>=0 && sdRow<int(sdCount)){
        char nextPath[CT::Storage::MaxPath]{};
        const auto &entry=sdEntries[sdRow];
        if(!CT::Storage::joinPath(sdDir,entry.name,nextPath,sizeof nextPath)){
          hint=CT::Storage::errorMessage(CT::Storage::Error::InvalidPath);
          Sound::play(Sound::Error);break;
        }
        if(entry.isDir){
          if(sdDepth<8)sdRowStack[sdDepth++]=sdRow;
          sdRow=0;
          auto err=loadSdDir(nextPath);
          if(err!=CT::Storage::Error::Ok){
            if(sdDepth>0)sdRow=sdRowStack[--sdDepth];
            hint=CT::Storage::errorMessage(err);Sound::play(Sound::Error);
          }else Sound::play(Sound::Confirm);
        }else{
          auto err=openSdViewer(nextPath,true);
          if(err!=CT::Storage::Error::Ok){
            hint=CT::Storage::errorMessage(err);Sound::play(Sound::Error);
          }else{Sound::play(Sound::Confirm);go(SdViewer);}
        }
      }
      break;
    }
    case SdViewer:{
      if(isBackKey(k,m)){back();break;}
      bool ok=true;
      int step=Vi::pageStep(k,m,ViewRows);
      if(down || (isPlain(m) && k==13)){
        size_t next=viewLineStep(viewOffset,nullptr,0,ok);
        if(ok && next<viewFileSize){viewOffset=next;Sound::play(Sound::Move);}
      }else if(up || (isPlain(m) && k==14)){
        size_t prev=viewPrevLine(viewOffset,ok);
        if(ok && prev!=viewOffset){viewOffset=prev;Sound::play(Sound::Move);}
      }else if(step>0){
        size_t cur=viewOffset;
        for(int i=0;i<step && ok;++i){
          size_t next=viewLineStep(cur,nullptr,0,ok);
          if(!ok || next>=viewFileSize)break;
          cur=next;
        }
        if(ok && cur!=viewOffset){viewOffset=cur;Sound::play(Sound::Move);}
      }else if(step<0){
        step=-step;
        size_t cur=viewOffset;
        for(int i=0;i<step && ok && cur>0;++i)cur=viewPrevLine(cur,ok);
        if(ok && cur!=viewOffset){viewOffset=cur;Sound::play(Sound::Move);}
      }else if(k==74){
        if(viewOffset){viewOffset=0;Sound::play(Sound::Move);}
      }else if(k==77){
        viewJumpEnd(ok);
        if(ok)Sound::play(Sound::Move);
      }
      if(!ok){
        hint=CT::Storage::errorMessage(CT::Storage::Error::IoError);
        Sound::play(Sound::Error);
      }
      break;
    }
    case ScriptConfirm:
      if(isPlain(m) && k==28)confirmScript();
      else if(k==17 || isBackKey(k,m)){Sound::play(Sound::Back);cancelScript();}
      break;
    case SdDeleteConfirm:
      if(isPlain(m) && k==28){
        bool isDir=false;size_t size=0;
        auto err=CT::Storage::statPath(sdDeletePath,isDir,size);
        if(err==CT::Storage::Error::Ok){
          if(isDir!=sdDeleteIsDir || size!=sdDeleteSize){back();hint="Target changed. Refresh and retry.";break;}
          err=CT::Storage::removePath(sdDeletePath);
        }
        Page ret=sdDeleteReturn;
        if(err==CT::Storage::Error::Ok){
          Sound::play(Sound::Confirm);
          if(ret==SdBrowser)loadSdDir(sdDir);
          else if(ret==BackupListPage){
            loadBackupEntries();
            if(!backupCount)ret=backupReturn;
          }
          go(ret);
          if(ret==LocalShellPage){shellWriteLn("Deleted");shellPrompt();}
          else hint="Deleted";
        }else{
          Sound::play(Sound::Error);
          const char *emsg=CT::Storage::errorMessage(err);
          go(ret);
          if(ret==LocalShellPage){shellWrite("ERR: ");shellWriteLn(emsg);shellPrompt();}
          else hint=emsg;
        }
      }else if(k==17 || isBackKey(k,m)){
        back();
      }
      break;
    case BackupSavePage:{
      if(enter){
        if(backupStep==0){
          if(strlen(secret.text)<4){hint="Passphrase min 4 chars";Sound::play(Sound::Error);break;}
          strlcpy(backupPassDraft,secret.text,sizeof backupPassDraft);
          secret.clear();backupStep=1;Sound::play(Sound::Move);
        }else{
          if(strcmp(secret.text,backupPassDraft)!=0){
            secret.clear();Profiles::wipe(backupPassDraft,sizeof backupPassDraft);
            backupStep=0;hint="Passphrases did not match";Sound::play(Sound::Error);
            break;
          }
          uint32_t nowUtc=0;
#ifdef ARDUINO_ARCH_ESP32
          time_t tnow=time(nullptr);
          if(tnow>=1700000000)nowUtc=uint32_t(tnow);
#endif
          CT::Backup::Status st=CT::Backup::Status::AuthFailed;
          CT::commands.submit(LocalOp::BackupSave,context(),[&]()->Result{
            st=CT::Backup::save(backupPath,version,nowUtc,secret.text,&backupMeta);
            return st==CT::Backup::Status::Ok?Result{}:Result{Status::Failed,CT::Backup::statusMessage(st)};
          });
          secret.clear();Profiles::wipe(backupPassDraft,sizeof backupPassDraft);
          CT::Storage::unmount();
          if(st==CT::Backup::Status::Ok){
            Sound::play(Sound::Confirm);
            Page ret=backupReturn;
            go(ret);
            if(ret==LocalShellPage){
              char line[80];
              snprintf(line,sizeof line,"Saved /%s (%s)",backupMeta.path,backupMeta.fwVersion);
              shellWriteLn(line);shellPrompt();
            }else{
              static char okMsg[64];
              snprintf(okMsg,sizeof okMsg,"Saved (%s)",backupMeta.fwVersion);
              hint=okMsg;
            }
          }else{
            backupStep=0;hint=CT::Backup::statusMessage(st);Sound::play(Sound::Error);
          }
        }
        break;
      }
      secret.edit(k,m,c,64);
      break;
    }
    case BackupListPage:{
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,backupRow,int(backupCount),8))break;
      if(deleting && backupCount && backupRow>=0 && backupRow<int(backupCount)){
        if(CT::Storage::joinPath("cyberterm/backups",sdEntries[backupRow].name,sdDeletePath,sizeof sdDeletePath)){
          sdDeleteIsDir=false;sdDeleteSize=sdEntries[backupRow].size;sdDeleteReturn=BackupListPage;
          Sound::play(Sound::Confirm);go(SdDeleteConfirm);
        }
        break;
      }
      if((enter || k==79 || (isPlain(m) && k==15)) && backupCount && backupRow>=0 && backupRow<int(backupCount)){
        if(!CT::Storage::joinPath("cyberterm/backups",sdEntries[backupRow].name,backupPath,sizeof backupPath)){
          hint="Invalid backup path";Sound::play(Sound::Error);break;
        }
        auto ist=CT::Backup::inspect(backupPath,backupMeta);
        if(ist!=CT::Backup::Status::Ok){
          hint=CT::Backup::statusMessage(ist);Sound::play(Sound::Error);break;
        }
        backupFromList=true;secret.clear();
        Sound::play(Sound::Confirm);go(BackupLoadPage);
      }
      break;
    }
    case BackupLoadPage:{
      if(enter){
        if(strlen(secret.text)<4){hint="Enter backup passphrase";Sound::play(Sound::Error);break;}
        CT::Backup::Status st=CT::Backup::Status::AuthFailed;
        CT::commands.submit(LocalOp::BackupLoad,context(),[&]()->Result{
          st=CT::Backup::load(backupPath,secret.text,&backupMeta);
          return st==CT::Backup::Status::Ok?Result{}:Result{Status::Failed,CT::Backup::statusMessage(st)};
        });
        secret.clear();
        if(st==CT::Backup::Status::Ok){
          Sound::setEnabled(Profiles::soundEnabled());
          idleMin=Profiles::idleMinutes();
          stbStyle=Profiles::standbyStyle();
          Net::idle();
          CT::Storage::unmount();
          Sound::play(Sound::Confirm);
          Page ret=backupReturn;
          go(ret);
          if(ret==LocalShellPage){
            char line[80];
            snprintf(line,sizeof line,"Restored from %s (WiFi %u, SSH %u)",
                     backupMeta.fwVersion,unsigned(backupMeta.wifiCount),unsigned(backupMeta.sshCount));
            shellWriteLn(line);shellPrompt();
          }else{
            static char okMsg[64];
            snprintf(okMsg,sizeof okMsg,"Restored from %s",backupMeta.fwVersion);
            hint=okMsg;
          }
        }else{
          hint=CT::Backup::statusMessage(st);Sound::play(Sound::Error);
        }
        break;
      }
      secret.edit(k,m,c,64);
      break;
    }
    default:break;
  }
  return true;
}

static void pumpSlot(int idx,int maxChunks,bool foreground){
  if(idx<0 || idx>=Remote::MaxSessions)return;
  auto &sl=sshSlots[idx];
  if(!sl.sess.isLive() || !sl.term || sl.sess.remoteId<0)return;
  int rid=sl.sess.remoteId;
  char bytes[256];
  if(foreground && keyCmdOff<keyCmdLen){
    size_t room=Remote::writable(rid);
    if(room){
      size_t rem=keyCmdLen-keyCmdOff;
      size_t n=rem<room?rem:room;
      keyCmdOff+=Remote::send(rid,keyCmd+keyCmdOff,n);
      if(keyCmdOff>=keyCmdLen)keyCmdOff=keyCmdLen=0;
    }
  }
  // Prioritize user input over parsing bulk terminal output.
  if(sl.term->pending()){
    size_t room=Remote::writable(rid);
    if(room){
      size_t n=sl.term->read(bytes,room<sizeof bytes?room:sizeof bytes);
      Remote::send(rid,bytes,n);
    }
  }
  for(int i=0;i<maxChunks;i++){
    size_t n=Remote::receive(rid,bytes,sizeof bytes);
    if(!n)break;
    Remote::Sample t;
    if(foreground && waiting && Remote::sample(rid,t)){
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
    sl.term->receive(bytes,n);
    if(foreground && page==Shell){redraw=true;touchActivity();}
  }
}
void keyboardLost(){
  prefix.reset();Tutor::prefix.reset();searching=scrollSearching=false;searchField.clear();
  redraw=scrollBarDirty=true;
  if(page==TutorPage)Tutor::confirming=false;
  if(page==SdDeleteConfirm || page==SessionConfirm || page==PinResetConfirm ||
     page==BackupSavePage || page==BackupLoadPage)back(false);
  if(anySshActive() && page!=Closing)stopAll();
  else if(page==WifiPass || page==Manual || page==Reconnect || page==ForgetBt || page==Forget ||
          page==ForgetWifi || page==RegenKey || page==ForgetKey || page==ScriptConfirm)back(false);
}
static void onlineSlot(int idx){
  if(idx<0 || idx>=Remote::MaxSessions)return;
  auto &sl=sshSlots[idx];
  if(ESP.getFreePsram()<256*1024){stopSlot(idx,Status::Failed);return;}
  sl.term=new(std::nothrow) Terminal;
  if(!sl.term){stopSlot(idx,Status::Failed);return;}
  sl.term->begin(allocator);
  saveFailed=!sl.sess.connected();
  if(scriptSshOp && scriptSshOp==sl.sess.login.serial){
    scriptOp.update(scriptOp.serial,sl.sess.login.result.status,sl.sess.login.result.message);
    scriptSshOp=0;
  }
  scriptAppliedNote[0]=0;
  if(pc)pcFeedback.poll(operationResult);
  shareRadio=true;keyboardShareRadio(true);
  if(fgSlot>=0 && fgSlot!=idx && sshSlots[fgSlot].sess.isLive())prevSlot=fgSlot;
  fgSlot=idx;
  pendingSlot=-1;
  syncFgRemote();
  sl.userStopped=false;sl.disconnected=false;
  userStopped=false;wasOnline=true;
  scrollBarDirty=true;
  go(Shell);
}
void online(){
  if(pendingSlot>=0)onlineSlot(pendingSlot);
  else if(ESP.getFreePsram()<256*1024 && !context().locked)go(Closing);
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
    if(millis()-lastActivity>=uint32_t(idleMin)*60000u)
      local(LocalOp::Standby,[]{enterStandby(page);return true;});
  }
  bool allowAuto=!anySshActive() && page!=Networks && page!=Manual &&
                 page!=WifiPass && page!=Scan;
  const auto task=wireless.task;
  Net::Event event=Net::None;
  auto updateNetwork=[&]{event=wireless.poll(allowAuto,millis());return true;};
  if(allowAuto && task==CT::Wireless::Task::Idle)
    local(LocalOp::AutoNetwork,updateNetwork);
  else event=wireless.poll(false,millis());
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
  if(task!=CT::Wireless::Task::Idle && !wireless.op.active()){
    if(page==Joining && task==CT::Wireless::Task::Join){
      if(event==Net::Joined)go(Network);
      else notice(wireless.op.result.message,Wireless);
    }else if(page==Scan && task==CT::Wireless::Task::Scan){
      if(wireless.op.result.ok()){nets=wireless.count;focus=0;go(Networks);}
      else notice(wireless.op.result.message,Wireless);
    }
  }else if(page==Network && event==Net::Lost)go(Wireless);
  for(int i=0;i<Remote::MaxSessions;++i){
    auto &sl=sshSlots[i];
    if(sl.sess.isIdle())continue;
    auto phase=Remote::phase(sl.sess.remoteId);
    if(phase==Remote::Finished){
      bool wasLive=(sl.term!=nullptr);
      bool wasFg=(i==fgSlot);
      bool wasPend=(i==pendingSlot);
      bool stopped=sl.userStopped;
      delete sl.term;sl.term=nullptr;
      const char *status=sl.sess.finish();
      if(scriptSshOp && scriptSshOp==sl.sess.login.serial){
        scriptOp.update(scriptOp.serial,sl.sess.login.result.status,sl.sess.login.result.message);
        scriptSshOp=0;
      }
      if(wasPend)pendingSlot=-1;
      if(wasFg){fgSlot=-1;keyCmdOff=keyCmdLen=0;syncFgRemote();}
      if(prevSlot==i)prevSlot=-1;
      if(!anySshActive()){
        if(shareRadio)keyboardShareRadio(false);
        shareRadio=false;wifiLatency(false);
      }
      prefix.reset();
      if(wasFg && resume==Shell)resume=Home;
      if(wasFg && shellReturn==Shell)shellReturn=Home;
      if(page==SessionConfirm && sessionRequest.ids[i])finishSessionRequest(false);
      bool fgVisible=wasPend || (wasFg && (page==Shell || page==Leave || page==Closing ||
                     page==Settings || page==PinUnlock || page==PinResetConfirm || page==StandbyPage));
      if(fgVisible){
        row=0;resume=Home;
        if(page==StandbyPage || page==PinUnlock || page==PinResetConfirm){
          standbyReturn=unlockTarget=Home;
          afterNotice=helpReturn=Home;
        }else if(wasLive && !stopped && !keyChanged){
          setFields(sl.meta);
          message=status;Sound::play(Sound::Error);go(Disconnected);
        }else if(stopped && onlineCount()>0){
          int alt=(prevSlot>=0 && sshSlots[prevSlot].sess.isLive())?prevSlot:findNextLiveSlot(-1,+1);
          if(alt>=0)switchToSlot(alt);
          else notice(status,Accounts);
        }else{
          const char *baseMsg=keyChanged?"Host key changed. Connection blocked.":status;
          if(scriptAppliedNote[0]){
            static char failNote[96];
            snprintf(failNote,sizeof failNote,"%s (%s)",baseMsg?baseMsg:"SSH failed",scriptAppliedNote);
            scriptAppliedNote[0]=0;
            notice(failNote,Accounts);
          }else notice(baseMsg,Accounts);
        }
        scriptAppliedNote[0]=0;
        wasOnline=(onlineCount()>0);userStopped=false;keyChanged=false;
      }else{
        // Background session ended: record status without disturbing foreground.
        if(!stopped){sl.disconnected=true;sl.disconnectMsg=status;}
        scrollBarDirty=true;
      }
      sl.userStopped=false;
    }else if(sl.sess.step==CT::Session::Step::Connecting && phase==Remote::CheckKey){
      showSessionStep(sl.sess.checkHost(millis()));
    }else if(sl.sess.step==CT::Session::Step::Login && phase==Remote::Online){
      onlineSlot(i);
    }else if(sl.sess.step!=CT::Session::Step::Live && sl.sess.step!=CT::Session::Step::Closing &&
             sl.sess.login.expired(millis(),30000)){
      stopSlot(i,Status::Timeout);
    }else if(sl.sess.isLive() && phase==Remote::Online && sl.term){
      if(i==fgSlot)pumpSlot(i,16,true);
      else pumpSlot(i,2,false); // throttle background sessions to protect foreground responsiveness
    }
  }
  if(pc)pcFeedback.poll(operationResult);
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
           unsigned(ESP.getMinFreeHeap()/1024),unsigned(ESP.getMaxAllocHeap()/1024));label(g,173,b);
  snprintf(b,sizeof b,"PSRAM %u/%uK  Stack loop %uB ssh %uB",unsigned(ESP.getFreePsram()/1024),
           unsigned(ESP.getPsramSize()/1024),loopStackSpare(),Remote::stackSpare());label(g,193,b);
  static const unsigned appKiB=ESP.getSketchSize()/1024;
  char up[20];
  formatUptime(up,sizeof up);
  if(Battery::available()){
    unsigned mv=Battery::voltageMv();
    snprintf(b,sizeof b,"App %uK  Bat %u.%02uV %d%%  Up %s",appKiB,
             mv/1000,(mv%1000)/10,Battery::percent(),up);
  }else{
    snprintf(b,sizeof b,"Application %u KiB    Uptime %s",appKiB,up);
  }
  label(g,213,b);
  snprintf(b,sizeof b,"Saved   Wi-Fi %d/6   SSH %d/%d   %s",Profiles::wifi.count,Profiles::ssh.count,
           Profiles::ssh.capacity,Profiles::ready && !Profiles::damaged?"":"NVS error");label(g,233,b);
}
void draw(U8G2 *g){
  char buf[80];
  g->clearBuffer();g->setDrawColor(1);
  if(page==Splash){splash(g);return;}
  if(page==StandbyPage){
    Standby::draw(g,stbStyle,Profiles::hasPin(),anySshActive(),wifiStatus(),inputStatus(),version);
    return;
  }
  if(page==TutorPage){
    Tutor::draw(g,inputStatus(),wifiStatus());
    return;
  }
  lastStats=millis();
  g->drawBox(0,0,400,26);g->setDrawColor(0);
  g->setFont(u8g2_font_8x13B_tf);g->drawStr(12,18,"CyberTerm");
  const char *title=page==Home?"TERMINAL":page==Info?"SYSTEM INFO":
    page==Settings?"SETTINGS":page==MoreSettings?"MORE":page==PowerSettings?"POWER":
    page==PinUnlock || page==PinSetup || page==PinResetConfirm?"SECURITY":
    page==Bluetooth || page==Reconnect || page==ForgetBt?"BLUETOOTH":
    page>=Wireless && page<=ForgetWifi?"WI-FI":page==Notice?"STATUS":
    page==Intro?"INTRO":page==SessionConfirm?"CONFIRM":page==Help?"VI HELP":page==Disconnected?"OFFLINE":
    page==SdBrowser || page==SdViewer || page==ScriptConfirm || page==SdDeleteConfirm?"SD CARD":
    page==BackupSavePage || page==BackupListPage || page==BackupLoadPage?"BACKUP":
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
  const char *help="h/q/Esc Back   : Cmd   :help";
  switch(page){
    case Intro:
      g->setFont(u8g2_font_10x20_tf);
      g->drawStr(32,81,"CyberTerm " CT_VERSION);
      label(g,121,"USB TTY, SSH and local shell");
      label(g,152,"One window. Think in Vim.");
      label(g,206,":help   Reference     :tutor   Practice");
      help=":version Build info   :info System   q Back";
      break;
    case SessionConfirm:{
      const auto &req=sessionRequest;
      label(g,54,req.deploy?"Deploy device key to SSH session?":
            req.target<0?"Close all SSH sessions?":"Close SSH session?",true);
      int y=90;
      for(int i=0;i<Remote::MaxSessions;i++)if(req.ids[i]){
        auto &t=sshSlots[i].meta;
        snprintf(buf,sizeof buf,"#%d  %.12s %.9s@%.18s",i+1,t.alias,t.user,t.host);
        label(g,y,buf);y+=25;
      }
      label(g,215,req.deploy?"Confirm only at a remote shell prompt.":"Saved logins will be kept.");
      help="y Confirm    n / Enter / Esc Cancel";break;
    }
    case Home:{
      label(g,44,"Select a terminal");
      static constexpr const char *items[]={"1   Local TTY","2   Remote SSH","3   Local Shell","4   Settings"};
      static constexpr const char *badges[]={"USB","Wi-Fi","REPL","F12"};
      for(int i=0;i<4;i++){
        int y=54+i*44;
        if(selected==i){g->drawBox(12,y,376,38);g->setDrawColor(0);}
        else g->drawFrame(12,y,376,38);
        g->setFont(u8g2_font_10x20_tf);
        g->drawStr(28,y+26,items[i]);
        g->setFont(u8g2_font_8x13_tf);
        g->drawStr(292,y+24,badges[i]);
        g->setDrawColor(1);
      }
      if(!*hint)label(g,244,pc?"Hold KEY to exit PC keyboard mode":"Hold KEY for PC keyboard via USB");
      help="j/k 1-4  l/Enter Open  : Cmd  :help";break;
    }
    case Settings:{
      label(g,56,"1   Wi-Fi",option==0);
      label(g,90,"2   Bluetooth keyboard",option==1);
      label(g,124,"3   System information",option==2);
      label(g,158,"4   More settings >",option==3);
      if(resume==Cable || resume==Shell || resume==LocalShellPage)label(g,204,"[   Scrollback (1000 lines, Vim)");
      if(remote){
        snprintf(buf,sizeof buf,":bg  :key Deploy  :q Close (%d/%d)",onlineCount(),Remote::MaxSessions);
        label(g,232,buf);
        if(saveFailed)hint="Account not saved. Check storage.";
      }
      help="j/k 1-4  [ Scroll  : Cmd  q/Esc Back";break;
    }
    case MoreSettings:{
      label(g,56,Sound::isEnabled()?"1   Sound: On":"1   Sound: Off",moreOpt==0);
      if(idleMin)snprintf(buf,sizeof buf,"2   Power: %um / %s",idleMin,stbStyle?"Blank":"Clock");
      else snprintf(buf,sizeof buf,"2   Power: Off / %s",stbStyle?"Blank":"Clock");
      label(g,90,buf,moreOpt==1);
      label(g,124,Profiles::hasPin()?"3   PIN lock: Enabled":"3   PIN lock: Off",moreOpt==2);
      label(g,158,"4   Interactive Vi tutor (:tutor)",moreOpt==3);
      if(remote)label(g,192,"5   SSH diagnostics",moreOpt==4);
      help=remote?"j/k 1-5  l/Enter Open  h/q/Esc Back":"j/k 1-4  l/Enter Open  h/q/Esc Back";break;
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
        for(int i=0;i<2;i++)label(g,186+i*28,btActions[i],btOpt==i);
        help="j/k Move   Enter Select   Esc Back";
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
      help="y Forget    n / Enter / Esc Cancel";break;
    case Wireless:
      label(g,54,wifiStatus(),true);
      if(Net::online()){
        networkName(g,82,Net::ssid);
        snprintf(buf,sizeof buf,"IP %s   %d dBm",WiFi.localIP().toString().c_str(),int(WiFi.RSSI()));
        label(g,105,buf);
      }
      if(remote)label(g,157,"End SSH to change Wi-Fi settings.");
      else{
        for(int i=0;i<4;i++)label(g,136+i*25,wifiActions[i],wifiOpt==i);
        help="j/k Move   Enter Select   Esc Back";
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
      help="Enter Connect   / ? Find   dd Forget   q Back";break;
    case ForgetWifi:{
      Profiles::Wifi w{};
      if(Profiles::wifi.read(row,w))networkName(g,75,w.name);
      snprintf(buf,sizeof buf,"Forget Wi-Fi network #%d?",row+1);
      label(g,125,buf);
      if(Net::online() && !strcmp(w.name,Net::ssid))label(g,157,"This will disconnect Wi-Fi.");
      help="y Forget    n / Enter / Esc Cancel";break;
    }
    case Scan:label(g,90,"Scanning 2.4 GHz networks ...");break;
    case Networks:{
      label(g,48,"Wi-Fi networks                     dBm");
      int first=focus/8*8;
      for(int i=first;i<=nets+1 && i<first+8;i++){
        int y=73+(i-first)*22;
        if(i>=nets){label(g,y,i==nets?"+ Enter hidden SSID":"Scan again",i==focus);continue;}
        label(g,y,"",i==focus);
        if(i==focus)g->setDrawColor(0);
        g->setClipWindow(14,y-15,290,y+6);
        networkName(g,y,WiFi.SSID(i).c_str());g->setMaxClipWindow();
        snprintf(buf,sizeof buf,"%s %4d",WiFi.encryptionType(i)==WIFI_AUTH_OPEN?"open":"lock",int(WiFi.RSSI(i)));
        g->setFont(u8g2_font_8x13_tf);g->drawStr(305,y,buf);g->setDrawColor(1);
      }
      help="j/k Move   Enter Select   Esc Back";break;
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
      snprintf(buf,sizeof buf,"SSH accounts (%d/%d)   most recent first",Profiles::ssh.count,Profiles::ssh.capacity);
      label(g,46,buf);
      constexpr int vis=6;
      int total=Profiles::ssh.count;
      if(!total)label(g,92,"No saved logins. Press o to connect.");
      int first=0;
      if(row>=vis)first=row-vis+1;
      if(first+vis>total)first=total>vis?total-vis:0;
      for(int vi=0;vi<vis && first+vi<total;vi++){
        int i=first+vi;
        int y=72+vi*25;
        Profiles::Login t{};
        if(!Profiles::ssh.read(i,t))continue;
        if(t.alias[0])snprintf(buf,sizeof buf,"%-10.10s %.10s@%.20s",t.alias,t.user,t.host);
        else snprintf(buf,sizeof buf,"%.13s@%.24s:%u",t.user,t.host,t.port);
        label(g,y,buf,i==row);
      }
      if(!Net::online())label(g,230,"Offline. Esc to home, then F12 > Wi-Fi.");
      help=total?"Enter SSH  l Info  i Edit  o New  dd Del  / ?":"o New login   :key Device key   q Back";break;
    }
    case Details:case Forget:{
      Profiles::Login t{};
      if(!Profiles::ssh.read(row,t))break;
      if(page==Forget)snprintf(buf,sizeof buf,"Delete saved login #%d?",row+1);
      else snprintf(buf,sizeof buf,"Saved login #%d",row+1);
      label(g,45,buf,true);
      int y=68;
      if(t.alias[0]){snprintf(buf,sizeof buf,"Alias: %s",t.alias);label(g,y,buf);y+=20;}
      for(unsigned i=0;i<strlen(t.host);i+=44){
        snprintf(buf,sizeof buf,"%.44s",t.host+i);label(g,y,buf);y+=16;
      }
      snprintf(buf,sizeof buf,t.usesKey()?"Port %u    Auth SSH Key (Ed25519)":"Port %u    Password ********",t.port);
      label(g,y+6,buf);
      snprintf(buf,sizeof buf,"User %.40s",t.user);label(g,y+26,buf);
      label(g,192,"Host key / SHA256");label(g,212,t.finger+7);
      help=page==Forget?"y Delete   n / Enter / Esc Cancel":"Enter Connect   i Edit   dd Delete   Esc";
      break;
    }
    case KeyInfo:{
      if(!keyLoaded){
        label(g,70,"No device SSH key yet.",true);
        label(g,106,"Generate an Ed25519 key pair on this device.");
        label(g,132,"Private key stays encrypted in local NVS.");
        label(g,176,"Generate Ed25519 key",true);
        help="Enter Generate    Esc Back";break;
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
      g->drawStr(rx,178,"Enter Regenerate");
      g->drawStr(rx,202,"dd Delete key");
      help="Enter Regenerate   dd Delete   Esc Back";break;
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
      help="y Delete    n / Enter / Esc Cancel";break;
    case Address:{
      field(g,40,"Alias (optional, e.g. x5)",alias,focus==0);
      // Row 2: Server/IP (left) + Port (right)
      char hLine[45],pLine[45];
      unsigned hCol=host.window(hLine,false,32),pCol=port.window(pLine,false,9);
      g->setFont(u8g2_font_8x13_tf);
      g->drawStr(16,88,"Server / IP");
      g->drawFrame(12,93,276,24);if(focus==1)g->drawFrame(13,94,274,22);
      g->drawStr(20,109,hLine);if(focus==1)g->drawBox(20+8*hCol,111,8,2);
      g->drawStr(300,88,"Port");
      g->drawFrame(296,93,92,24);if(focus==2)g->drawFrame(297,94,90,22);
      g->drawStr(304,109,pLine);if(focus==2)g->drawBox(304+8*pCol,111,8,2);
      field(g,136,"Username",user,focus==3);
      label(g,196,useKeyAuth?"Auth: SSH Key (Ed25519)    < Left/Right >":
            "Auth: Password             < Left/Right >",focus==4);
      help="Tab Move   Left/Right Auth   Enter Go   Esc";break;
    }
    case Connecting:label(g,88,"Connecting to SSH server ...");break;
    case Verify:
      label(g,52,"Verify the server key before signing in.");
      snprintf(buf,sizeof buf,"%.37s:%u",host.text,parsePort(port.text));
      label(g,87,buf);
      label(g,121,"SHA256");
      label(g,146,(pendingSlot>=0 && sshSlots[pendingSlot].sess.remoteId>=0)?
                  Remote::fingerprint(sshSlots[pendingSlot].sess.remoteId)+7:"",true);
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
      label(g,46,diagActions[diagOpt],true);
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
      snprintf(buf,sizeof buf,"Login PTY request %u ms   BLE %s",
               fgSlot>=0?Remote::ptyMs(sshSlots[fgSlot].sess.remoteId):0u,shareRadio?"shared":"fast");
      label(g,169,buf);
      snprintf(buf,sizeof buf,"Free heap %u KiB   PSRAM %u KiB",
               unsigned(ESP.getFreeHeap()/1024),unsigned(ESP.getFreePsram()/1024));
      label(g,193,buf);
      snprintf(buf,sizeof buf,"Heap KiB  low %u  largest %u",unsigned(ESP.getMinFreeHeap()/1024),
               unsigned(ESP.getMaxAllocHeap()/1024));
      label(g,213,buf);
      snprintf(buf,sizeof buf,"SSH stack minimum free  %u B",Remote::stackSpare());
      label(g,232,buf);
      help="j/k Select   Enter Apply   Esc Resume";break;}
    case Closing:label(g,88,"Closing connection ...");break;
    case Disconnected:
      label(g,58,"SSH connection lost",true);
      snprintf(buf,sizeof buf,"%.18s @ %.20s:%u",user.text,host.text,parsePort(port.text));
      label(g,96,buf);
      label(g,128,message);
      label(g,176,"Enter   Reconnect (verify host key)");
      label(g,202,"Q / Esc     Return to SSH accounts");
      help="Enter Reconnect   q/Esc Accounts";break;
    case Help:{
      for(int i=0;i<helpVisible && helpScroll+i<helpCount();i++){
        int n=helpScroll+i;
        const char *ln=helpLine(n);
        bool heading=n<normalCount || n>=normalCount+int(CT::commands.count);
        label(g,46+i*22,ln,helpMatch>=0?n==helpMatch:(heading && *ln!=' '));
      }
      help="gg/G  ^F/^B  / ? n/N  :tutor  q Close";break;
    }
    case Notice:label(g,103,message);help="Enter / Esc   Back";break;
    case SdBrowser:{
      char hdr[52];
      if(!sdDir[0])snprintf(hdr,sizeof hdr,"/  (%u items%s)",unsigned(sdCount),sdTruncated?"+":"");
      else{
        size_t dl=strlen(sdDir);
        if(dl>28)snprintf(hdr,sizeof hdr,"/...%s/ (%u)",sdDir+(dl-25),unsigned(sdCount));
        else snprintf(hdr,sizeof hdr,"/%s/ (%u)",sdDir,unsigned(sdCount));
      }
      label(g,46,hdr);
      if(!sdCount){
        label(g,90,"(empty directory)");
      }else{
        constexpr int vis=8;
        int first=0;
        if(sdRow>=vis)first=sdRow-vis+1;
        if(first+vis>int(sdCount))first=int(sdCount)>vis?int(sdCount)-vis:0;
        for(int vi=0;vi<vis && first+vi<int(sdCount);++vi){
          int idx=first+vi;
          int y=70+vi*22;
          const auto &e=sdEntries[idx];
          if(e.isDir){
            snprintf(buf,sizeof buf,"%.40s/",e.name);
          }else if(e.size>=1024){
            snprintf(buf,sizeof buf,"%-36.36s %4uK",e.name,unsigned((e.size+512)/1024));
          }else{
            snprintf(buf,sizeof buf,"%-36.36s %4uB",e.name,unsigned(e.size));
          }
          label(g,y,buf,idx==sdRow);
        }
      }
      help="j/k  Enter Open  dd Del  / ? Find  ~ Home  q";break;
    }
    case SdViewer:{
      char hdr[52];
      unsigned pct=viewFileSize?unsigned((uint64_t(viewOffset)*100)/viewFileSize):100;
      size_t pl=strlen(viewPath);
      if(pl>34){
        snprintf(hdr,sizeof hdr,"/...%s %3u%%",viewPath+(pl-31),pct);
      }else{
        snprintf(hdr,sizeof hdr,"/%s %3u%%",viewPath,pct);
      }
      label(g,44,hdr,true);
      if(!viewFileSize){
        label(g,84,"(empty file)");
      }else{
        size_t cur=viewOffset;
        for(int i=0;i<ViewRows && cur<viewFileSize;++i){
          char line[ViewCols+1]{};
          bool ok=true;
          size_t next=viewLineStep(cur,line,sizeof line,ok);
          if(!ok){
            label(g,66+i*18,"[SD read error]");
            break;
          }
          label(g,66+i*18,line);
          if(next<=cur)break;
          cur=next;
        }
      }
      help="j/k gg/G  / ? Find  n/N  :source %  q Back";break;
    }
    case SdDeleteConfirm:{
      label(g,52,sdDeleteIsDir?"Delete empty folder?":"Delete file from SD card?",true);
      for(size_t offset=0;offset<strlen(sdDeletePath);offset+=44){
        snprintf(buf,sizeof buf,"%.44s",sdDeletePath+offset);
        label(g,88+int(offset/44)*22,buf);
      }
      label(g,214,sdDeleteIsDir?"Only empty directories can be deleted.":"This cannot be undone.");
      help="y Delete    n / Enter / Esc Cancel";break;
    }
    case BackupSavePage:{
      snprintf(buf,sizeof buf,"Encrypted backup (%s)",version);
      label(g,48,buf,true);
      size_t pl=strlen(backupPath);
      if(pl>40)snprintf(buf,sizeof buf,"/...%s",backupPath+(pl-37));
      else snprintf(buf,sizeof buf,"/%s",backupPath);
      label(g,76,buf);
      field(g,106,backupStep==0?"Set passphrase (min 4 chars)":"Confirm passphrase",secret,true,true);
      snprintf(buf,sizeof buf,"Wi-Fi %d  SSH %d  Key %s  PIN %s",
               Profiles::wifi.count,Profiles::ssh.count,
               Profiles::hasKey()?"Yes":"No",Profiles::hasPin()?"Yes":"No");
      label(g,188,buf);
      label(g,212,"AES-256-GCM encrypted. Safe across boards.");
      help="Enter Next   Ctrl+U Clear   Esc Cancel";break;
    }
    case BackupListPage:{
      snprintf(buf,sizeof buf,"Backups in ~/backups/ (%u)",unsigned(backupCount));
      label(g,46,buf);
      constexpr int vis=8;
      int first=0;
      if(backupRow>=vis)first=backupRow-vis+1;
      if(first+vis>int(backupCount))first=int(backupCount)>vis?int(backupCount)-vis:0;
      for(int vi=0;vi<vis && first+vi<int(backupCount);++vi){
        int idx=first+vi;
        int y=70+vi*22;
        const auto &e=sdEntries[idx];
        snprintf(buf,sizeof buf,"%-36.36s %4uB",e.name,unsigned(e.size));
        label(g,y,buf,idx==backupRow);
      }
      help="j/k  Enter Preview  dd Delete  / ? Find  q";break;
    }
    case BackupLoadPage:{
      snprintf(buf,sizeof buf,"Restore backup  (From FW: %s)",backupMeta.fwVersion[0]?backupMeta.fwVersion:"?");
      label(g,46,buf,true);
      size_t pl=strlen(backupPath);
      if(pl>40)snprintf(buf,sizeof buf,"/...%s",backupPath+(pl-37));
      else snprintf(buf,sizeof buf,"/%s",backupPath);
      label(g,74,buf);
      snprintf(buf,sizeof buf,"Wi-Fi %u  SSH %u  Key %s  PIN %s  fmt v%u",
               unsigned(backupMeta.wifiCount),unsigned(backupMeta.sshCount),
               backupMeta.hasKey?"Yes":"No",backupMeta.hasPin?"Yes":"No",
               unsigned(backupMeta.formatVer));
      label(g,98,buf);
      field(g,124,"Enter backup passphrase",secret,true,true);
      label(g,204,"Overwrites current device NVS settings.");
      help="Enter Restore   Ctrl+U Clear   Esc Cancel";break;
    }
    case ScriptConfirm:{
      label(g,46,"Confirm script execution",true);
      size_t pl=strlen(scriptPlan.path);
      if(pl>38)snprintf(buf,sizeof buf,"File: ~/...%s",scriptPlan.path+(pl-35));
      else snprintf(buf,sizeof buf,"File: ~/%s",scriptPlan.path);
      label(g,74,buf);
      int y=104;
      if(scriptPlan.hasSound){
        snprintf(buf,sizeof buf,"Sound -> %s (session only)",scriptPlan.soundOn?"On":"Off");
        label(g,y,buf);y+=24;
      }
      if(scriptPlan.hasSsh){
        snprintf(buf,sizeof buf,"SSH alias: %s",scriptPlan.target.alias);
        label(g,y,buf);y+=22;
        snprintf(buf,sizeof buf,"%.16s@%.20s:%u",scriptPlan.target.user,scriptPlan.target.host,scriptPlan.target.port);
        label(g,y,buf);y+=22;
        label(g,y,scriptPlan.target.usesKey()?"Auth: SSH Key (Ed25519)":"Auth: Saved password");
      }
      help="Y Run script    N / Esc Cancel";break;
    }
    default:break;
  }
  if(*hint && !cmdMode && !searching)label(g,248,hint);
  if(cmdMode || searching){
    char cline[45];
    unsigned col=(searching?searchField:cmdField).window(cline,false);
    g->drawBox(0,256,400,32);g->setDrawColor(0);
    g->setFont(u8g2_font_8x13B_tf);
    g->drawStr(10,277,searching?(reverseDraft?"?":"/"):":");
    g->setFont(u8g2_font_8x13_tf);
    g->drawStr(18,277,cline);
    g->drawBox(18+8*col,279,8,2);
    g->setDrawColor(1);
  }else{
    if(prefix.pending)help=prefix.pending=='d'?"d    d Delete   Esc Cancel":"g    g First   Esc Cancel";
    g->drawHLine(10,256,380);label(g,277,help);
  }
  g->drawBox(0,288,400,12);g->setDrawColor(0);
  g->setFont(u8g2_font_6x10_tf);g->drawStr(6,298,inputStatus());g->drawStr(284,298,wifiStatus());g->setDrawColor(1);
  g->sendBuffer();
}
}
