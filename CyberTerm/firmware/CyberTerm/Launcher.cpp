#include "TextRenderer.h"
#include "Display.h"
#include "HomeGrid.h"
#if CT_RLCD_42C
#include "MenuTouch.h"
#endif
#include "src/services/I18n.h"
#include "LauncherState.h"
#include "src/modules/Accounts.h"
#include "src/modules/Applications.h"
#include "src/command/LocalFeedback.h"
#include "src/services/Operation.h"
#include "src/services/Options.h"
#include "src/services/FileTask.h"
#include "src/services/DeviceAccess.h"
#include "DeviceLabel.h"
#include "src/services/Nodes.h"
#include "src/services/Completion.h"
#include "src/services/ShellRedirect.h"
#include "src/services/ShellV23.h"
#include "src/services/UsbExchange.h"

#include "src/services/Session.h"
#include "src/services/Buffers.h"
#include "src/services/Wireless.h"
#include "src/config/FeatureTable.h"
#if CT_FEATURE_PING
#include "src/services/Ping.h"
#endif
#if CT_FEATURE_SCP
#include "src/services/Scp.h"
#endif
#if CT_FEATURE_SSHD
#include "src/services/Sshd.h"
#include "src/services/RemoteAuth.h"
#include "src/services/RemoteShare.h"
#endif
#if CT_FEATURE_TUNNEL
#include "src/services/Tunnel.h"
#include "src/services/TunnelAuth.h"
#endif

#if defined(__GNUC__) || defined(__clang__)
#define CT_NOINLINE __attribute__((noinline))
#else
#define CT_NOINLINE
#endif

namespace Launcher {
using CT::Status;
using CT::Result;
using LocalOp=CT::Local;
static CT::Wireless wireless;
static CT::Operation scriptOp,fileOp;
#if CT_FEATURE_SSHD
static CT::RemoteAuth::UserKeyPreview remoteKeyPreview{};
#endif
static CT::Objects::Editor *editor;
static CT::Objects::FileTask *fileTask;
static CT::Shell::RedirectSink *redirSink=nullptr;
template<class T> static T *workspace();
template<class T> static void release(T *&p);
static int lastFgSlot=-1;
static CT::History::Mode historyMode=CT::History::Mode::Vi;
static void abortLocal();
#ifdef CT_EXTERNAL_ENDPOINTS
namespace D=CT::Devices;
static D::Transfer *deviceTask;
static void endDevice(Result r);
static void leaveDevices();
#endif
#if CT_RLCD_42C
namespace Touch=CT::MenuTouch;
static Touch::Gesture finger;
static Touch::Menu visibleMenu;
static Page paintedPage=Splash;
static uint32_t paintedTree,paintedCard;
#endif
namespace Grid=CT::HomeGrid;
static Page gridReturn=Home;
static Vi::Prefix prefix;
static int wifiOpt,btOpt,diagOpt;
static int infoScroll;
static int languageOpt;
static bool editingName;
static int formId=CT::Tree::Missing;
static Page introReturn=Home,addressReturn=Accounts,deleteReturn=Accounts,regenReturn=KeyInfo;
#if CT_FEATURE_SCP
static CT::Scp::Spec scpPendingSpec{};
static bool scpAwaitConfirm=false,scpProgress=false;
static uint32_t scpConfirmGen=0;
#endif
static int previousRow;
struct Search {
  char text[33]{};
  bool reverse=false;
};
static Search accountSearch,wifiSearch,dirSearch,backupSearch,helpSearch,fileSearch;
static bool reverseDraft;
static size_t sdDeleteSize;
static int helpMatch=-1;
static constexpr CT::I18n::TextId wifiActions[]={CT::I18n::TextId::ScanAndJoin,CT::I18n::TextId::SavedNetworks,CT::I18n::TextId::ResumeAutoConnect,CT::I18n::TextId::TurnOffUntilReboot};
static constexpr CT::I18n::TextId btActions[]={CT::I18n::TextId::ReconnectKeyboard,CT::I18n::TextId::ForgetAndPairNewKeyboard};
static constexpr CT::I18n::TextId diagActions[]={CT::I18n::TextId::ChangeWiFiLatency,CT::I18n::TextId::ChangeBleInterval,CT::I18n::TextId::DisconnectSession};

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
    if(fileOp.serial==id)return fileOp.result;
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
  return {Status::Unknown,CT_TEXT(UnknownOperation)};
}
size_t readPcFeedback(char *buf,size_t avail){
  if(!pc)return 0;
  return pcFeedback.drain(buf,avail);
}
static_assert(CT::Apps::find(CT::Apps::Type::Ssh)->limit==Remote::MaxSessions);
static Terminal *terminalFor(Page owner){
  switch(owner){
    case Cable:return localTerm;
    case Shell:return remote;
    case LocalShellPage:return shellTerm;
    default:return nullptr;
  }
}
static CT::Result perform(CT::Action action,const char *args);
static Result applyOption(const CT::Options::Change &change,CT::Origin source);
static CT::Context context(){
  return {page==PinUnlock || page==PinResetConfirm || page==StandbyPage,
          anySshActive(),pc,keyboardReady(),perform,applyOption,pcFeedback.protocol()};
}
static Result present(Result r){
  static char output[48];
  if(auto text=CT::LocalFeedback::message(r,output))hint=text;
  if(CT::LocalFeedback::errorTone(r.status))Sound::play(Sound::Error);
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
namespace T=CT::Tree;
namespace S=CT::Storage;
namespace O=CT::Objects;
namespace V=CT::Vfs;
using K=V::Kind;
namespace B=CT::Buffers;
static B::Window window;
static B::Ref settingsSource;
static bool shortcut=false;
static int savedOption;
static Page savedSettings=Settings;
static B::Access accessPolicy(){
  uint8_t blocked=pc || anySshActive()?0x80:0;
  for(int i=0;i<Remote::MaxSessions;++i)
    if(window.lookup(i+1).id && (!sshSlots[i].sess.isLive() || !sshSlots[i].term))blocked|=1u<<i;
  return {context().locked,false,blocked};
}
static void retireBuffer(unsigned id){
  auto ref=window.lookup(id);
  if(!ref.id)return;
  auto status=id<=4?window.disconnected(ref):window.close(ref,{},{});
  if(status==Status::Pending)window.released(ref);
}
static bool focusBuffer(unsigned id){
  auto access=accessPolicy();
  auto ref=window.lookup(id);
  if(ref.id)return window.select(ref,access)==Status::Ok;
  for(auto &def:CT::Apps::definitions)if(def.contains(id)){
    if(window.reserve(def.type,id,access,ref)!=Status::Pending)return false;
    if(window.commit(ref,window.front(),access)==Status::Ok)return true;
    window.abort(ref);
  }
  return false;
}
static K location=K::Root;
static V::Path shellPrevDir{};
static uint32_t mountedGeneration,mountedSerial;
// Only the visible namespace uses the legacy browser working fields.
struct Directory {
  K kind;
  int group=0, cursor=0, fileRow=0;
  char path[S::MaxPath]{};
  uint32_t generation=0,serial=0,revision=0;
  void capture(){
    kind=location;group=ctDir;cursor=row;fileRow=sdRow;
    if(kind==K::Connections && group){
      char full[T::Path]{};T::path(group,full);strlcpy(path,full,sizeof path);
    }else strlcpy(path,sdDir,sizeof path);
    generation=mountedGeneration;serial=mountedSerial;revision=T::revision;
  }
  void restore() const {
    location=kind;ctDir=group;row=cursor;sdRow=fileRow;
    if(kind==K::Connections && group && revision!=T::revision){
      char full[T::Path]{};
      if(!T::path(group,full) || strcmp(full,path)){ctDir=0;row=0;}
    }
    strlcpy(sdDir,kind==K::Connections?"":path,sizeof sdDir);
    mountedGeneration=generation;mountedSerial=serial;
  }
};
static Directory desktopDir{K::Root}, localDir{K::Home};
static bool usingLocalDir, draftOverflow, needsPrompt;
static uint32_t previousGeneration,previousSerial;
static void selectMount(K k){
  location=k;
  if(k!=K::Connections)ctDir=0;
  if(k!=K::Usb)usbDir[0]=0;
  if(k!=K::Sd && k!=K::Home)sdDir[0]=0;
  else{mountedGeneration=S::generation;mountedSerial=S::cardSerial();}
}
static uint32_t deleteOrder,deleteRevision,deleteMedium;
static uint32_t backupMedium,viewMedium,scriptMedium,scriptRevision;
static uint64_t deleteStamp;
static bool staleCard();
static int deleteId,groupEdit;
static uint8_t ctIds[T::Up];
static int ctCount,listedDir=-1,sessionRow;
static uint32_t listedRevision,groupRevision;
static int viewerSteps;
static Page sessionReturn=Home;
static B::Ref sessionIds[B::Window::Capacity];
static int sessionCount;
static void refreshSessions(){
  auto keep=sessionRow>=0 && sessionRow<sessionCount?sessionIds[sessionRow]:B::Ref{};
  sessionCount=0;
  for(unsigned id=1;id<=B::Window::Capacity;++id){
    auto ref=window.lookup(id);
    if(!ref.id)continue;
    if(ref==keep)sessionRow=sessionCount;
    sessionIds[sessionCount++]=ref;
  }
  sessionRow=Vi::clamp(sessionRow,sessionCount);
}
static int selectedId(){
  return row>=0 && row<ctCount?ctIds[row]:T::Missing;
}
static void refreshCt(int select=-1){
  bool changed=listedDir!=ctDir;
  if(!changed && select<0)select=selectedId();
  ctCount=T::list(ctDir,ctIds);
  listedRevision=T::revision;listedDir=ctDir;
  row=Vi::clamp(changed?int(ctDir!=0):row,ctCount);
  for(int i=0;i<ctCount;i++)if(ctIds[i]==select)row=i;
}
static void ensureList(){
  if(page==Accounts && (listedDir!=ctDir || listedRevision!=T::revision))refreshCt();
  // Keep a stable snapshot until the picker is reopened. Never retarget Enter.
}
static char deletePath[T::Path];
static bool sdContext(){return location==K::Sd || (location==K::Home && *sdDir);}
static const char *cwd(){
  static V::Path full;
  const char *root=V::mount(location).path;
  if(sdContext() && *sdDir)snprintf(full,sizeof full,"%s/%s",root,location==K::Home?sdDir+10:sdDir);
  else if(location==K::Usb && *usbDir)snprintf(full,sizeof full,"%s/%s",root,usbDir);
  else if(location==K::Connections && ctDir){
    char path[T::Path];
    if(!T::path(ctDir,path)){ctDir=0;return root;}
    snprintf(full,sizeof full,"%s%s",root,path);
  }else return root;
  return full;
}
static const char *shortPath(int cells){
  const char *s=cwd(),*tail=s;
  int n=0;
  while(*tail)n+=CT::Text::next(tail)>=128?2:1;
  if(n<=cells)return s;
  while(n>cells-4)n-=CT::Text::next(s)>=128?2:1;
  static char clipped[V::Capacity+6];
  snprintf(clipped,sizeof clipped,"/...%s",s);
  return clipped;
}
static bool inputOverflow;
static void releaseScan(){
  local(LocalOp::ReleaseScan,[]{WiFi.scanDelete();return true;});
}

bool pcMode(){return pc;}
bool inStandby(){return page==StandbyPage;}
const char *inputStatus(){
  if(!pc)return keyboardStatus();
  return pcFeedback.protocol()?CT_TEXT(PcProtocol):CT_TEXT(PcKeys);
}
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

static Result applyOption(const CT::Options::Change &change,CT::Origin source){
  using CT::Options::Key;
  const bool write=change.value!=CT::Options::Query;
  const bool persist=source!=CT::Origin::Script;
  const auto value=uint8_t(change.value);
  static char summary[96];
  auto style=[](){return stbStyle?"blank":"clock";};
  switch(change.key){
    case Key::Summary:
      snprintf(summary,sizeof summary,"idle=%u standby=%s %s language=%s hostname=%s",
               unsigned(idleMin),style(),Sound::isEnabled()?"sound":"nosound",
               CT::I18n::locale(CT::I18n::language()),CT::Identity::name());
      break;
    case Key::Idle:
      if(write){
        if(persist && (!Profiles::ready ||
           (Profiles::idleMinutes()!=value && !Profiles::saveIdleMinutes(value))))
          return {Status::Failed,CT_TEXT(TimeoutNotSaved)};
        idleMin=value;
      }
      snprintf(summary,sizeof summary,"idle=%u",unsigned(idleMin));
      break;
    case Key::Standby:
      if(write){
        if(persist && (!Profiles::ready ||
           (Profiles::standbyStyle()!=value && !Profiles::saveStandbyStyle(value))))
          return {Status::Failed,CT_TEXT(StandbyStyleNotSaved)};
        stbStyle=value;
      }
      snprintf(summary,sizeof summary,"standby=%s",style());
      break;
    case Key::WifiMode:
    case Key::BleMode:
      if(!remote || fgSlot<0 || !sshSlots[fgSlot].sess.isLive())
        return {Status::Denied,CT_TEXT(NoActiveSshSession)};
      if(change.key==Key::WifiMode){
        if(write){
          wifiLatency(value);
          if(fastWifi!=bool(value))return {Status::Failed,CT_TEXT(ModeFailed)};
        }
        return {Status::Ok,fastWifi?"wifimode=fast":"wifimode=save"};
      }
      if(write){
        shareRadio=value;
        keyboardShareRadio(shareRadio);
        resetTiming();
      }
      return {Status::Ok,shareRadio?"blemode=shared":"blemode=fast"};
    default:return {Status::Invalid,CT_TEXT(UsageSet)};
  }
  return {Status::Ok,summary};
}

static void menuOption(CT::Options::Key key,int value){
  Result r=CT::commands.submit(LocalOp::SetOption,context(),[&]{
    return applyOption({key,value},CT::Origin::Menu);
  });
  if(r.ok())Sound::play(Sound::Confirm);
  else present(r);
}


void begin(VTermAllocatorFunctions *a){
  selectMount(K::Root);
  shellPrevDir[0]=0;
  lastFgSlot=-1;
  allocator=a;port.set("22");Profiles::begin();CT::Identity::init();
  Sound::begin(Profiles::soundEnabled());
  idleMin=Profiles::idleMinutes();stbStyle=Profiles::standbyStyle();
  Battery::begin();since=millis();lastActivity=since;
  CT::History::begin(since);
#if CT_FEATURE_SSHD
  CT::Sshd::begin();
#endif
#if CT_FEATURE_TUNNEL
  CT::Tunnel::begin();
#endif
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
static CT::History::Target historyTarget{};
static Page historyReturn=Home,rebootReturn=Home;
static void go(Page p);
static void enterStandby(Page ret){
#if CT_FEATURE_TUNNEL
  CT::Tunnel::onLockOrStandby();
#endif
#if CT_FEATURE_SSHD
  if(!CT::Tunnel::isRunning())CT::Sshd::onLockOrStandby(false);
  if(ret==RemoteConfirmPage){remoteConfirm=RemoteConfirmKind::None;ret=remoteReturn;}
#endif
  if(redirSink)release(redirSink);
  if(ret==Forget)ret=deleteReturn;
  if(ret==SdDeleteConfirm)ret=sdDeleteReturn;
  if(ret==HistoryConfirm)ret=historyReturn;
  if(ret==RebootConfirm)ret=rebootReturn;
  if(ret==BackupSavePage || ret==BackupLoadPage)ret=backupReturn;
  if(ret==ScriptConfirm){scriptPlan.clear();scriptOp.update(scriptOp.serial,Status::Cancelled);ret=scriptReturn;}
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
static unsigned pinLockRemaining(){
  if(pinLockUntil && int32_t(millis()-pinLockUntil)<0)
    return unsigned(pinLockUntil-millis()+999)/1000;
  return 0;
}
static bool recordPinFailure(){
  ++pinFails;
  if(pinFails>=3){
    static constexpr uint32_t backoffSec[]={5,15,30,60};
    int bi=pinFails-3;if(bi>3)bi=3;
    pinLockUntil=millis()+backoffSec[bi]*1000u;
    return true;
  }
  return false;
}
static void clearPinFailure(){pinFails=0;pinLockUntil=0;}
static void emitPcPinPrompt(){
  if(!pc)return;
  unsigned rem=pinLockRemaining();
  if(rem){
    char msg[48];
    snprintf(msg,sizeof msg,"ERROR Locked, retry in %us\r\n",rem);
    pcFeedback.emitRaw(msg);
  }else{
    pcFeedback.emitRaw("PIN: ");
  }
}
static void startPinLock(Page target){
#if CT_FEATURE_TUNNEL
  CT::Tunnel::onLockOrStandby();
#endif
#if CT_FEATURE_SSHD
  if(!CT::Tunnel::isRunning())CT::Sshd::onLockOrStandby(false);
  if(target==RemoteConfirmPage){remoteConfirm=RemoteConfirmKind::None;target=remoteReturn;}
#endif
  if(redirSink)release(redirSink);
  pcFeedback.clear();
  if(target==Forget)target=deleteReturn;
  if(target==SdDeleteConfirm)target=sdDeleteReturn;
  if(target==HistoryConfirm)target=historyReturn;
  if(target==RebootConfirm)target=rebootReturn;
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
  Terminal *t=terminalFor(page);
  if(!t || !t->inScrollMode())return false;
  if(prefix.count)snprintf(buf,len,"%u",prefix.count);
  else if(prefix.pending){
    snprintf(buf,len,CT_TEXT(ScrollPending),prefix.pending);
  }else if(scrollSearching){
    snprintf(buf,len,"%c%s_",reverseDraft?'?':'/',searchField.text);
  }else if(*hint){
    snprintf(buf,len,CT_TEXT(ScrollHint),hint);
  }else if(t->searchQuery()[0]){
    snprintf(buf,len,CT_TEXT(ScrollSearch),t->scrollOffset(),t->scrollTotal(),t->searchOlder?'?':'/',
             t->searchQuery(),t->searchPos(),t->searchCount());
  }else{
    snprintf(buf,len,CT_TEXT(ScrollKeys),t->scrollOffset(),t->scrollTotal());
  }
  return true;
}
View view(){return page==Cable?Usb:page==Shell?Ssh:(page==LocalShellPage && shellTerm)?LocalShell:Local;}
Terminal &shell(){return (page==LocalShellPage && shellTerm)?*shellTerm:*remote;}
bool needsDraw(){bool value=redraw;redraw=false;return value;}
static CT::Storage::Error loadSdDir(const char *relDir);
static CT::Storage::Error loadBackupEntries();
static Page listingOwner=Home;
static CT::Completion::Matches *candidates;
static bool tabPending;
static void resetCompletion();
static void shellRedrawInput();
static void shellWriteLn(const char *s);
static void switchDirectory(bool local){
  if(usingLocalDir==local)return;
  (usingLocalDir?localDir:desktopDir).capture();
  (local?localDir:desktopDir).restore();
  usingLocalDir=local;
  listedDir=-1;listingOwner=Home;
}
static void go(Page p){
  if(p==Home || p==Settings || p==MoreSettings)gridReturn=Home;
#if CT_RLCD_42C
  finger.cancel();paintedPage=Splash;
#endif
  if(window.front().id==7 && !shortcut && (p==Home || p==LocalShellPage || p==Shell || p==Cable || p==Sessions)){
    savedOption=option;
    switch(page){
      case Settings:case MoreSettings:case PowerSettings:case Info:case Bluetooth:case Wireless:
        savedSettings=page;break;
      default:break;
    }
  }
  if(page==LocalShellPage && p!=page){
    draftOverflow=inputOverflow;
    // Never retain an accidentally typed passwd argument as a resumable draft.
    const char *line=shellField.text;
    while(*line==' ')++line;
    if(!strncmp(line,"passwd ",7)){
      Profiles::wipe(&shellField,sizeof shellField);
      shellHistPos=-1;draftOverflow=false;
      shellRedrawInput();
    }
  }
  if(p==LocalShellPage && !shellTerm)p=Home;
  bool lostLocal=false;
  if(p==LocalShellPage){
    if(!usingLocalDir){
      switchDirectory(true);
      lostLocal=staleCard();
      if(lostLocal){
        selectMount(location==K::Home?K::Home:K::Mnt);sdDir[0]=0;
        shellPrevDir[0]=0;shellField.clear();shellHistPos=-1;
        draftOverflow=inputOverflow=false;
      }
    }
    if(page!=p)inputOverflow=draftOverflow;
  }else if(p==Home || p==Accounts || p==SdBrowser || p==Shell || p==Cable){
    switchDirectory(false);
  }
  if(p==Home || p==Accounts || p==SdBrowser)window.select(window.lookup(5),{});
  if(p==LocalShellPage && shellTerm)window.select(window.lookup(6),{});
  if(p==Cable){
    // Only a previously published TTY can be resumed after unlock.
    bool allowed=context().locked
      ?window.select(window.lookup(8),{false,false,accessPolicy().blocked})==Status::Ok
      :focusBuffer(8);
    if(!allowed){p=Home;window.select(window.lookup(5),{});}
  }
  if(p==Shell){
    if(fgSlot<0 || !sshSlots[fgSlot].sess.isLive() || !sshSlots[fgSlot].term){
      p=Home;window.select(window.lookup(5),{});
    }else focusBuffer(fgSlot+1);
  }
  if(p==Settings && !shortcut && window.lookup(7).id)window.select(window.lookup(7),{});
  if(p==Home || p==Shell || p==LocalShellPage || p==Cable || p==Accounts || p==SdBrowser){
    if(page==Settings && !shortcut && window.lookup(7).id)savedOption=option;
    shortcut=false;
  }
  bool lostDirectory=(p==SdBrowser || p==Accounts) && staleCard();
  if(lostDirectory){selectMount(K::Root);p=Home;}
  if(p==PinUnlock){
    CT::History::clearVolatile();
    Profiles::wipe(&shellField,sizeof shellField);shellHistPos=-1;
    inputOverflow=draftOverflow=false;
  }
  resetCompletion();
  if(page==LocalShellPage && p!=page)abortLocal();
  Terminal::inputChanged();
  editingName=false;
  // Both pickers use the same fixed-size listing. A nested command may have
  // replaced it. Re-read the proper directory before restoring its cursor.
  if(p==Accounts)selectMount(K::Connections);
  if(p==SdBrowser && !sdContext())p=Home;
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
  viewerSteps=0;
  if(p==Accounts)refreshCt();
  if(p==SavedWifi)row=Vi::clamp(row,Profiles::wifi.count);
  if(pc && (p==Forget || p==ForgetWifi || p==SdDeleteConfirm || p==ForgetKey)){
    if(pcFeedback.protocol())pcFeedback.emitRaw("Check item on device. y deletes, Esc cancels.\r\n");
    else pcFeedback.emitStatus({Status::Confirm,CT_TEXT(ConfirmDeleteOnDevice)});
  }
  if(p==BackupLoadPage || p==BackupSavePage)backupMedium=S::generation;
  if(p==PinUnlock && shellTerm){
    delete shellTerm;shellTerm=nullptr;
    retireBuffer(6);shellStarted=false;
    shellPrevDir[0]=0;
    switchDirectory(false);
  }
  page=p;since=millis();hint=lostDirectory || lostLocal?CT_TEXT(MountLost):"";redraw=true;
  if(lostLocal){
    shellWriteLn(hint);
    needsPrompt=true;
  }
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
static B::Ref keyRecipient;
static void installDeviceKey(){
  if(!remote)return;
  if(keyCmdOff<keyCmdLen){hint=CT_TEXT(SshBusy);return;}
  Profiles::DeviceKey dk{};
  if(!Profiles::readKey(dk)){
    if(!local(LocalOp::CreateKey,createDeviceKey) || !Profiles::readKey(dk)){
      hint=CT_TEXT(CouldNotCreateSshKey);Sound::play(Sound::Error);return;
    }
  }
  if(!safePubKey(dk.pub)){hint=CT_TEXT(InvalidSshPublicKey);Sound::play(Sound::Error);return;}
  int n=snprintf(keyCmd,sizeof keyCmd,
    "mkdir -p ~/.ssh && chmod 700 ~/.ssh && K='%s' && "
    "(grep -qxF \"$K\" ~/.ssh/authorized_keys 2>/dev/null || "
    "printf '%%s\\n' \"$K\" >> ~/.ssh/authorized_keys) && "
    "chmod 600 ~/.ssh/authorized_keys && echo KEY_OK\r",dk.pub);
  if(n<=0 || size_t(n)>=sizeof keyCmd){
    keyCmdOff=keyCmdLen=0;hint=CT_TEXT(KeyCommandTooLong);Sound::play(Sound::Error);return;
  }
  keyRecipient=window.lookup(fgSlot+1);
  keyCmdOff=0;keyCmdLen=size_t(n);
  // Upgrade matching saved account to key auth so future logins need no password.
  unsigned number=parsePort(port.text);
  int idx=sshSlots[fgSlot].sess.temporary()?-1:Profiles::selected(alias.text,host.text,number,user.text);
  Profiles::Login rec{};
  if(idx>=0 && Profiles::ssh.read(idx,rec) && !rec.usesKey()){
    strlcpy(rec.password,Profiles::Login::KeyMarker,sizeof rec.password);
    Profiles::ssh.put(idx,rec);
  }
  if(!sshSlots[fgSlot].sess.temporary())useKeyAuth=true;
  Sound::play(Sound::Confirm);
  go(Shell);
}
static void setFields(const Profiles::Login &t);
static Result openLocalShell(bool promptNow=true);
static void shellWrite(const char *s);
static void shellPrompt();
static Result stopSlot(int idx,Status reason=Status::Cancelled){
  if(idx<0 || idx>=Remote::MaxSessions || sshSlots[idx].sess.isIdle())return {Status::Cancelled};
  auto &sl=sshSlots[idx];
  sl.userStopped=true;
  if(keyRecipient.id==idx+1)keyCmdOff=keyCmdLen=0;
  Result r=CT::commands.submit(LocalOp::CancelSsh,context(),[&]{return sl.sess.cancel(reason,millis());});
  if((idx==pendingSlot || (idx==fgSlot && window.front().id==idx+1 && (page==Shell || page==Leave || page==Settings))) &&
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
static void shellDataWriteLn(const char *s);
static bool switchToSlot(int idx){
  if(idx<0 || idx>=Remote::MaxSessions || !sshSlots[idx].sess.isLive() || !sshSlots[idx].term)
    return false;
  if(fgSlot>=0 && fgSlot!=idx && sshSlots[fgSlot].sess.isLive())prevSlot=fgSlot;
  fgSlot=idx;
  lastFgSlot=idx;
  syncFgRemote();
  if(!sshSlots[idx].sess.temporary())setFields(sshSlots[idx].meta);
  remote->markAllDirty();
  scrollBarDirty=true;
  Sound::play(Sound::Confirm);
  go(Shell);
  return true;
}
static Result backgroundCurrent(){
  if(fgSlot<0 || !sshSlots[fgSlot].sess.isLive() || (!shellActive && window.front().id!=fgSlot+1))
    return {Status::Denied,CT_TEXT(NoActiveSshSession)};
  int sid=fgSlot+1;
  Result r=openLocalShell(false);
  if(!r.ok())return r;
  lastFgSlot=sid-1;
  char msg[48];
  snprintf(msg,sizeof msg,CT_TEXT(SessionInBackground),sid);
  shellWriteLn(msg);
  if(!shellActive || pcFeedback.protocol()){
    if(*shellField.text)shellRedrawInput();else shellPrompt();
  }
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
  bool valid=!req.deploy || (req.target>=0 && req.target<Remote::MaxSessions &&
                             sshSlots[req.target].sess.isLive() && sshSlots[req.target].term);
  for(int i=0;i<Remote::MaxSessions;i++){
    if(req.target>=0 && i!=req.target)continue;
    auto &s=sshSlots[i].sess;
    if(req.ids[i]!=(s.isIdle()?0:s.login.serial))valid=false;
  }
  Page ret=req.from;
  if((ret==Shell || ret==Leave) && !remote)ret=Home;
  go(ret);
  const char *status=CT_TEXT(Cancelled);
  if(accept && !valid)status=CT_TEXT(SessionChangedTryAgain);
  else if(accept && req.deploy){
    if(req.target!=fgSlot){
      prevSlot=fgSlot;fgSlot=req.target;syncFgRemote();
    }
    if(!sshSlots[fgSlot].sess.temporary())setFields(sshSlots[fgSlot].meta);
    installDeviceKey();
    if(page==Shell)return;
    status=hint;
  }else if(accept){
    if(req.target<0)stopAll();
    else stopSlot(req.target);
    status=CT_TEXT(ClosingSsh);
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
  if(inlineShell)shellDataWriteLn(CT_TEXT(SessionColumns));
  for(int i=0;i<Remote::MaxSessions;++i){
    const auto &sl=sshSlots[i];
    bool live=sl.sess.isLive() && sl.term;
    bool busy=!sl.sess.isIdle() && !live;
    if(!live && !busy && !sl.disconnected)continue;
    ++shownCount;
    const char *st=live?(window.front().id==i+1?"FG":"BG"):(busy?"..":"X ");
    const char *labelName=sl.meta.alias[0]?sl.meta.alias:sl.meta.host;
    if(inlineShell){
      char line[64];
      if(sl.meta.alias[0])
        snprintf(line,sizeof line," %d  %s  %-10.10s %.10s@%.14s:%u",
                 i+1,st,sl.meta.alias,sl.meta.user,sl.meta.host,sl.meta.port);
      else
        snprintf(line,sizeof line," %d  %s  %.14s@%.20s:%u",
                 i+1,st,sl.meta.user,sl.meta.host,sl.meta.port);
      shellDataWriteLn(line);
    }else if(pos+12<sizeof summary){
      pos+=size_t(snprintf(summary+pos,sizeof summary-pos," #%d%s%.8s",
                           i+1,(live && window.front().id==i+1)?"*":(sl.disconnected?"x":""),labelName));
    }
  }
  if(!shownCount){
    if(inlineShell)shellDataWriteLn(CT_TEXT(NoSessions));
    return {Status::Ok,CT_TEXT(NoActiveSshSessions)};
  }
  return inlineShell?Result{}:Result{Status::Ok,summary};
}
static Result connect(const Profiles::Login *direct=nullptr){
  if(pendingSlot>=0)return {Status::Busy,CT_TEXT(SshHandshakeInProgress)};
  int slotIdx=-1;
  for(int i=0;i<Remote::MaxSessions;++i){
    if(sshSlots[i].sess.isIdle() && !sshSlots[i].term && !sshSlots[i].disconnected){slotIdx=i;break;}
  }
  if(slotIdx<0){
    for(int i=0;i<Remote::MaxSessions;++i){
      if(sshSlots[i].sess.isIdle() && !sshSlots[i].term){slotIdx=i;break;}
    }
  }
  if(slotIdx<0)return {Status::Busy,CT_TEXT(MaxSshSessionsReached)};
  const char *hostname=direct?direct->host:host.text;
  const char *username=direct?direct->user:user.text;
  const char *name=direct?"":alias.text;
  bool keyAuth=direct?direct->usesKey():useKeyAuth;
  if(!Profiles::validAlias(name)){focus=0;hint=CT_TEXT(AliasRules);return {Status::Invalid,hint};}
  if(!validHost(hostname)){focus=1;hint=CT_TEXT(EnterAHostnameOrIpvAddress);return {Status::Invalid,hint};}
  unsigned number=direct?direct->port:parsePort(port.text);
  if(!number){focus=2;hint=CT_TEXT(PortRange);return {Status::Invalid,hint};}
  if(!*username || strchr(username,' ')){focus=3;hint=CT_TEXT(EnterAUsernameWithoutSpaces);return {Status::Invalid,hint};}
  if(*name){
    int existing=Profiles::accountByAlias(alias.text);
    int self=Profiles::account(host.text,number,user.text);
    if(existing>=0){
      Profiles::Login saved{};
      if(page==Address && formId!=T::Missing)self=T::accountIndex(formId);
      else if(Profiles::ssh.read(existing,saved) && saved.port==number &&
              !strcasecmp(host.text,saved.host) && !strcmp(user.text,saved.user))self=existing;
    }
    int dir=self<0?ctDir:T::parent(T::leaf(Profiles::ssh.slot(self)));
    if(T::group(T::resolve(dir,alias.text)))return {Status::Invalid,CT_TEXT(AlreadyExists)};
    if(existing>=0 && existing!=self){focus=0;hint=CT_TEXT(AliasAlreadyUsedByAnotherAccount);return {Status::Invalid,hint};}
  }
  if(keyAuth && !Profiles::hasKey()){focus=4;hint=CT_TEXT(CreateDeviceKeyFirst);return {Status::Invalid,hint};}
  if(!Net::online()){notice(CT_TEXT(ConnectWifiFirst),Accounts);return {Status::Denied};}
  if(ESP.getFreePsram()<256*1024){notice(CT_TEXT(NotEnoughSshMemory),Accounts);return {Status::Failed};}
#ifdef ARDUINO_ARCH_ESP32
  if(onlineCount()>0 && ESP.getFreeHeap()<24*1024){
    notice(CT_TEXT(SshLowSram),Accounts);
    return {Status::Failed,CT_TEXT(SshLowSram)};
  }
#endif
  wifiLatency(true);
  auto &sl=sshSlots[slotIdx];
  sl.userStopped=false;sl.disconnected=false;sl.disconnectMsg="";
  memset(&sl.meta,0,sizeof sl.meta);
  strlcpy(sl.meta.host,hostname,sizeof sl.meta.host);
  strlcpy(sl.meta.user,username,sizeof sl.meta.user);
  strlcpy(sl.meta.alias,name,sizeof sl.meta.alias);
  sl.meta.port=uint16_t(number);
  if(keyAuth)strlcpy(sl.meta.password,Profiles::Login::KeyMarker,sizeof sl.meta.password);
  using Source=CT::Session::Source;
  auto source=direct?Source::Temporary:useSaved?Source::Saved:Source::Form;
  sl.sess.parent=direct?T::Root:ctDir;
  sl.sess.allowUpdate=!direct && !anySshActive();
  Result r=sl.sess.start(sl.meta,source,millis());
  if(source==Source::Form && page==Address && r.status==Status::Pending)sl.sess.target=formId;
  if(r.status!=Status::Pending){
    Profiles::wipe(&sl.meta,sizeof sl.meta);
    if(!anySshActive())wifiLatency(false);
    notice(r.message,Accounts);
    return r;
  }
  pendingSlot=slotIdx;
  Sound::play(Sound::Confirm);
  go(Connecting);
  return r;
}
static void pcSyncShellView();
static bool switchPcMode(bool enable,PcOutput output){
  if(enable==pc || page==StandbyPage)return false;
  resetCompletion();
  // Entry is allowed from Home, Tutor, PinUnlock, or an idle non-secret Local Shell.
  bool allowShell=page==LocalShellPage && !shellPasswd.active() && !(editor && editor->mask);
  if(enable && ((page!=Home && page!=TutorPage && page!=PinUnlock && page!=PinResetConfirm && !allowShell) ||
                anySshActive()))return false;
#ifdef CT_EXTERNAL_ENDPOINTS
  if(page==LocalShellPage)leaveDevices();
#endif
  if(enable)retireBuffer(8);
  pc=enable;
  prefix.reset();Tutor::prefix.reset();searching=scrollSearching=false;searchField.clear();
  pcFeedback.begin(enable && output==PcOutput::Protocol);
  if(scriptPlan.valid){
    scriptPlan.clear();
    scriptSshOp=0;
    scriptOp.update(scriptOp.serial,Status::Cancelled,CT_TEXT(Cancelled));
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
    Page target=(page==TutorPage || page==LocalShellPage)?page:Home;
    startPinLock(target);
  }else if(page==LocalShellPage){
    // Disconnecting PC never kills a BLE-continuable Shell; scrub active secret input.
    if(!pc){
      if(shellPasswd.active()){
        shellPasswd.clear();shellWriteLn(CT_TEXT(Cancelled));shellPrompt();
      }else if(editor && editor->mask){
        editor->cancel();shellWrite("^C\r\n");shellWrite("ed> ");
      }
    }else if(!pcFeedback.protocol()){
      pcSyncShellView();
    }
    redraw=true;
  }else{
    if(page==Scan || page==Joining){wireless.cancel();Net::idle();}
    if(page==Networks)releaseScan();
    go(page==TutorPage?TutorPage:Home);
  }
  return true;
}
static bool ownsShellInput(){
#ifdef CT_EXTERNAL_ENDPOINTS
  if(deviceTask)return true;
#endif
  return editor || fileTask || redirSink || shellPager.active() || shellPasswd.active();
}
static bool foregroundBusy(){
  if(anySshActive() || ownsShellInput())return true;
#if CT_FEATURE_PING
  if(CT::Ping::active())return true;
#endif
#if CT_FEATURE_SCP
  if(CT::Scp::active() || scpAwaitConfirm)return true;
#endif
  return false;
}
bool canAutoSwitchInput(){
  return page==Home && !cmdMode && !searching && !editingName && !foregroundBusy();
}
bool setPcMode(bool enable,PcOutput output){
  return local(LocalOp::PcMode,[=]{return switchPcMode(enable,output);});
}
static constexpr int ViewCols=46,ViewRows=10;
static CT::Storage::Error loadSdDir(const char *relDir){
  char selected[S::MaxName]{};
  bool restore=listingOwner==SdBrowser && !strcmp(relDir,sdDir) && sdRow>=0 && sdRow<int(sdCount);
  bool wasDir=restore && sdEntries[sdRow].isDir;
  if(restore)strlcpy(selected,sdEntries[sdRow].name,sizeof selected);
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
  if(restore)for(int i=0;i<int(sdCount);i++)
    if(sdEntries[i].isDir==wasDir && !strcmp(selected,sdEntries[i].name))sdRow=i;
  if(sdRow>=int(sdCount))sdRow=sdCount?int(sdCount)-1:(*sdDir?-1:0);
  if(!*sdDir && sdRow<0)sdRow=0;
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
  if(viewMedium!=S::generation)return false;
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
  viewMedium=S::generation;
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
static void shellDataWrite(const char *s,size_t n){
  if(!s || !n)return;
  if(redirSink && !redirSink->awaitingConfirm){
    redirSink->writeRaw(s,n);
    return;
  }
  char chunk[128];
  size_t out=0;
  for(size_t i=0;i<n;++i){
    char c=s[i];
    if(c=='\r' && i+1<n && s[i+1]=='\n')continue;
    if(out+2>=sizeof chunk){
      chunk[out]=0;shellWrite(chunk);out=0;
    }
    if(c=='\n'){chunk[out++]='\r';chunk[out++]='\n';}
    else chunk[out++]=c;
  }
  if(out){chunk[out]=0;shellWrite(chunk);}
}
static void shellDataWriteStr(const char *s){
  if(s && *s)shellDataWrite(s,strlen(s));
}
static void shellDataWriteLn(const char *s){
  if(redirSink && !redirSink->awaitingConfirm){
    redirSink->writeLn(s);
    return;
  }
  if(s && *s)shellDataWrite(s,strlen(s));
  shellWrite("\r\n");
}
static int displayWidth(const char *s){
  int n=0;
  while(*s)n+=CT::Text::next(s)>=128?2:1;
  return n;
}
static const char *shellPromptPath(int maxCells){
  const char *full=cwd();
  static char mapped[V::Capacity+4];
  if(!strcmp(full,"/home"))strlcpy(mapped,"~",sizeof mapped);
  else if(!strncmp(full,"/home/",6))snprintf(mapped,sizeof mapped,"~/%s",full+6);
  else strlcpy(mapped,full,sizeof mapped);
  if(displayWidth(mapped)<=maxCells)return mapped;
  const char *slash=strrchr(mapped,'/');
  const char *base=slash?slash+1:mapped;
  int baseW=displayWidth(base);
  static char clipped[64];
  if(4+baseW<=maxCells){
    snprintf(clipped,sizeof clipped,".../%s",base);
    return clipped;
  }
  const char *tail=base;
  int w=baseW;
  while(*tail && w>maxCells-4)w-=CT::Text::next(tail)>=128?2:1;
  snprintf(clipped,sizeof clipped,".../%s",tail);
  return clipped;
}
static const char *prompt(){
  static char text[64];
  snprintf(text,sizeof text,"%s> ",shellPromptPath(14));
  return text;
}
static void shellPrompt(){
  needsPrompt=false;
  shellVisRows=1;
  shellCursorRow=0;
  shellWrite(prompt());
}
static void shellFinishInput(){
  if(shellTerm && shellVisRows>1 && shellCursorRow+1<shellVisRows){
    char seq[16];
    int n=snprintf(seq,sizeof seq,"\x1b[%uB",unsigned(shellVisRows-1-shellCursorRow));
    if(n>0)shellTerm->receive(seq,n);
  }
  shellVisRows=1;
  shellCursorRow=0;
}
static void shellMeasure(const char *pfx,const char *text,unsigned bytePos,int cols,
                         int &curRow,int &curCol,int &endRow,int &endCol){
  int row=0,col=0;
  auto step=[&](uint32_t cp){
    int w=cp>=128?2:1;
    if(col>=cols){++row;col=0;}
    if(w==2 && col+2>cols){++row;col=0;}
    col+=w;
  };
  const char *p=pfx?pfx:"";
  while(*p)step(CT::Text::next(p));
  const char *t=text?text:"";
  const char *q=t;
  bool found=false;
  while(*q){
    if(!found && size_t(q-t)>=bytePos){
      curRow=row;curCol=col;
      if(curCol>=cols){++curRow;curCol=0;}
      found=true;
    }
    step(CT::Text::next(q));
  }
  if(!found){
    curRow=row;curCol=col;
    if(curCol>=cols){++curRow;curCol=0;}
  }
  endRow=row;endCol=col;
}
static void maskSensitiveLine(const char *src,char *dst,size_t cap,bool shell){
  strlcpy(dst,src?src:"",cap);
  const char *p=dst;
  while(*p==' ')++p;
  size_t maskFrom=0;
  if(shell){
    if(!strncmp(p,"passwd ",7))maskFrom=size_t((p+7)-dst);
  }else{
    if(!strncmp(p,"pin ",4))maskFrom=size_t((p+4)-dst);
    else if(!strncmp(p,"set pin=",8))maskFrom=size_t((p+8)-dst);
    else if(!strncmp(p,"set pin ",8))maskFrom=size_t((p+8)-dst);
    else if(!strncmp(p,"passwd ",7))maskFrom=size_t((p+7)-dst);
  }
  if(maskFrom){
    for(size_t i=maskFrom;dst[i];++i)dst[i]='*';
  }
}
static void shellRedrawInput(){
  char masked[CT::CommandLimit+1];
  maskSensitiveLine(shellField.text,masked,sizeof masked,true);
  const char *pfx=prompt();
  if(shellTerm){
    char seq[32];
    if(shellCursorRow>0){
      int n=snprintf(seq,sizeof seq,"\x1b[%uA",unsigned(shellCursorRow));
      if(n>0)shellTerm->receive(seq,n);
    }
    shellTerm->receive("\r\x1b[J",4);
    shellTerm->receive(pfx,strlen(pfx));
    if(*masked)shellTerm->receive(masked,strlen(masked));
    int curRow=0,curCol=0,endRow=0,endCol=0;
    shellMeasure(pfx,masked,shellField.pos,Terminal::cols,curRow,curCol,endRow,endCol);
    if(endCol>=Terminal::cols){
      // Resolve VT100 pending-wrap so cursor and line count are deterministic.
      shellTerm->receive(" \b\x1b[K",5);
      ++endRow;
      endCol=0;
    }
    if(endRow>curRow){
      int n=snprintf(seq,sizeof seq,"\x1b[%dA",endRow-curRow);
      if(n>0)shellTerm->receive(seq,n);
    }
    shellTerm->receive("\r",1);
    if(curCol>0){
      int n=snprintf(seq,sizeof seq,"\x1b[%dC",curCol);
      if(n>0)shellTerm->receive(seq,n);
    }
    shellVisRows=uint8_t(endRow+1);
    shellCursorRow=uint8_t(curRow);
  }
  if(pc)pcFeedback.echoLine(masked,shellField.pos,pfx);
  redraw=true;
}
static bool ensureShellTerm(){
  if(shellTerm)return true;
  if(ESP.getFreePsram()<256*1024)return false;
  shellTerm=new(std::nothrow) Terminal();
  if(!shellTerm)return false;
  shellTerm->begin(allocator);
  return true;
}
static Result openLocalShell(bool promptNow){
  const bool first=!window.lookup(6).id;
  if(first){
    B::Ref ticket;
    auto source=window.front();
    auto status=window.reserve(B::Type::Shell,6,accessPolicy(),ticket);
    if(status!=Status::Pending)return {status};
    if(!ensureShellTerm() || window.commit(ticket,source,accessPolicy())!=Status::Ok){
      window.abort(ticket);
      return {Status::Failed,CT_TEXT(OutOfMemory)};
    }
    shellField.clear();shellHistPos=-1;draftOverflow=false;
  }
  if(page!=LocalShellPage && !(page==Settings && shortcut && resume==LocalShellPage)){
    Page ret=page==Settings && shortcut?resume:page;
    if(ret!=Accounts && ret!=SdBrowser && ret!=Settings)ret=Home;
    shellReturn=ret;
  }
  Sound::play(Sound::Confirm);
  go(LocalShellPage);

  if(!shellStarted){
    shellStarted=true;
    shellPrevDir[0]=0;
    shellWrite("CyberTerm " CT_VERSION);shellWrite(CT_TEXT(ShellGreeting));
  }
  if(promptNow && !shellTerm->inScrollMode()){
    if((first || needsPrompt) && !*shellField.text)shellPrompt();
    else shellRedrawInput();
  }
  shellTerm->markAllDirty();
  return {};
}
static void identityLine(unsigned i,char *out,size_t size){
  char id[20];
  if(i==0)snprintf(out,size,CT_TEXT(InfoName),CT::Identity::name());
  else if(i==1)snprintf(out,size,CT_TEXT(InfoNode),
      CT::Identity::formatNodeId(id,sizeof id)?id:CT_TEXT(Unavailable));
  else snprintf(out,size,CT_TEXT(InfoHardware),
      CT::Identity::formatHardwareId(id,sizeof id)?id:CT_TEXT(Unavailable));
}
static void printInfoToShell(){
  char b[80],up[20];
  shellDataWriteLn(CT_TEXT(Identity));
  for(unsigned i=0;i<3;++i){identityLine(i,b,sizeof b);shellDataWriteLn(b);}
  shellDataWriteLn(CT_TEXT(System));
  formatUptime(up,sizeof up);
  snprintf(b,sizeof b,"ESP32-S3 %uMHz Flash %uMiB %s",
           unsigned(ESP.getCpuFreqMHz()),unsigned(ESP.getFlashChipSize()>>20),version);
  shellDataWriteLn(b);
  if(Net::online()){
    snprintf(b,sizeof b,"Wi-Fi: %s IP %s %ddBm",Net::ssid,WiFi.localIP().toString().c_str(),int(WiFi.RSSI()));
  }else{
    snprintf(b,sizeof b,"Wi-Fi: %s",wifiStatus());
  }
  shellDataWriteLn(b);
  snprintf(b,sizeof b,"BLE: %.18s (%s)",keyboardName(),keyboardStatus());
  shellDataWriteLn(b);
  snprintf(b,sizeof b,CT_TEXT(HeapKibFreeLowMax),
           unsigned(ESP.getFreeHeap()/1024),unsigned(ESP.getMinFreeHeap()/1024),
           unsigned(ESP.getMaxAllocHeap()/1024));
  shellDataWriteLn(b);
  snprintf(b,sizeof b,CT_TEXT(PsramKibFree),
           unsigned(ESP.getFreePsram()/1024),unsigned(ESP.getPsramSize()/1024));
  shellDataWriteLn(b);
  snprintf(b,sizeof b,CT_TEXT(StackHwmLoopBSshB),
           loopStackSpare(),Remote::stackSpare(),up);
  shellDataWriteLn(b);
  snprintf(b,sizeof b,CT_TEXT(SavedWiFiSsh),
           Profiles::wifi.count,Profiles::ssh.count,Profiles::ssh.capacity,T::groups());
  shellDataWriteLn(b);
  snprintf(b,sizeof b,"USB MSC: %s (usbd stack %uB)",
           CT::UsbExchange::statusText(),unsigned(CT::UsbExchange::usbdStackSpare()));
  shellDataWriteLn(b);
#if CT_FEATURE_SSHD
  {
    auto ss=CT::Sshd::snapshot();
    if(ss.state==CT::Sshd::State::Off)snprintf(b,sizeof b,"SSHD: Off");
    else snprintf(b,sizeof b,"SSHD: %s (%s) %s:%u%s",CT::Sshd::stateName(ss.state),
                  CT::Sshd::entryModeName(ss.entryMode),ss.bindIp,unsigned(ss.port),
                  ss.activeUser?" (active)":"");
    shellDataWriteLn(b);
  }
#endif
#if CT_FEATURE_TUNNEL
  {
    auto ts=CT::Tunnel::snapshot();
    if(ts.state==CT::Tunnel::State::Off)snprintf(b,sizeof b,"Tunnel: Off");
    else snprintf(b,sizeof b,"Tunnel: %s %s:%u (%s)",CT::Tunnel::stateName(ts.state),
                  ts.host,unsigned(ts.remotePort),ts.activeUser?"1/1":"0/1");
    shellDataWriteLn(b);
  }
#endif
}
static void cancelScript(){
  scriptPlan.clear();
  scriptSshOp=0;
  scriptAppliedNote[0]=0;
  scriptOp.update(scriptOp.serial,Status::Cancelled,CT_TEXT(Cancelled));
  go(scriptReturn);
  if(scriptReturn==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
}
static void setFields(const Profiles::Login &t);
static void confirmScript(){
  if(!scriptPlan.valid || S::ensureMounted()!=S::Error::Ok || scriptMedium!=S::generation ||
     (scriptPlan.hasSsh && scriptRevision!=T::revision)){
    cancelScript();hint=CT_TEXT(TargetChangedRefreshAndRetry);return;
  }
  CT::commands.submit(LocalOp::ScriptConfirm,context(),[&]()->Result{
    scriptAppliedNote[0]=0;
    for(size_t i=0;i<scriptPlan.stepCount;++i){
      Result sr=CT::commands.submit({scriptPlan.steps[i].name,scriptPlan.steps[i].arg,CT::Origin::Script},context());
      if(!sr.ok()){
        scriptPlan.clear();
        scriptOp.update(scriptOp.serial,sr.status,sr.message);
        hint=sr.message?sr.message:CT_TEXT(ScriptFailed);
        Sound::play(Sound::Error);
        go(scriptReturn);
        if(scriptReturn==LocalShellPage){
          shellWrite("ERR: ");shellWriteLn(hint);shellPrompt();
        }
        return sr;
      }
    }
    if(scriptPlan.hasSound){
      snprintf(scriptAppliedNote,sizeof scriptAppliedNote,CT_TEXT(Sound),scriptPlan.soundOn?CT_TEXT(On):CT_TEXT(Off));
    }
    if(!scriptPlan.hasSsh){
      scriptPlan.clear();
      scriptOp.update(scriptOp.serial,Status::Ok);
      Sound::play(Sound::Confirm);
      go(scriptReturn);
      hint=CT_TEXT(ScriptApplied);
      if(scriptReturn==LocalShellPage){
        shellWriteLn(scriptAppliedNote[0]?scriptAppliedNote:CT_TEXT(ScriptApplied));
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
        snprintf(failBuf,sizeof failBuf,"%s (%s)",r.message?r.message:CT_TEXT(SshFailed),scriptAppliedNote);
        scriptAppliedNote[0]=0;
        notice(failBuf,Accounts);
      }
    }
    return r;
  });
}
static const CT::CommandSpec *manual;
static void back(bool audible=true){
  if(page!=Home && page==gridReturn){
    if(audible)Sound::play(Sound::Back);
    go(Home);return;
  }
  switch(page){
    case Cable:case Shell:case Splash:case Closing:case Home:return;
    case SessionConfirm:finishSessionRequest(false);return;
    case Settings:{
      if(audible)Sound::play(Sound::Back);
      Page backTo=resume;
      if(!shortcut){
        if(!window.matches(settingsSource,B::Phase::Ready) ||
           accessPolicy().check(settingsSource.id)!=Status::Ok)backTo=Home;
        auto target=settingsSource;
        retireBuffer(7);
        savedSettings=Settings;savedOption=0;
        if(backTo==Shell && target.type==B::Type::Ssh && switchToSlot(target.id-1))return;
      }
      shortcut=false;go(backTo);return;
    }
    case LanguagePage:if(audible)Sound::play(Sound::Back);go(MoreSettings);return;
    case SdBrowser:if(audible)Sound::play(Sound::Back);go(sdReturn);return;
    case SdViewer:
      if(audible)Sound::play(Sound::Back);
      if(viewFromBrowser)go(SdBrowser);
      else{go(sdReturn);}
      return;
    case ScriptConfirm:if(audible)Sound::play(Sound::Back);cancelScript();return;
    case SdDeleteConfirm:
      if(audible)Sound::play(Sound::Back);
      go(sdDeleteReturn);
      if(sdDeleteReturn==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
      return;
    case HistoryConfirm:
      if(audible)Sound::play(Sound::Back);
      go(historyReturn);
      if(historyReturn==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
      else if(pc)pcFeedback.emitStatus({Status::Cancelled,CT_TEXT(Cancelled)});
      return;
    case RebootConfirm:
      if(audible)Sound::play(Sound::Back);
      go(rebootReturn);
      if(rebootReturn==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
      else if(pc)pcFeedback.emitStatus({Status::Cancelled,CT_TEXT(Cancelled)});
      return;
    case LocalShellPage:
      if(audible)Sound::play(Sound::Back);
      go(shellReturn);
      return;
    case BackupSavePage:
      if(audible)Sound::play(Sound::Back);
      if(!sdContext())CT::Storage::unmount();
      go(backupReturn);
      if(backupReturn==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
      return;
    case BackupListPage:
      if(audible)Sound::play(Sound::Back);
      if(!sdContext())CT::Storage::unmount();
      go(backupReturn);
      if(backupReturn==LocalShellPage)shellPrompt();
      return;
    case BackupLoadPage:
      if(audible)Sound::play(Sound::Back);
      if(backupFromList)go(BackupListPage);
      else{
        if(!sdContext())CT::Storage::unmount();
        go(backupReturn);
        if(backupReturn==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
      }
      return;
    case Leave:case Info:case Bluetooth:case Wireless:case PowerSettings:case PinSetup:case MoreSettings:if(audible)Sound::play(Sound::Back);go(Settings);return;
#if CT_FEATURE_SSHD
    case RemoteAccessPage:if(audible)Sound::play(Sound::Back);go(Settings);return;
    case RemoteIdentityPage:if(audible)Sound::play(Sound::Back);go(RemoteAccessPage);return;
    case RemoteImportPathPage:if(audible)Sound::play(Sound::Back);go(RemoteIdentityPage);return;
    case TunnelPage:if(audible)Sound::play(Sound::Back);go(RemoteAccessPage);return;
    case RemoteConfirmPage:
      remoteConfirm=RemoteConfirmKind::None;
      if(audible)Sound::play(Sound::Back);
      go(remoteReturn);
      if(remoteReturn==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
      return;
#endif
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
    case Sessions:go(sessionReturn);return;
    case GroupName:go(Accounts);return;
    case Details:case KeyInfo:case Disconnected:if(audible)Sound::play(Sound::Back);go(Accounts);return;
    case RegenKey:
      if(audible)Sound::play(Sound::Back);
      go(regenReturn);
      if(page==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
      return;
    case ForgetKey:if(audible)Sound::play(Sound::Back);go(KeyInfo);return;
    case Forget:
      if(audible)Sound::play(Sound::Back);
      row=previousRow;go(deleteReturn);
      if(page==LocalShellPage){shellWriteLn(CT_TEXT(Cancelled));shellPrompt();}
      return;
    case Intro:go(introReturn);return;
    case VersionPage:go(versionReturn);return;
    case Help:
      if(audible)Sound::play(Sound::Back);
      manual=nullptr;go(helpReturn);
      if(page==LocalShellPage)shellPrompt();
      return;
    case Notice:if(audible)Sound::play(Sound::Back);go(afterNotice);return;
    case Connecting:case Verify:case Password:case Login:if(audible)Sound::play(Sound::Back);stop();return;
    default:if(audible)Sound::play(Sound::Back);go(Home);return;
  }
}
static void activateSettings(){
  if(shortcut || !window.lookup(7).id){
    settingsSource=window.front();
    focusBuffer(7);
    shortcut=false;
  }
}
static void openSettings(bool quick=true){
  resume=page;
  shortcut=quick;
  option=quick?0:savedOption;
  if(!quick){
    settingsSource=window.front();
    focusBuffer(7);
  }
  Sound::play(Sound::Confirm);go(quick?Settings:savedSettings);
}
static Result chooseBuffer(B::Ref ref){
  if(!window.matches(ref,B::Phase::Ready))return {Status::Failed,CT_TEXT(BufferMissing)};
  if(ref.id==8 && anySshActive())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
  auto status=accessPolicy().check(ref.id);
  if(status!=Status::Ok)return {status,ref.id==8?CT_TEXT(ReturnToTty):CT_TEXT(BufferMissing)};
  switch(ref.type){
    case B::Type::Ssh:
      if(!switchToSlot(ref.id-1))return {Status::Failed,CT_TEXT(SessionNotActive)};
      break;
    case B::Type::Shell:return openLocalShell();
    case B::Type::Desktop:go(Home);break;
    case B::Type::Settings:
      shortcut=false;option=savedOption;
      if(settingsSource.type==B::Type::Ssh)resume=Shell;
      else if(settingsSource.type==B::Type::Shell)resume=LocalShellPage;
      else if(settingsSource.type==B::Type::Tty)resume=Cable;
      else resume=Home;
      window.select(ref,accessPolicy());go(savedSettings);break;
    case B::Type::Tty:go(Cable);break;
    default:return {Status::Invalid};
  }
  return {};
}
static constexpr CT::I18n::TextId normalHelp[]={
        CT::I18n::TextId::HelpNormal,
        CT::I18n::TextId::HelpMove,
        CT::I18n::TextId::HelpOpen,
        CT::I18n::TextId::HelpAccounts,
        CT::I18n::TextId::HelpDeviceName,
        CT::I18n::TextId::HelpDelete,
        CT::I18n::TextId::HelpFind,
        CT::I18n::TextId::HelpPage,
        CT::I18n::TextId::HelpCancel,
        CT::I18n::TextId::HelpCommands,
        CT::I18n::TextId::HelpCount,
        CT::I18n::TextId::HelpPrefixes,CT::I18n::TextId::HelpCtDomain,
      };
static constexpr CT::I18n::TextId optionHelp[]={
        CT::I18n::TextId::HelpDomains,CT::I18n::TextId::HelpScope,CT::I18n::TextId::HelpExit,
        CT::I18n::TextId::HelpPaths,CT::I18n::TextId::HelpSetName,CT::I18n::TextId::HelpSetLanguage,
        CT::I18n::TextId::HelpIdle,CT::I18n::TextId::HelpStandby,
        CT::I18n::TextId::HelpSoundSet,CT::I18n::TextId::HelpWifiMode,CT::I18n::TextId::HelpBleMode
      };
static constexpr CT::I18n::TextId scrollHelp[]={
        CT::I18n::TextId::HelpHistory,
        CT::I18n::TextId::HelpScroll,
        CT::I18n::TextId::HelpScrollFind,
        CT::I18n::TextId::HelpScrollReturn,
        CT::I18n::TextId::HelpTextInput,
      };
static constexpr int normalCount=sizeof normalHelp/sizeof *normalHelp;
static constexpr int helpVisible=9;
static constexpr int optionCount=sizeof optionHelp/sizeof *optionHelp;
static int builtViCommandCount(){
  int n=0;
  for(size_t i=0;i<CT::commands.count;++i){
    uint8_t p=CT::commands.entries[i].policy;
    if((p&CT::ViEntry) && !(p&(CT::NotBuilt|CT::LegacyBlocked)))++n;
  }
  return n;
}
static const char *builtViCommandUsage(int index){
  int seen=0;
  for(size_t i=0;i<CT::commands.count;++i){
    uint8_t p=CT::commands.entries[i].policy;
    if(!(p&CT::ViEntry) || (p&(CT::NotBuilt|CT::LegacyBlocked)))continue;
    if(seen++==index)return CT::commands.entries[i].usage;
  }
  return "";
}
static const char *shellUsageText(const CT::CommandSpec &spec){
  if(!strcmp(spec.name,"help"))return CT_TEXT(ShellUsageHelp);
  if(!strcmp(spec.name,"info"))return CT_TEXT(ShellUsageInfo);
  const char *u=spec.usage;
  return (*u==':')?u+1:u;
}
static int manualRows;
static char manualLine[128];
// Walk just the selected Flash record. Shared by Vi Help Buffer and Shell pager.
static int manualTextFor(const CT::CommandSpec &spec,CT::Origin origin,int wanted,unsigned maxCells=44){
  const bool isShell=origin==CT::Origin::Shell;
  auto example=spec.manual;
  auto desc=example+strlen(example)+1;
  if(CT::I18n::language()==CT::I18n::Language::SimplifiedChinese)desc+=strlen(desc)+1;
  int row=0;
  auto lines=[&](const char *p){
    while(*p){
      const char *begin=p,*space=nullptr;
      unsigned cells=0;
      while(*p){
        const char *next=p;
        unsigned width=CT::Text::next(next)>=128?2:1;
        if(cells+width>maxCells){
          if(space && space-begin>16)p=space;
          break;
        }
        if(*p==' ')space=p;
        cells+=width;p=next;
      }
      if(row++==wanted){
        size_t len=size_t(p-begin);
        if(len>=sizeof manualLine)len=sizeof manualLine-1;
        memcpy(manualLine,begin,len);manualLine[len]=0;
      }
      while(*p==' ')++p;
    }
  };
  char titleBuf[64];
  bool showAlias=*spec.aliases && (!isShell || !(spec.policy&CT::ViEntry));
  if(showAlias)snprintf(titleBuf,sizeof titleBuf,"%s (%s)",spec.name,spec.aliases);
  else strlcpy(titleBuf,spec.name,sizeof titleBuf);
  lines(CT_TEXT(ManName));lines(titleBuf);
  lines(CT_TEXT(ManUsage));lines(isShell?shellUsageText(spec):static_cast<const char*>(spec.usage));
  lines(CT_TEXT(ManDesc));lines(desc);
  if(!strcmp(spec.name,"man")){
    lines(isShell?CT_TEXT(ShellManShellNote):CT_TEXT(ShellManViNote));
  }
  if(!strcmp(spec.name,"set")){
    lines(CT_TEXT(ManOptions));lines("sound nosound standby=clock|blank");
    lines("wifimode=fast|save blemode=shared|fast");
    lines("language=en_US|zh_CN hostname=Lab");
  }else if(!strcmp(spec.name,"ssh")){
    lines(CT_TEXT(ManOptions));lines("-k  -p 1..65535");
  }else if(!strcmp(spec.name,"ping")){
    lines(CT_TEXT(ManOptions));lines("-c 1..100");
  }else if(!strcmp(spec.name,"uname")){
    lines(CT_TEXT(ManOptions));lines("-a");
  }else if(!strcmp(spec.name,"history")){
    lines(CT_TEXT(ManOptions));lines("-c");
  }
  char exBuf[80];
  if(!isShell)snprintf(exBuf,sizeof exBuf,":%s",example);
  else strlcpy(exBuf,example,sizeof exBuf);
  lines(CT_TEXT(ManExamples));lines(exBuf);
  lines(CT_TEXT(ManContext));
  lines(!strcmp(spec.name,"passwd")?CT_TEXT(ManDevicePinOnly):
        spec.policy&CT::OfflineOnly?CT_TEXT(ManOffline):
        spec.policy&CT::ScriptAllowed?CT_TEXT(ManScripts):CT_TEXT(ManLocal));
  return row;
}
static int manualText(int wanted){return manualTextFor(*manual,CT::Origin::Vi,wanted,44);}
static int helpCount(){return manual?manualRows:normalCount+builtViCommandCount()+optionCount+int(sizeof scrollHelp/sizeof *scrollHelp);}
static void openHelp(const CT::CommandSpec *entry=nullptr){
  manual=entry;
  if(manual)manualRows=manualText(-1);
  if(page!=Help && !(page==Intro && introReturn==Help))helpReturn=page;
  helpMatch=-1;helpSearch={};helpScroll=0;Sound::play(Sound::Confirm);go(Help);
}
static void pagerEmit(const char *s,bool pcOnly){
  if(!s || !*s)return;
  if(pcOnly){if(pc)pcFeedback.emitRaw(s);}
  else shellWrite(s);
}
static void pagerRowText(int rowIdx){
  if(shellPager.lessDoc){
    auto *doc=static_cast<CT::ShellV23::LessDoc*>(shellPager.lessDoc);
    doc->getLine(rowIdx,manualLine,sizeof manualLine,48);
  }else if(shellPager.spec){
    manualTextFor(*shellPager.spec,CT::Origin::Shell,rowIdx,48);
  }else manualLine[0]=0;
}
static void closeShellPager(){
  if(shellPager.lessDoc){
    auto *doc=static_cast<CT::ShellV23::LessDoc*>(shellPager.lessDoc);
    release(doc);
  }
  shellPager.reset();
}
static void renderShellPagerStatus(bool pcOnly=false){
  char bar[80];
  if(shellPager.searching){
    snprintf(bar,sizeof bar,"\r\x1b[K/%s",shellPager.input.text);
  }else{
    int first=shellPager.total?shellPager.top+1:0;
    int last=shellPager.top+ShellPager::PageRows;
    if(last>shellPager.total)last=shellPager.total;
    if(shellPager.lessDoc){
      auto *doc=static_cast<CT::ShellV23::LessDoc*>(shellPager.lessDoc);
      snprintf(bar,sizeof bar,"\r\x1b[K\x1b[7m-- %.18s %d-%d/%d / q --\x1b[0m",
               doc->title,first,last,shellPager.total);
    }else{
      snprintf(bar,sizeof bar,"\r\x1b[K\x1b[7m-- man %s %d-%d/%d  Space/b/j/k / q --\x1b[0m",
               shellPager.spec->name,first,last,shellPager.total);
    }
  }
  pagerEmit(bar,pcOnly);
  redraw=true;
}
static void renderShellPager(bool pcOnly=false){
  if(!shellPager.active())return;
  pagerEmit("\x1b[2J\x1b[H",pcOnly);
  for(int i=0;i<ShellPager::PageRows;++i){
    int rowIdx=shellPager.top+i;
    if(rowIdx<shellPager.total){
      pagerRowText(rowIdx);
      if(shellPager.match==rowIdx){
        pagerEmit("\x1b[7m",pcOnly);
        pagerEmit(manualLine,pcOnly);
        pagerEmit("\x1b[0m",pcOnly);
      }else{
        pagerEmit(manualLine,pcOnly);
      }
    }
    pagerEmit("\r\n",pcOnly);
  }
  renderShellPagerStatus(pcOnly);
}
static void openShellManual(const CT::CommandSpec *entry){
  closeShellPager();
  shellPager.spec=entry;
  shellPager.total=manualTextFor(*entry,CT::Origin::Shell,-1,48);
  shellPrinted=true;
  Terminal::inputChanged();
  renderShellPager(false);
}
static void openShellLess(CT::ShellV23::LessDoc *doc){
  closeShellPager();
  doc->indexWrapped(48);
  shellPager.lessDoc=doc;
  shellPager.total=doc->count;
  shellPrinted=true;
  Terminal::inputChanged();
  renderShellPager(false);
}
static void pcSyncShellView(){
  if(!pc || pcFeedback.protocol() || page!=LocalShellPage)return;
  if(shellPager.active()){renderShellPager(true);return;}
  if(shellPasswd.active() || (editor && editor->mask))return;
  pcFeedback.emitRaw("\r\n");
  if(editor){
    pcFeedback.emitRaw(editor->input?"+ ":"ed> ");
  }else{
    char masked[CT::CommandLimit+1];
    maskSensitiveLine(shellField.text,masked,sizeof masked,true);
    pcFeedback.emitRaw(prompt());
    if(*masked)pcFeedback.echoLine(masked,shellField.pos,prompt());
  }
}
static void editDeviceName(){
  Terminal::inputChanged();
  cmdField.set(CT::Identity::name());
  editingName=true;
}
static void options(){
  activateSettings();
  switch(option){
    case 0:editDeviceName();break;
    case 1:menu("wifi");break;
    case 2:menu("bt");break;
#if CT_FEATURE_SSHD
    case 3:remoteOpt=0;Sound::play(Sound::Confirm);go(RemoteAccessPage);break;
    case 4:menu("info");break;
    case 5:moreOpt=0;Sound::play(Sound::Confirm);go(MoreSettings);break;
#else
    case 3:menu("info");break;
    case 4:moreOpt=0;Sound::play(Sound::Confirm);go(MoreSettings);break;
#endif
  }
}
static void moreOptions(){
  switch(moreOpt){
    case 0:menu("sound","toggle");break;
    case 1:powerOpt=0;Sound::play(Sound::Confirm);go(PowerSettings);break;
    case 2:menu("pin");break;
    case 3:menu("tutor");break;
    case 4:languageOpt=int(CT::I18n::language());Sound::play(Sound::Confirm);go(LanguagePage);break;
    case 5:if(remote){diagOpt=0;Sound::play(Sound::Confirm);go(Leave);}break;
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
  switchDirectory(false);selectMount(K::Connections);listedDir=-1;accountSearch={};go(Accounts);
}
static void launch(){
  if(selected<0 || selected>=Grid::count)return;
  const auto &tile=Grid::tiles[selected];
  switch(tile.icon){
    case Grid::Icon::Settings:openSettings(false);return;
    case Grid::Icon::Power:powerOpt=0;Sound::play(Sound::Confirm);go(PowerSettings);break;
    case Grid::Icon::Language:
      languageOpt=int(CT::I18n::language());Sound::play(Sound::Confirm);go(LanguagePage);break;
    default:menu(tile.command,tile.icon==Grid::Icon::Saved?"saved":"");break;
  }
  // Direct dashboard shortcuts return to the launching page. Keep the
  // normal parent for the same screens reached through Settings.
  switch(page){
    case Info:case Bluetooth:case Wireless:case SavedWifi:case KeyInfo:
    case PowerSettings:case LanguagePage:gridReturn=page;break;
    default:break;
  }
}
static void turnHome(int delta){
  int target=Grid::turn(selected,delta);
  if(target!=selected){
    selected=target;hint="";redraw=true;touchActivity();Sound::play(Sound::Move);
  }
}
static bool enterScrollOn(Page target){
  Terminal *t=terminalFor(target);
  if(!t){hint=CT_TEXT(NoActiveTerminalSession);Sound::play(Sound::Error);return false;}
  if(t->inAltScreen()){hint=CT_TEXT(ScrollDisabledInFullScreenApp);Sound::play(Sound::Error);return false;}
  if(!t->enterScroll(0)){hint=CT_TEXT(ScrollBufferUnavailable);Sound::play(Sound::Error);return false;}
  scrollSearching=false;searchField.clear();
  scrollBarDirty=true;
  if(page!=target)go(target);
  Sound::play(Sound::Move);
  return true;
}
static Result confirmCt(int id){
  if(anySshActive())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
  auto e=T::removable(id);
  if(e!=T::Error::Ok)return O::result(e);
  if(id==ctDir || !T::path(id,deletePath))return {Status::Denied,CT_TEXT(InvalidCtPath)};
  deleteReturn=page;previousRow=row;deleteId=id;deleteRevision=T::revision;
  go(Forget);
  return {Status::Confirm,CT_TEXT(ConfirmDeleteOnDevice)};
}
static Result confirmSd(const char *resolved,bool folder,size_t size){
  if(!*resolved || !strcasecmp(resolved,"cyberterm") || (folder && !strcasecmp(resolved,sdDir)))return O::result(S::Error::InvalidPath);
  deleteMedium=S::generation;deleteStamp=0;
  size_t current=0;bool dir=false;
  auto check=S::statPath(resolved,dir,current,&deleteStamp);
  if(check!=S::Error::Ok)return O::result(check);
  if(dir!=folder || current!=size || deleteMedium!=S::generation)
    return {Status::Denied,CT_TEXT(TargetChangedRefreshAndRetry)};
  if(folder){
    auto e=S::removePath(resolved,deleteMedium,true);
    if(e!=S::Error::Ok)return O::result(e);
  }
  if(sdDeletePath!=resolved)strlcpy(sdDeletePath,resolved,sizeof sdDeletePath);
  sdDeleteIsDir=folder;sdDeleteSize=size;sdDeleteReturn=page;
  Sound::play(Sound::Confirm);go(SdDeleteConfirm);
  return {Status::Confirm,CT_TEXT(ConfirmDeleteOnDevice)};
}
static void leaveSd(){
  resetCompletion();
  if(sdContext()){selectMount(location==K::Home?K::Home:K::Mnt);sdDir[0]=0;}
  shellPrevDir[0]=0;
  prefix.reset();cmdMode=false;cmdField.clear();shellField.clear();inputOverflow=false;
  listingOwner=Home;
  if(page==SdDeleteConfirm)go(sdDeleteReturn==BackupListPage?backupReturn:sdDeleteReturn);
  if(shellReturn==SdBrowser || shellReturn==SdViewer)shellReturn=Home;
  viewPath[0]=0;viewChunkLen=0;
  if(page==SdBrowser || page==SdViewer)go(Home);
  hint=CT_TEXT(MountLost);
  // A synchronous command still has to print its own error and prompt.
  if(page==LocalShellPage && !shellActive){shellWriteLn(hint);shellPrompt();}
  redraw=true;
}
template<class T> static T *workspace(){
  if(ESP.getFreePsram()<256*1024+sizeof(T))return nullptr;
#ifdef ARDUINO_ARCH_ESP32
  void *p=ps_malloc(sizeof(T));
#else
  void *p=malloc(sizeof(T));
  if(p)++liveWorkspaces;
#endif
  return p?new(p) T():nullptr;
}
template<class T> static void release(T *&p){
  if(!p)return;
  p->~T();Profiles::wipe(p,sizeof(T));free(p);p=nullptr;
#ifndef ARDUINO_ARCH_ESP32
  --liveWorkspaces;
#endif
}
static void resetCompletion(){
  release(candidates);tabPending=false;
}
static void complete(CommandField &field,bool shell){
  if(pcFeedback.protocol() || inputOverflow || context().locked)return;
  if(staleCard()){leaveSd();return;}
  auto *matches=workspace<CT::Completion::Matches>();
  if(!matches)return;
  bool list=tabPending;
  resetCompletion();
  uint8_t liveSidMask=0;
  for(int i=0;i<Remote::MaxSessions;++i)
    if(sshSlots[i].sess.isLive() && sshSlots[i].term)liveSidMask|=uint8_t(1u<<i);
  uint16_t sshReadyMask=0;
  for(int i=0;i<Profiles::ssh.count;++i){
    Profiles::Login rec{};
    if(Profiles::ssh.read(i,rec) && rec.configured()){
      int slot=Profiles::ssh.slot(i);
      if(slot>=0 && slot<16)sshReadyMask|=uint16_t(1u<<slot);
    }
  }
  matches->apply(field,cwd(),shell?CT::Origin::Shell:CT::Origin::Vi,liveSidMask,sshReadyMask);
  tabPending=matches->count>1 || matches->incomplete;
  if(list && tabPending){
    if(shell)shellFinishInput();
    auto line=[&](const char *name){
      if(shell)shellWriteLn(name);
      else if(pc){pcFeedback.emitRaw(name);pcFeedback.emitRaw("\r\n");}
    };
    line("");
    for(unsigned i=0;i<matches->count && i<CT::Completion::Limit;++i)line(matches->list[i]);
    if(matches->count>CT::Completion::Limit || matches->incomplete)line("...");
    if(!shell){candidates=matches;matches=nullptr;}
  }
  release(matches);
  if(shell)shellRedrawInput();
  else if(pc){
    char masked[CT::CommandLimit+1];
    maskSensitiveLine(field.text,masked,sizeof masked,false);
    pcFeedback.echoLine(masked,field.pos);
  }
  redraw=true;
}
static void finishFile(Result r){
  fileTask->cleanup(shellWriteLn);
  release(fileTask);
  fileOp.update(fileOp.serial,r.status,r.message);
  if(!r.ok())shellWriteLn(r.message?r.message:CT_TEXT(Failed));
  if(pc)pcFeedback.poll(operationResult);
  if(page==LocalShellPage)shellPrompt();
  Terminal::inputChanged();
}
#ifdef CT_EXTERNAL_ENDPOINTS
static bool deviceOwner(){
  return page==LocalShellPage && window.front().id==6 && !context().locked && !pcFeedback.protocol();
}
static bool deviceAllowed(){
  if(!deviceOwner() || redirSink || editor || fileTask || shellPager.active() ||
     shellPasswd.active() || !shellTerm || shellTerm->inScrollMode())return false;
#if CT_FEATURE_PING
  if(CT::Ping::state()!=CT::Ping::State::Idle)return false;
#endif
#if CT_FEATURE_SCP
  if(CT::Scp::state()!=CT::Scp::State::Idle || scpAwaitConfirm)return false;
#endif
  return true;
}
static void endDevice(Result r){
  r=deviceTask->finish(r);
  release(deviceTask);
  if(r.message)shellWriteLn(r.message);
  else if(!r.ok())shellWriteLn(CT_TEXT(Failed));
  if(page==LocalShellPage)shellPrompt();
  Terminal::inputChanged();
}
static void leaveDevices(){
  if(deviceTask)endDevice({Status::Cancelled,CT_TEXT(Cancelled)});
  auto r=D::stopOutput();
  if(!r.ok())shellWriteLn(r.message);
}
static Result beginDevice(const V::Target &src,const V::Target &dst,
                          const char *first,const char *second){
  if(!shellActive || !deviceAllowed())return D::denied();
  if(deviceTask)return D::busy();
  const auto *from=src.endpoint(),*to=dst.endpoint();
  if(from && to)return D::denied();
  using Port=CT::Board::Port;
  if(from && (from->direction!=Port::Receive || dst.kind!=K::Sd))return D::denied();
  if(to && ((to->direction!=Port::Output && to->direction!=Port::Transmit) ||
            src.kind!=K::Sd))return D::denied();
  if(O::trailing(first) || O::trailing(second) || O::pseudo(first) || O::pseudo(second))
    return {Status::Invalid,CT_TEXT(UsageCp)};
  deviceTask=workspace<D::Transfer>();
  if(!deviceTask)return {Status::Failed,CT_TEXT(OutOfMemory)};
  auto &file=from?dst:src;
  auto r=deviceTask->prepare(from?*from:*to,file.relative(),pc);
  if(r.status!=Status::Confirm){release(deviceTask);return r;}
  shellWriteLn(file.path);
  Terminal::inputChanged();
  return r;
}
static void deviceKey(uint8_t k,uint8_t m,char c){
  if(Terminal::dispatchingRepeat)return;
  if(k==41 || k==69 || ((m&0x11) && k==6)){
    endDevice({Status::Cancelled,CT_TEXT(Cancelled)});return;
  }
  if(!deviceTask->waiting)return;
  if(k==40 || k==88 || c=='n' || c=='N'){
    endDevice({Status::Cancelled,CT_TEXT(Cancelled)});return;
  }
  if(!isPlain(m) || c!='y')return;
  Result r=deviceTask->confirm(deviceAllowed(),pc,millis());
  if(r.status==Status::Pending){
    shellWriteLn(r.message);Terminal::inputChanged();
  }else endDevice(r);
}
static void pollDevices(){
  if(D::output.node && (!deviceOwner() || D::outputGeneration!=D::adapter.generation)){
    auto r=D::stopOutput();
    if(!r.ok())shellWriteLn(r.message);
  }
  if(!deviceTask)return;
  if(!deviceTask->current(deviceAllowed(),pc)){endDevice(D::changed());return;}
  if(deviceTask->waiting)return;
  auto r=deviceTask->step(millis());
  if(r.status!=Status::Pending)endDevice(r);
}
#endif
static void abortLocal(){
#ifdef CT_EXTERNAL_ENDPOINTS
  leaveDevices();
#endif
  if(shellPager.active()){
    closeShellPager();
    Terminal::inputChanged();
  }
  if(shellPasswd.active()){
    shellPasswd.clear();
    shellWriteLn(CT_TEXT(Cancelled));
    Terminal::inputChanged();
  }
  if(redirSink){
    release(redirSink);
    shellWriteLn(CT_TEXT(Cancelled));
    if(page==LocalShellPage)shellPrompt();
    Terminal::inputChanged();
  }
  if(fileTask)finishFile({Status::Cancelled,CT_TEXT(Cancelled)});
  if(editor){
    release(editor);shellWriteLn(CT_TEXT(Cancelled));shellPrompt();
    Terminal::inputChanged();
  }
#if CT_FEATURE_SCP
  if(scpAwaitConfirm){scpAwaitConfirm=false;shellWriteLn(CT_TEXT(ScpCancelled));shellPrompt();}
  if(CT::Scp::active())CT::Scp::cancel();
#endif
}
static bool pagerSearch(bool reverse,bool restart){
  if(!*shellPager.query)return false;
  int start=restart?(shellPager.top+(reverse?1:-1)):
            (shellPager.match>=0?shellPager.match:shellPager.top);
  int hit=Vi::find(shellPager.total,start,reverse,[&](int i){
    pagerRowText(i);
    return ciContains(manualLine,shellPager.query);
  });
  if(hit<0)return false;
  shellPager.match=hit;
  int maxTop=shellPager.total>ShellPager::PageRows?shellPager.total-ShellPager::PageRows:0;
  shellPager.top=hit>maxTop?maxTop:hit;
  return true;
}
static bool pagerKey(uint8_t k,uint8_t m,char c){
  if(Terminal::dispatchingRepeat && (k==40 || k==88 || k==41 || k==69 || c=='q' || c=='/'))return true;
  int maxTop=shellPager.total>ShellPager::PageRows?shellPager.total-ShellPager::PageRows:0;
  if(shellPager.searching){
    if(k==41 || k==69 || ((m&0x11) && k==6)){
      shellPager.searching=false;shellPager.input.clear();
      renderShellPagerStatus(false);
      return true;
    }
    if(k==40 || k==88){
      shellPager.searching=false;
      if(*shellPager.input.text)strlcpy(shellPager.query,shellPager.input.text,sizeof shellPager.query);
      shellPager.input.clear();
      bool found=pagerSearch(false,true);
      Sound::play(found?Sound::Confirm:Sound::Error);
      renderShellPager(false);
      if(!found){
        shellWrite("\r\x1b[K\x1b[7m");
        shellWrite(CT_TEXT(PatternNotFound));
        shellWrite("\x1b[0m");
      }
      return true;
    }
    shellPager.input.edit(k,m,c,32);
    renderShellPagerStatus(false);
    return true;
  }
  if(k==41 || k==69 || ((m&0x11) && k==6) || (isPlain(m) && c=='q')){
    closeShellPager();
    Terminal::inputChanged();
    shellWrite("\r\x1b[K\r\n");
    shellPrompt();
    Sound::play(Sound::Back);
    return true;
  }
  if(!(m&0x55) && c=='/'){
    shellPager.searching=true;shellPager.input.clear();
    renderShellPagerStatus(false);
    return true;
  }
  if(!(m&0x55) && (c=='n' || c=='N')){
    bool found=pagerSearch(c=='N',false);
    Sound::play(found?Sound::Confirm:Sound::Error);
    renderShellPager(false);
    if(!found){
      shellWrite("\r\x1b[K\x1b[7m");
      shellWrite(CT_TEXT(PatternNotFound));
      shellWrite("\x1b[0m");
    }
    return true;
  }
  int nextTop=shellPager.top;
  if((isPlain(m) && c==' ') || k==78 || ((m&0x11) && k==9))nextTop+=ShellPager::PageRows;
  else if((isPlain(m) && c=='b') || k==75 || ((m&0x11) && k==5))nextTop-=ShellPager::PageRows;
  else if(k==40 || k==88 || k==81 || (isPlain(m) && c=='j'))nextTop+=1;
  else if(k==82 || (isPlain(m) && c=='k'))nextTop-=1;
  else if(k==74 || (isPlain(m) && c=='g'))nextTop=0;
  else if(k==77 || (isShiftOnly(m) && c=='G'))nextTop=maxTop;
  else return true;
  if(nextTop<0)nextTop=0;
  if(nextTop>maxTop)nextTop=maxTop;
  if(nextTop!=shellPager.top){
    shellPager.top=nextTop;shellPager.match=-1;
    Sound::play(Sound::Move);
    renderShellPager(false);
  }
  return true;
}
static const char *passwdPromptText(){
  if(shellPasswd.step==ShellPasswd::Step::VerifyOld)return CT_TEXT(ShellPasswdCurrent);
  if(shellPasswd.step==ShellPasswd::Step::EnterNew)return CT_TEXT(ShellPasswdNew);
  return CT_TEXT(ShellPasswdConfirm);
}
static void passwdRedraw(){
  char stars[10]{};
  size_t len=strlen(shellPasswd.input.text);
  if(len>8)len=8;
  memset(stars,'*',len);
  char line[64];
  snprintf(line,sizeof line,"\r\x1b[K%s%s",passwdPromptText(),stars);
  shellWrite(line);
  if(shellPasswd.input.pos<len){
    snprintf(line,sizeof line,"\x1b[%uD",unsigned(len-shellPasswd.input.pos));
    shellWrite(line);
  }
}
static Result startShellPasswd(){
  if(pcFeedback.protocol())return {Status::Denied,CT_TEXT(ManualLocal)};
  unsigned rem=pinLockRemaining();
  if(rem){
    static char lockMsg[48];
    snprintf(lockMsg,sizeof lockMsg,CT_TEXT(PinRetrySeconds),rem);
    return {Status::Denied,lockMsg};
  }
  shellPasswd.clear();
  shellPasswd.step=Profiles::hasPin()?ShellPasswd::Step::VerifyOld:ShellPasswd::Step::EnterNew;
  shellPrinted=true;
  Terminal::inputChanged();
  shellWrite(passwdPromptText());
  return {};
}
static bool passwdKey(uint8_t k,uint8_t m,char c){
  if(Terminal::dispatchingRepeat && (k==40 || k==88 || k==41 || k==69))return true;
  if(k==41 || k==69 || ((m&0x11) && k==6)){
    shellPasswd.clear();
    Terminal::inputChanged();
    shellWrite("^C\r\n");
    shellWriteLn(CT_TEXT(Cancelled));
    shellPrompt();
    Sound::play(Sound::Back);
    return true;
  }
  if(k==40 || k==88){
    shellWrite("\r\n");
    if(shellPasswd.step==ShellPasswd::Step::VerifyOld){
      unsigned rem=pinLockRemaining();
      if(rem){
        shellPasswd.clear();
        Terminal::inputChanged();
        char lockMsg[48];
        snprintf(lockMsg,sizeof lockMsg,CT_TEXT(PinRetrySeconds),rem);
        shellWrite("ERR: ");shellWriteLn(lockMsg);
        Sound::play(Sound::Error);
        shellPrompt();
        return true;
      }
      bool ok=local(LocalOp::VerifyPin,[]{return Profiles::verifyPin(shellPasswd.input.text);});
      shellPasswd.input.clear();
      if(!ok){
        bool lockedOut=recordPinFailure();
        shellPasswd.clear();
        Terminal::inputChanged();
        shellWrite("ERR: ");
        shellWriteLn(lockedOut?CT_TEXT(TooManyWrongPinsPleaseWait):CT_TEXT(CurrentPinIncorrect));
        Sound::play(Sound::Error);
        shellPrompt();
        return true;
      }
      clearPinFailure();
      shellPasswd.step=ShellPasswd::Step::EnterNew;
      Sound::play(Sound::Confirm);
      shellWrite(passwdPromptText());
      return true;
    }
    if(shellPasswd.step==ShellPasswd::Step::EnterNew){
      size_t len=strlen(shellPasswd.input.text);
      bool digits=len>=4 && len<=6;
      for(size_t i=0;digits && i<len;++i)
        if(shellPasswd.input.text[i]<'0' || shellPasswd.input.text[i]>'9')digits=false;
      if(!digits){
        shellPasswd.clear();
        Terminal::inputChanged();
        shellWrite("ERR: ");shellWriteLn(CT_TEXT(ShellPasswdDigits));
        Sound::play(Sound::Error);
        shellPrompt();
        return true;
      }
      strlcpy(shellPasswd.draft,shellPasswd.input.text,sizeof shellPasswd.draft);
      shellPasswd.input.clear();
      shellPasswd.step=ShellPasswd::Step::ConfirmNew;
      Sound::play(Sound::Confirm);
      shellWrite(passwdPromptText());
      return true;
    }
    if(shellPasswd.step==ShellPasswd::Step::ConfirmNew){
      bool match=!strcmp(shellPasswd.input.text,shellPasswd.draft);
      shellPasswd.input.clear();
      if(!match){
        shellPasswd.clear();
        Terminal::inputChanged();
        shellWrite("ERR: ");shellWriteLn(CT_TEXT(PinsDidNotMatchTryAgain));
        Sound::play(Sound::Error);
        shellPrompt();
        return true;
      }
      bool ok=local(LocalOp::SavePin,[]{return Profiles::savePin(shellPasswd.draft);});
      shellPasswd.clear();
      Terminal::inputChanged();
      if(!ok){
        shellWrite("ERR: ");shellWriteLn(CT_TEXT(CouldNotSavePin));
        Sound::play(Sound::Error);
      }else{
        Sound::play(Sound::Confirm);
      }
      shellPrompt();
      return true;
    }
  }
  if((c>='0' && c<='9') || k==42 || k==76 || k==80 || k==79 || (m&0x11)){
    shellPasswd.input.edit(k,m,(c>='0' && c<='9')?c:0,6);
    passwdRedraw();
  }else if(c>=32 && !(m&0x55)){
    Sound::play(Sound::Error);
  }
  return true;
}
static bool editKey(uint8_t k,uint8_t m,char c){
  auto &ed=*editor;
  if(Terminal::dispatchingRepeat && (k==40 || k==88 || k==41 || k==69))return true;
  if(k==41 || k==69 || ((m&0x11) && k==6)){
    ed.cancel();shellWrite("^C\r\n");Terminal::inputChanged();
  }else if(k==40 || k==88){
    shellWrite("\r\n");
    bool quit=false;
    Result r=ed.overflow?Result{Status::Invalid,CT_TEXT(EdLimit)}:
                        ed.submit(quit,anySshActive(),shellWriteLn);
    ed.line.clear();ed.overflow=false;
    if(!r.ok()){
      if(pc && pcFeedback.protocol()){
        pcFeedback.emitRaw("ERROR ");
        shellWriteLn(r.message?r.message:CT_TEXT(Failed));
      }else{
        shellWrite("ERR: ");
        shellWriteLn(r.message?r.message:CT_TEXT(Failed));
      }
    }else if(pc)pcFeedback.emitStatus(r);
    Terminal::inputChanged();
    if(quit){release(editor);shellPrompt();return true;}
  }else{
    unsigned limit=ed.mask?96:512;
    if(c>=32 && !(m&0x55) && strlen(ed.line.text)>=limit)ed.overflow=true;
    ed.line.edit(k,m,c,limit);
    if(!*ed.line.text)ed.overflow=false;
  }
  char visible[45],out[96];
  bool hide=ed.mask || (!ed.sd() && !strncasecmp(ed.line.text,"Password",8));
  unsigned x=ed.line.window(visible,hide,36);
  snprintf(out,sizeof out,"\r\x1b[K%s%s",ed.mask?"Password: ":ed.input?"+ ":"ed> ",visible);
  shellWrite(out);
  if(x<strlen(visible)){
    snprintf(out,sizeof out,"\x1b[%uD",unsigned(strlen(visible)-x));shellWrite(out);
  }
  return true;
}
static Result readObject(CT::Action action,bool sd,const char *a,const char *b){
  using A=CT::Action;
  bool copy=action==A::Copy,edit=action==A::Ed;
  if(!sd && (copy || edit) && anySshActive())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
  if(editor || fileTask)return {Status::Busy};
  const Result missing{Status::Failed,edit?CT_TEXT(EdMissing):CT_TEXT(FileOrFolderNotFound)};
  const Result memory{Status::Failed,CT_TEXT(OutOfMemory)};
  Profiles::Login rec{};
  if(sd){
    O::Path path;
    if(!O::sdPath("",a,path) || !*path || O::trailing(a))return O::result(S::Error::InvalidPath);
    bool dir=false;size_t size;
    auto e=S::statPath(path,dir,size);
    if(e==S::Error::NotFound)return missing;
    if(e!=S::Error::Ok || dir)return O::result(dir?S::Error::NotFile:e);
    if(edit){
      if(size>O::Editor::Bytes)return {Status::Invalid,CT_TEXT(EdLimit)};
      editor=workspace<O::Editor>();
      if(!editor)return memory;
      Result r=editor->openFile(path);
      if(!r.ok()){release(editor);return r;}
    }else{
      fileTask=workspace<O::FileTask>();
      if(!fileTask)return memory;
      Result r=fileTask->begin(path,size,"",copy?b:nullptr);
      if(!r.ok()){release(fileTask);return r;}
    }
  }else{
    int id=T::resolve(0,a);
    if(id<0)return missing;
    int i=T::accountIndex(id);
    if(i<0)return O::result(T::Error::Invalid);
    if(copy){
      auto e=T::create(0,b,id);
      if(e==T::Error::Exists)return {Status::Failed,CT_TEXT(CopyAlias)};
      if(e==T::Error::Full)return {Status::Failed,CT_TEXT(LoginLimit)};
      return O::result(e);
    }
    if(!Profiles::ssh.read(i,rec))return {Status::Failed,CT_TEXT(NvsError)};
    if(edit){
      editor=workspace<O::Editor>();
      if(!editor)return memory;
      editor->id=id;editor->loadConfig(rec);
    }
  }
  if(!shellActive){
    Result r=openLocalShell(false);
    if(!r.ok()){
      if(fileTask)fileTask->cleanup(shellWriteLn);
      release(fileTask);release(editor);return r;
    }
  }
  shellPrinted=true;
  Terminal::inputChanged();
  if(editor){editor->dot=editor->count;shellWrite("ed> ");return {};}
  if(fileTask)return fileOp.begin(millis());
  char pub[V::ConnectionCodec::MaxBytes+1];
  size_t pubLen=0;
  if(!V::ConnectionCodec::format(rec,pub,sizeof pub,&pubLen))return {Status::Failed,CT_TEXT(Failed)};
  shellDataWrite(pub,pubLen);
  if(!shellActive)shellPrompt();
  return {};
}
#if CT_FEATURE_SCP
static void overwritePrompt(){
  auto &spec=scpPendingSpec;
  if(spec.dir==CT::Scp::Direction::Upload){
    shellWrite(spec.remoteLabel);shellWrite(":");shellWriteLn(spec.remotePath);
  }else{shellWrite("/mnt/sd/");shellWriteLn(spec.localPath);}
  shellWriteLn(CT_TEXT(ScpOverwritePrompt));
  Terminal::inputChanged();
}
#endif
static CT_NOINLINE Result parseLsArgsV23(const char *args,bool &longFmt,bool &showAll,V::Path &pathArg){
  showAll=false;
  const char *p=args?args:"";
  while(*p==' ')++p;
  while(*p=='-'){
    V::Path tok{};
    if(!O::operand(p,tok,true))return {Status::Invalid,CT_TEXT(UsageLs)};
    if(!tok[1])return {Status::Invalid,CT_TEXT(UsageLs)};
    for(const char *f=tok+1;*f;++f){
      if(*f=='l')longFmt=true;
      else if(*f=='a')showAll=true;
      else return {Status::Invalid,CT_TEXT(UsageLs)};
    }
  }
  if(*p){
    if(!O::parse(p,pathArg))return {Status::Invalid,CT_TEXT(UsageLs)};
  }else strcpy(pathArg,".");
  return {};
}
static CT_NOINLINE void emitLsEntryV23(bool longFmt,bool isDir,int32_t bytes,const char *name){
  char line[96];
  if(longFmt){
    if(isDir)snprintf(line,sizeof line,"d        - %s/",name);
    else if(bytes<0)snprintf(line,sizeof line,"-        - %s",name);
    else snprintf(line,sizeof line,"- %8lu %s",(unsigned long)bytes,name);
    shellDataWriteLn(line);
  }else{
    size_t n=strlcpy(line,name,sizeof line-1);
    if(isDir && n+1<sizeof line){line[n++]='/';line[n]=0;}
    shellDataWriteLn(line);
  }
}
static CT_NOINLINE int32_t lsCtSizeV23(int id){
  int idx=T::accountIndex(id);
  Profiles::Login t{};
  if(idx<0 || !Profiles::ssh.read(idx,t))return -1;
  char pub[256];
  size_t n=0;
  return V::ConnectionCodec::format(t,pub,sizeof pub,&n)?int32_t(n):-1;
}
static CT_NOINLINE void lsCtFallbackV23(int id,char *out,size_t cap){
  out[0]=0;
  Profiles::Login t{};
  if(Profiles::ssh.read(T::accountIndex(id),t))
    snprintf(out,cap,"%s@%s",t.user,t.host);
}
static CT_NOINLINE int32_t lsProcSizeV23(const char *name){
  V::Target node;
  char pth[32];snprintf(pth,sizeof pth,"/proc/%s",name);
  if(!node.resolve("/",pth))return -1;
  Result r=V::snapshot(node);
  if(!r.ok() || !r.message)return -1;
  size_t n=strlen(r.message);
  return int32_t(n+((n==0 || r.message[n-1]!='\n')?1:0));
}
static CT_NOINLINE Result runLsV23(const char *args,bool defaultLong=false){
  bool longFmt=defaultLong,showAll=false;
  V::Path pathArg{};
  Result pa=parseLsArgsV23(args,longFmt,showAll,pathArg);
  if(!pa.ok())return pa;

  V::Target src;
  if(!src.resolve(cwd(),pathArg))return {Status::Invalid,CT_TEXT(VfsPath)};
  const char *rel=src.relative();

  if(src.kind==K::Sd){
    if(*rel && S::isProtectedPath(rel))return {Status::Denied,CT_TEXT(ProtectedFile)};
    bool isDir=true;size_t size=0;
    if(*rel){
      auto st=S::statPath(rel,isDir,size);
      if(st!=S::Error::Ok)return O::result(st);
      if(!isDir){
        if((src.home && !strcmp(src.path,"/home")) || O::trailing(pathArg))return O::result(S::Error::NotDir);
        const char *base=strrchr(rel,'/');
        emitLsEntryV23(longFmt,false,int32_t(size),base?base+1:rel);
        shellPrinted=true;return {};
      }
    }
    size_t cnt=0;bool trunc=false;
    listingOwner=Home;
    auto e=S::listDir(rel,sdEntries,S::MaxEntries,cnt,trunc,false,showAll);
    if(e!=S::Error::Ok)return O::result(e);
    if(longFmt)shellDataWriteLn("d        - ../");
    else shellDataWriteLn("../");
    for(size_t i=0;i<cnt;++i)
      emitLsEntryV23(longFmt,sdEntries[i].isDir,sdEntries[i].isDir?-1:int32_t(sdEntries[i].size),sdEntries[i].name);
    if(trunc){
      if(redirSink)return {Status::Failed,CT_TEXT(SdTruncated)};
      shellWriteLn(CT_TEXT(SdTruncated));
    }
    shellPrinted=true;return {};
  }
  if(src.kind==K::Usb){
    bool isDir=true;size_t size=0;
    auto st=CT::UsbExchange::statPath(rel,isDir,size);
    if(st!=S::Error::Ok)return O::result(st);
    if(!isDir){
      if(O::trailing(pathArg))return O::result(S::Error::NotDir);
      const char *base=strrchr(rel,'/');
      emitLsEntryV23(longFmt,false,int32_t(size),base?base+1:rel);
      shellPrinted=true;return {};
    }
    size_t cnt=0;bool trunc=false;
    auto e=CT::UsbExchange::listDir(rel,sdEntries,S::MaxEntries,cnt,trunc,showAll);
    if(e!=S::Error::Ok)return O::result(e);
    if(longFmt)shellDataWriteLn("d        - ../");
    else shellDataWriteLn("../");
    for(size_t i=0;i<cnt;++i)
      emitLsEntryV23(longFmt,sdEntries[i].isDir,sdEntries[i].isDir?-1:int32_t(sdEntries[i].size),sdEntries[i].name);
    if(trunc){
      if(redirSink)return {Status::Failed,CT_TEXT(SdTruncated)};
      shellWriteLn(CT_TEXT(SdTruncated));
    }
    shellPrinted=true;return {};
  }
  if(src.kind==K::Connections){
    int id=*rel?T::resolve(0,rel):0;
    if(id<0)return O::result(T::Error::Missing);
    if(id>0 && !T::group(id)){
      if(O::trailing(pathArg))return O::result(S::Error::NotDir);
      const char *name=T::name(id);
      char fallback[64]{};
      if(!*name){lsCtFallbackV23(id,fallback,sizeof fallback);name=fallback;}
      emitLsEntryV23(longFmt,false,longFmt?lsCtSizeV23(id):-1,name);
      shellPrinted=true;return {};
    }
    uint8_t ids[T::Up];
    int n=T::list(id,ids);
    if(longFmt)shellDataWriteLn("d        - ../");
    else shellDataWriteLn("../");
    for(int i=0;i<n;++i){
      int child=ids[i];
      if(child==T::Up)continue;
      bool grp=T::group(child);
      const char *name=T::name(child);
      char fallback[64]{};
      if(!*name){lsCtFallbackV23(child,fallback,sizeof fallback);name=fallback;}
      emitLsEntryV23(longFmt,grp,(!grp && longFmt)?lsCtSizeV23(child):-1,name);
    }
    shellPrinted=true;return {};
  }
  if(*rel){
    if(O::trailing(pathArg))return O::result(S::Error::NotDir);
    bool found=false;
    V::fixed(src.kind,[&](const char *name,bool dir){
      if(!dir && !strcmp(name,rel))found=true;
    });
    if(!found)return O::result(S::Error::NotFound);
    emitLsEntryV23(longFmt,false,(longFmt && src.kind==K::Proc)?lsProcSizeV23(rel):-1,rel);
    shellPrinted=true;return {};
  }
  V::fixed(src.kind,[&](const char *name,bool dir){
    int32_t sz=(!dir && longFmt && src.kind==K::Proc)?lsProcSizeV23(name):-1;
    emitLsEntryV23(longFmt,dir,sz,name);
  });
  shellPrinted=true;return {};
}

static CT_NOINLINE Result runCatV23(const char *args){
  const char *p=args?args:"";
  while(*p==' ')++p;
  if(!*p)return {Status::Invalid,CT_TEXT(UsageCat)};
  bool numberLines=false;
  if(!strncmp(p,"-n",2) && (p[2]==' ' || p[2]==0)){
    numberLines=true;p+=2;
    while(*p==' ')++p;
    if(!*p)return {Status::Invalid,CT_TEXT(UsageCat)};
  }
  struct CatScratch {
    V::Path paths[8]{};
    char raw[260]{};
    char norm[260]{};
  };
  auto *cs=workspace<CatScratch>();
  if(!cs)return {Status::Failed,CT_TEXT(OutOfMemory)};
  int count=0;
  if(!numberLines && !strchr(p,'"')){
    V::Target direct;
    if(direct.resolve(cwd(),p)){
      bool exists=false;
      if(direct.kind==K::Sd){
        bool d=false;size_t sz=0;
        if(*direct.relative() && S::statPath(direct.relative(),d,sz)==S::Error::Ok)exists=true;
      }else if(direct.kind==K::Usb){
        bool d=false;size_t sz=0;
        if(*direct.relative() && CT::UsbExchange::statPath(direct.relative(),d,sz)==S::Error::Ok)exists=true;
      }else if(direct.kind==K::Connections){
        if(*direct.relative() && T::resolve(0,direct.relative())>0)exists=true;
      }else if(direct.kind==K::Dev || direct.kind==K::Proc){
        if(*direct.relative())exists=true;
      }
      if(exists && strlen(p)<sizeof cs->paths[0]){
        strcpy(cs->paths[0],p);count=1;
      }
    }
  }
  if(!count){
    bool err=false;
    count=CT::ShellV23::splitArgs(p,cs->paths,err);
    if(err || !count){release(cs);return {Status::Invalid,CT_TEXT(UsageCat)};}
  }
#ifdef CT_EXTERNAL_ENDPOINTS
  if(count>1 || numberLines || redirSink){
    for(int i=0;i<count;++i){
      V::Target check;
      if(check.resolve(cwd(),cs->paths[i]) && check.endpoint()){
        release(cs);return D::denied();
      }
    }
  }
#endif
  // Single non-numbered non-redirected SD file keeps async FileTask for protocol compatibility;
  // single dev/proc node returns V::snapshot directly so Result.message stays populated.
  if(count==1 && !numberLines && !redirSink){
    V::Target t;
    if(!t.resolve(cwd(),cs->paths[0])){release(cs);return {Status::Invalid,CT_TEXT(VfsPath)};}
    if(t.kind==K::Dev || t.kind==K::Proc){
      bool tr=O::trailing(cs->paths[0]);
      release(cs);
      if(tr)return {Status::Denied,CT_TEXT(ReadOnlyNode)};
#ifdef CT_EXTERNAL_ENDPOINTS
      if(auto endpoint=t.endpoint())return D::sample(*endpoint,shellActive && deviceAllowed());
#endif
      return V::snapshot(t);
    }
    if(t.kind==K::Sd){
      const char *rel=t.relative();
      bool tr=O::trailing(cs->paths[0]);
      if(!*rel || tr){release(cs);return {Status::Invalid,CT_TEXT(VfsPath)};}
      if(S::isProtectedPath(rel)){release(cs);return {Status::Denied,CT_TEXT(ProtectedFile)};}
      V::Path relCopy{};strlcpy(relCopy,rel,sizeof relCopy);
      release(cs);
      return readObject(CT::Action::Cat,true,relCopy,"");
    }
  }

  size_t totalBytes=0;
  unsigned lineNo=1;
  bool atLineStart=true;
  bool lastEndedLf=true;
  auto emitText=[&](const char *buf,size_t n){
    for(size_t i=0;i<n;++i){
      char c=buf[i];
      if(atLineStart && numberLines){
        char num[16];
        int nl=snprintf(num,sizeof num,"%6u  ",lineNo++);
        shellDataWrite(num,size_t(nl));
        atLineStart=false;
      }
      if(!redirSink && c!='\n' && c!='\t' && (uint8_t(c)<32 || c==127))c='?';
      shellDataWrite(&c,1);
      lastEndedLf=(c=='\n');
      if(lastEndedLf)atLineStart=true;
    }
  };

  for(int fi=0;fi<count;++fi){
    V::Target t;
    if(!t.resolve(cwd(),cs->paths[fi])){release(cs);return {Status::Invalid,CT_TEXT(VfsPath)};}
    if(t.kind==K::Sd){
      const char *rel=t.relative();
      if(!*rel || O::trailing(cs->paths[fi])){release(cs);return O::result(S::Error::NotFile);}
      if(S::isProtectedPath(rel)){release(cs);return {Status::Denied,CT_TEXT(ProtectedFile)};}
      bool isDir=false;size_t fsz=0;
      auto st=S::statPath(rel,isDir,fsz);
      if(st!=S::Error::Ok){release(cs);return O::result(st);}
      if(isDir){release(cs);return O::result(S::Error::NotFile);}
      if(fsz>65536 || totalBytes>65536-fsz){release(cs);return {Status::Denied,CT_TEXT(CatLimit)};}
      uint32_t gen=S::generation;
      size_t off=0;
      while(off<fsz){
        size_t want=fsz-off;
        if(want>256)want=256;
        size_t got=0,curSz=0;
        auto re=S::readChunk(rel,off,cs->raw,want,got,curSz);
        if(re!=S::Error::Ok || got!=want || curSz!=fsz || S::generation!=gen){
          release(cs);return {Status::Failed,CT_TEXT(EdStale)};
        }
        size_t i=0,out=0;
        while(i<got){
          int k=O::utf8(cs->raw+i,got-i);
          if(!k && i>0 && off+got<fsz)break;
          if(k<=0){release(cs);return {Status::Invalid,CT_TEXT(EdText)};}
          if(cs->raw[i]=='\r'){
            if(i+1==got && i>0 && off+got<fsz)break;
            if(i+1<got && cs->raw[i+1]=='\n'){++i;continue;}
          }
          memcpy(cs->norm+out,cs->raw+i,size_t(k));
          out+=size_t(k);i+=size_t(k);
        }
        emitText(cs->norm,out);
        totalBytes+=i;
        off+=i;
        if(redirSink && redirSink->overflow){release(cs);return {Status::Denied,CT_TEXT(RedirectLimit)};}
      }
    }else if(t.kind==K::Usb){
      const char *rel=t.relative();
      if(!*rel || O::trailing(cs->paths[fi])){release(cs);return O::result(S::Error::NotFile);}
      bool isDir=false;size_t fsz=0;
      auto st=CT::UsbExchange::statPath(rel,isDir,fsz);
      if(st!=S::Error::Ok){release(cs);return O::result(st);}
      if(isDir){release(cs);return O::result(S::Error::NotFile);}
      if(fsz>65536 || totalBytes>65536-fsz){release(cs);return {Status::Denied,CT_TEXT(CatLimit)};}
      uint8_t *ubuf=static_cast<uint8_t*>(malloc(fsz?fsz:1));
      if(!ubuf){release(cs);return {Status::Failed,CT_TEXT(OutOfMemory)};}
      size_t got=0;
      auto re=CT::UsbExchange::readBytes(rel,ubuf,fsz?fsz:1,got);
      if(re!=S::Error::Ok){free(ubuf);release(cs);return O::result(re);}
      for(size_t i=0;i<got;++i){
        if(ubuf[i]==0){free(ubuf);release(cs);return {Status::Invalid,CT_TEXT(EdText)};}
      }
      emitText(reinterpret_cast<const char*>(ubuf),got);
      free(ubuf);
      totalBytes+=got;
      if(redirSink && redirSink->overflow){release(cs);return {Status::Denied,CT_TEXT(RedirectLimit)};}
    }else if(t.kind==K::Connections || t.kind==K::Dev || t.kind==K::Proc){
      size_t vlen=0;
      Result vr=CT::ShellV23::readPublicVirtual(t,O::trailing(cs->paths[fi]),cs->raw,sizeof cs->raw,vlen);
      if(!vr.ok()){release(cs);return vr;}
      if(vlen>65536 || totalBytes>65536-vlen){release(cs);return {Status::Denied,CT_TEXT(CatLimit)};}
      emitText(cs->raw,vlen);
      totalBytes+=vlen;
      if(redirSink && redirSink->overflow){release(cs);return {Status::Denied,CT_TEXT(RedirectLimit)};}
    }else{
      release(cs);return O::result(S::Error::NotFile);
    }
  }
  release(cs);
  if(!redirSink && !lastEndedLf)shellWrite("\r\n");
  shellPrinted=true;
  return {};
}

static CT_NOINLINE Result runCopyV23(const char *args){
  bool recursive=false;
  const char *p=args?args:"";
  while(*p==' ')++p;
  if((!strncmp(p,"-r",2) || !strncmp(p,"-R",2)) && (p[2]==' ' || p[2]==0)){
    recursive=true;
    p+=2;
    while(*p==' ')++p;
  }
  V::Path first{},second{};
  if(!*p || !O::parse(p,first,&second))
    return {Status::Invalid,CT_TEXT(UsageCp)};
  V::Target src,dst;
  if(!src.resolve(cwd(),first) || !dst.resolve(cwd(),second))
    return {Status::Invalid,CT_TEXT(VfsPath)};
#ifdef CT_EXTERNAL_ENDPOINTS
  if(src.endpoint() || dst.endpoint())return beginDevice(src,dst,first,second);
#endif
  if(!dst.writable())return {Status::Denied,CT_TEXT(ReadOnlyNode)};
  if(src.kind==K::Root || src.kind==K::Mnt)return {Status::Denied,CT_TEXT(ReadOnlyNode)};
  if(O::pseudo(first) || !*src.relative())return {Status::Invalid,CT_TEXT(VfsPath)};
  if(src.kind==K::Sd && S::isProtectedPath(src.relative()))
    return {Status::Denied,CT_TEXT(ProtectedFile)};
  if(dst.kind==K::Sd && *dst.relative() && S::isProtectedPath(dst.relative()))
    return {Status::Denied,CT_TEXT(ProtectedFile)};

  const char *srel=src.relative();
  const char *sl=strrchr(srel,'/');
  const char *base=sl?sl+1:srel;

  if(src.kind==K::Connections && dst.kind==K::Connections){
    if(anySshActive())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
    if(O::trailing(first))return O::result(S::Error::NotFile);
    int id=T::resolve(0,srel);
    if(id<0)return {Status::Failed,CT_TEXT(FileOrFolderNotFound)};
    if(T::group(id))return O::result(S::Error::NotFile);
    V::Path drel{};
    if(*dst.relative())strcpy(drel,dst.relative());
    else strcpy(drel,"/");
    if(O::trailing(second) && *dst.relative())strcat(drel,"/");
    int did=*dst.relative()?T::resolve(0,dst.relative()):0;
    if(did>=0 && (did==0 || T::group(did)))return {Status::Failed,CT_TEXT(CopyAlias)};
    auto e=T::create(0,drel,id);
    if(e==T::Error::Exists)return {Status::Failed,CT_TEXT(CopyAlias)};
    if(e==T::Error::Full)return {Status::Failed,CT_TEXT(LoginLimit)};
    return O::result(e);
  }

  if(src.kind==K::Sd && dst.kind==K::Sd){
    bool sDir=false;size_t sSz=0;
    auto sst=S::statPath(srel,sDir,sSz);
    if(sst==S::Error::Ok && sDir){
      if(!recursive)return O::result(S::Error::NotFile);
      return CT::ShellV23::copyDirRecursive(false,srel,dst.relative(),O::trailing(second),base);
    }
    V::Path a{},b{};
    strcpy(a,srel);if(O::trailing(first))strcat(a,"/");
    if(*dst.relative()){strcpy(b,dst.relative());if(O::trailing(second))strcat(b,"/");}
    else strcpy(b,"/");
    return readObject(CT::Action::Copy,true,a,b);
  }

  if(src.kind==K::Usb && dst.kind==K::Sd){
    bool isDir=false;size_t sz=0;
    auto st=CT::UsbExchange::statPath(srel,isDir,sz);
    if(st!=S::Error::Ok)return O::result(st);
    if(isDir){
      if(!recursive)return O::result(S::Error::NotFile);
      return CT::ShellV23::copyDirRecursive(true,srel,dst.relative(),O::trailing(second),base);
    }
    if(O::trailing(first))return O::result(S::Error::NotFile);
    if(sz>65536)return {Status::Denied,CT_TEXT(CatLimit)};
    uint8_t *ubuf=static_cast<uint8_t*>(malloc(sz?sz:1));
    if(!ubuf)return {Status::Failed,CT_TEXT(OutOfMemory)};
    size_t got=0;
    auto re=CT::UsbExchange::readBytes(srel,ubuf,sz?sz:1,got);
    if(re!=S::Error::Ok){free(ubuf);return O::result(re);}
    Result wr=CT::ShellV23::writeNewSdFromMem(dst.relative(),O::trailing(second),base,ubuf,got);
    free(ubuf);
    return wr;
  }

  if((src.kind==K::Connections || src.kind==K::Dev || src.kind==K::Proc) && dst.kind==K::Sd){
    char pub[256];
    size_t pubLen=0;
    Result vr=CT::ShellV23::readPublicVirtual(src,O::trailing(first),pub,sizeof pub,pubLen);
    if(!vr.ok())return vr;
    return CT::ShellV23::writeNewSdFromMem(dst.relative(),O::trailing(second),base,
                                          reinterpret_cast<const uint8_t*>(pub),pubLen);
  }

  if(src.kind==K::Sd && dst.kind==K::Connections){
    if(anySshActive())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
    if(O::trailing(first))return O::result(S::Error::NotFile);
    bool isDir=false;size_t sz=0;
    auto st=S::statPath(srel,isDir,sz);
    if(st!=S::Error::Ok)return O::result(st);
    if(isDir)return O::result(S::Error::NotFile);
    if(sz>V::ConnectionCodec::MaxBytes)return {Status::Invalid,CT_TEXT(InvalidConnectionFormat)};
    struct ImportBuf { char data[V::ConnectionCodec::MaxBytes+1]{}; };
    auto *ib=workspace<ImportBuf>();
    if(!ib)return {Status::Failed,CT_TEXT(OutOfMemory)};
    size_t got=0;
    auto rd=S::readBytes(srel,reinterpret_cast<uint8_t*>(ib->data),V::ConnectionCodec::MaxBytes,got);
    if(rd!=S::Error::Ok){release(ib);return O::result(rd);}
    Profiles::Login parsed{};
    bool ok=V::ConnectionCodec::parse(ib->data,got,parsed);
    release(ib);
    if(!ok)return {Status::Invalid,CT_TEXT(InvalidConnectionFormat)};

    char ctTarget[T::Path]{};
    const char *drel=dst.relative();
    int did=*drel?T::resolve(0,drel):0;
    if(did>=0 && (did==0 || T::group(did))){
      if(!*base)return O::result(T::Error::Invalid);
      int n=*drel?snprintf(ctTarget,sizeof ctTarget,"%s/%s",drel,base)
                 :snprintf(ctTarget,sizeof ctTarget,"%s",base);
      if(n<=0 || size_t(n)>=sizeof ctTarget)return O::result(T::Error::Invalid);
    }else{
      if(O::trailing(second))return O::result(S::Error::NotDir);
      strlcpy(ctTarget,drel,sizeof ctTarget);
    }
    auto e=T::importRecord(0,ctTarget,parsed,false);
    if(e==T::Error::Full)return {Status::Failed,CT_TEXT(LoginLimit)};
    return O::result(e);
  }

  return {Status::Denied,CT_TEXT(SameBackend)};
}

static CT_NOINLINE Result runMkdirV23(const char *args){
  const char *p=args?args:"";
  while(*p==' ')++p;
  bool parents=false;
  if(!strncmp(p,"-p",2) && (p[2]==' ' || p[2]==0)){
    parents=true;p+=2;
    while(*p==' ')++p;
  }
  V::Path raw{};
  if(!*p || !O::parse(p,raw) || raw[0]=='-')return {Status::Invalid,CT_TEXT(UsageMkdir)};
  V::Target src;
  if(!src.resolve(cwd(),raw))return {Status::Invalid,CT_TEXT(VfsPath)};
  if(!src.writable())return {Status::Denied,CT_TEXT(ReadOnlyNode)};
  const char *rel=src.relative();
  if(!*rel || O::pseudo(raw))return {Status::Invalid,CT_TEXT(VfsPath)};
  if(src.kind==K::Connections){
    if(anySshActive())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
    return O::result(parents?T::mkdirP(0,rel):T::mkdir(0,rel));
  }
  if(S::isProtectedPath(rel))return {Status::Denied,CT_TEXT(ProtectedFile)};
  if(parents){
    int created=0;bool partial=false;
    auto e=S::makeDirP(rel,created,partial);
    if(e!=S::Error::Ok){
      if(partial)return {Status::Failed,CT_TEXT(MkdirPartialRollback)};
      return O::result(e);
    }
    if(page==SdBrowser)loadSdDir(sdDir);
    return {};
  }
  auto e=O::checkParent(rel);
  if(e!=S::Error::Ok)return O::result(e);
  auto r=O::result(S::makeDir(rel));
  if(r.ok() && page==SdBrowser)loadSdDir(sdDir);
  return r;
}

static CT_NOINLINE Result runTreeV23(const char *args){
  int maxDepth=2;
  V::Path pathArg{};
  const char *p=args?args:"";
  while(*p==' ')++p;
  if(!strncmp(p,"-L",2) && (p[2]==' ' || (p[2]>='0' && p[2]<='9'))){
    p+=2;
    while(*p==' ')++p;
    V::Path numTok{};
    if(!O::operand(p,numTok,true) || !CT::ShellV23::parseRangeInt(numTok,1,4,maxDepth))
      return {Status::Invalid,CT_TEXT(UsageTree)};
  }
  if(*p){
    if(!O::parse(p,pathArg) || pathArg[0]=='-')return {Status::Invalid,CT_TEXT(UsageTree)};
  }else strcpy(pathArg,".");

  V::Target root;
  if(!root.resolve(cwd(),pathArg))return {Status::Invalid,CT_TEXT(VfsPath)};
  const char *rel=root.relative();
  if(root.kind==K::Sd && *rel && S::isProtectedPath(rel))
    return {Status::Denied,CT_TEXT(ProtectedFile)};

  // Verify target is a directory before printing anything.
  int ctRoot=0;
  if(root.kind==K::Sd){
    bool isDir=true;size_t sz=0;
    auto st=*rel?S::statPath(rel,isDir,sz):S::ensureMounted();
    if(st!=S::Error::Ok)return O::result(st);
    if(!isDir)return O::result(S::Error::NotDir);
  }else if(root.kind==K::Connections){
    ctRoot=*rel?T::resolve(0,rel):0;
    if(ctRoot<0)return O::result(T::Error::Missing);
    if(ctRoot>0 && !T::group(ctRoot))return O::result(S::Error::NotDir);
  }else if(*rel){
    return O::result(S::Error::NotDir);
  }

  auto *sc=workspace<CT::ShellV23::TreeScratch>();
  if(!sc)return {Status::Failed,CT_TEXT(OutOfMemory)};

  int nodes=0;
  bool limitHit=false;
  shellDataWriteLn(root.path);

  auto emitPrefix=[&](int depth,bool last,const char *name,bool isDir){
    char line[96];
    size_t pos=0;
    for(int d=0;d<depth;++d){
      const char *seg=sc->lastFlags[d]?"    ":"|   ";
      if(pos+4<sizeof line){memcpy(line+pos,seg,4);pos+=4;}
    }
    const char *branch=last?"`-- ":"|-- ";
    if(pos+4<sizeof line){memcpy(line+pos,branch,4);pos+=4;}
    snprintf(line+pos,sizeof line-pos,"%s%s",name,isDir?"/":"");
    shellDataWriteLn(line);
  };

  // Fixed mounts (/, /dev, /proc, /mnt) list direct children without crossing mounts.
  if(root.kind==K::Root || root.kind==K::Dev || root.kind==K::Proc || root.kind==K::Mnt){
    char names[8][20]{};
    bool dirs[8]{};
    int cnt=0;
    V::fixed(root.kind,[&](const char *n,bool d){
      if(cnt<8){strlcpy(names[cnt],n,20);dirs[cnt]=d;++cnt;}
    });
    for(int i=0;i<cnt;++i){
      emitPrefix(0,i==cnt-1,names[i],dirs[i]);
      ++nodes;
    }
    release(sc);
    shellPrinted=true;
    return {};
  }

  // Bounded recursion (depth 0..maxDepth-1 <= 3) using PSRAM frames.
  if(root.kind==K::Connections){
    auto walkCt=[&](auto &self,int dirId,int depth)->void{
      if(depth>=maxDepth || limitHit)return;
      int n=T::list(dirId,sc->ctFrames[depth]);
      int start=(n>0 && sc->ctFrames[depth][0]==T::Up)?1:0;
      int count=n-start;
      for(int i=0;i<count;++i){
        if(++nodes>CT::ShellV23::TreeScratch::MaxNodes){limitHit=true;return;}
        int cid=sc->ctFrames[depth][start+i];
        bool grp=T::group(cid);
        const char *nm=T::name(cid);
        char fb[40]{};
        if(!*nm){
          Profiles::Login t{};
          if(Profiles::ssh.read(T::accountIndex(cid),t))snprintf(fb,sizeof fb,"%s@%s",t.user,t.host);
          nm=fb;
        }
        bool last=(i==count-1);
        sc->lastFlags[depth]=last;
        emitPrefix(depth,last,nm,grp);
        if(grp && depth+1<maxDepth)self(self,cid,depth+1);
      }
    };
    walkCt(walkCt,ctRoot,0);
  }else if(root.kind==K::Sd){
    uint32_t gen=S::generation;
    auto walkSd=[&](auto &self,const char *dirRel,int depth)->Result{
      if(depth>=maxDepth || limitHit)return {};
      if(S::generation!=gen)return O::result(S::Error::NoCard);
      size_t cnt=0;bool trunc=false;
      auto e=S::listDir(dirRel,sc->frames[depth],S::MaxEntries,cnt,trunc);
      if(e!=S::Error::Ok)return O::result(e);
      if(trunc)limitHit=true;
      for(size_t i=0;i<cnt;++i){
        if(++nodes>CT::ShellV23::TreeScratch::MaxNodes){limitHit=true;return {};}
        bool last=(i+1==cnt);
        sc->lastFlags[depth]=last;
        emitPrefix(depth,last,sc->frames[depth][i].name,sc->frames[depth][i].isDir);
        if(sc->frames[depth][i].isDir && depth+1<maxDepth){
          if(!S::joinPath(dirRel,sc->frames[depth][i].name,sc->paths[depth],sizeof sc->paths[depth]))
            continue;
          if(S::isProtectedPath(sc->paths[depth]))continue;
          Result sr=self(self,sc->paths[depth],depth+1);
          if(!sr.ok())return sr;
        }
      }
      return {};
    };
    Result sr=walkSd(walkSd,rel,0);
    if(!sr.ok()){release(sc);return sr;}
  }

  release(sc);
  shellPrinted=true;
  if(limitHit)return {Status::Failed,CT_TEXT(TreeLimit)};
  return {};
}

static CT_NOINLINE Result runLessV23(const char *args){
  if(pcFeedback.protocol())return {Status::Denied,CT_TEXT(ManualLocal)};
  V::Path raw{};
  if(!args || !*args || !O::parse(args,raw))return {Status::Invalid,CT_TEXT(UsageLess)};
  V::Target src;
  if(!src.resolve(cwd(),raw))return {Status::Invalid,CT_TEXT(VfsPath)};
  if(O::trailing(raw))return O::result(S::Error::NotFile);
  if(src.kind==K::Sd && S::isProtectedPath(src.relative()))
    return {Status::Denied,CT_TEXT(ProtectedFile)};

  auto *doc=workspace<CT::ShellV23::LessDoc>();
  if(!doc)return {Status::Failed,CT_TEXT(OutOfMemory)};

  const char *base=strrchr(src.path,'/');
  strlcpy(doc->title,base && base[1]?base+1:src.path,sizeof doc->title);

  if(src.kind==K::Sd){
    const char *rel=src.relative();
    if(!*rel){release(doc);return O::result(S::Error::NotFile);}
    bool isDir=false;size_t sz=0;
    auto st=S::statPath(rel,isDir,sz);
    if(st!=S::Error::Ok){release(doc);return O::result(st);}
    if(isDir){release(doc);return O::result(S::Error::NotFile);}
    if(sz>CT::ShellV23::LessDoc::MaxBytes){release(doc);return {Status::Denied,CT_TEXT(CatLimit)};}
    // Stream-read and validate UTF-8 into doc->text.
    uint32_t gen=S::generation;
    size_t off=0,out=0;
    char chunk[260];
    while(off<sz){
      size_t want=sz-off;if(want>256)want=256;
      size_t got=0,curSz=0;
      auto re=S::readChunk(rel,off,chunk,want,got,curSz);
      if(re!=S::Error::Ok || got!=want || curSz!=sz || S::generation!=gen){
        release(doc);return {Status::Failed,CT_TEXT(EdStale)};
      }
      size_t i=0;
      while(i<got){
        int k=O::utf8(chunk+i,got-i);
        if(!k && i>0 && off+got<sz)break;
        if(k<=0){release(doc);return {Status::Invalid,CT_TEXT(EdText)};}
        if(chunk[i]=='\r'){
          if(i+1==got && i>0 && off+got<sz)break;
          if(i+1<got && chunk[i+1]=='\n'){++i;continue;}
        }
        if(out+size_t(k)>=sizeof doc->text){release(doc);return {Status::Denied,CT_TEXT(CatLimit)};}
        memcpy(doc->text+out,chunk+i,size_t(k));
        out+=size_t(k);i+=size_t(k);
      }
      off+=i;
    }
    doc->text[out]=0;
  }else if(src.kind==K::Connections || src.kind==K::Dev || src.kind==K::Proc){
    size_t vlen=0;
    Result vr=CT::ShellV23::readPublicVirtual(src,false,doc->text,sizeof doc->text,vlen);
    if(!vr.ok()){release(doc);return vr;}
  }else{
    release(doc);return O::result(S::Error::NotFile);
  }
  openShellLess(doc);
  return {};
}

static CT_NOINLINE Result runHeadTailV23(bool isTail,const char *args){
  int lines=10;
  const char *p=args?args:"";
  while(*p==' ')++p;
  if(!strncmp(p,"-n",2) && (p[2]==' ' || (p[2]>='0' && p[2]<='9'))){
    p+=2;while(*p==' ')++p;
    V::Path numTok{};
    if(!O::operand(p,numTok,true) || !CT::ShellV23::parseRangeInt(numTok,1,1000,lines))
      return {Status::Invalid,isTail?CT_TEXT(UsageTail):CT_TEXT(UsageHead)};
  }
  V::Path raw{};
  if(!*p || !O::parse(p,raw) || raw[0]=='-')
    return {Status::Invalid,isTail?CT_TEXT(UsageTail):CT_TEXT(UsageHead)};
  V::Target src;
  if(!src.resolve(cwd(),raw))return {Status::Invalid,CT_TEXT(VfsPath)};
  if(O::trailing(raw))return O::result(S::Error::NotFile);
  if(src.kind==K::Sd && S::isProtectedPath(src.relative()))
    return {Status::Denied,CT_TEXT(ProtectedFile)};

  bool lastEndedLf=true;
  bool emittedAny=false;
  auto emitSlice=[&](const char *buf,size_t len){
    size_t totalLines=0;
    for(size_t i=0;i<len;++i)if(buf[i]=='\n')++totalLines;
    if(len && buf[len-1]!='\n')++totalLines;
    size_t skip=(isTail && totalLines>size_t(lines))?(totalLines-size_t(lines)):0;
    size_t curLine=0,printed=0;
    for(size_t i=0;i<len;++i){
      char c=buf[i];
      if(curLine>=skip && (isTail || printed<size_t(lines))){
        if(!redirSink && c!='\n' && c!='\t' && (uint8_t(c)<32 || c==127))c='?';
        shellDataWrite(&c,1);
        emittedAny=true;
        lastEndedLf=(c=='\n');
      }
      if(buf[i]=='\n'){
        if(curLine>=skip)++printed;
        ++curLine;
      }
    }
  };

  if(src.kind==K::Connections || src.kind==K::Dev || src.kind==K::Proc){
    char vbuf[256];
    size_t vlen=0;
    Result vr=CT::ShellV23::readPublicVirtual(src,false,vbuf,sizeof vbuf,vlen);
    if(!vr.ok())return vr;
    emitSlice(vbuf,vlen);
    if(!redirSink && emittedAny && !lastEndedLf)shellWrite("\r\n");
    shellPrinted=true;
    return {};
  }
  if(src.kind!=K::Sd || !*src.relative())return O::result(S::Error::NotFile);
  const char *rel=src.relative();
  bool isDir=false;size_t sz=0;
  auto st=S::statPath(rel,isDir,sz);
  if(st!=S::Error::Ok)return O::result(st);
  if(isDir)return O::result(S::Error::NotFile);
  if(sz>1048576)return {Status::Denied,CT_TEXT(FileTooLarge)};
  uint32_t gen=S::generation;

  size_t skipLines=0;
  if(isTail && sz>0){
    // Pass 1: count lines and validate UTF-8 cleanly without loading full file into RAM.
    size_t totalLines=0,off=0;
    bool endedLf=true;
    char rawBuf[260];
    while(off<sz){
      size_t want=sz-off;if(want>256)want=256;
      size_t got=0,curSz=0;
      auto re=S::readChunk(rel,off,rawBuf,want,got,curSz);
      if(re!=S::Error::Ok || got!=want || curSz!=sz || S::generation!=gen)
        return {Status::Failed,CT_TEXT(EdStale)};
      size_t i=0;
      while(i<got){
        int k=O::utf8(rawBuf+i,got-i);
        if(!k && i>0 && off+got<sz)break;
        if(k<=0)return {Status::Invalid,CT_TEXT(EdText)};
        if(rawBuf[i]=='\r'){
          if(i+1==got && i>0 && off+got<sz)break;
          if(i+1<got && rawBuf[i+1]=='\n'){++i;continue;}
        }
        endedLf=(rawBuf[i]=='\n');
        if(endedLf)++totalLines;
        i+=size_t(k);
      }
      off+=i;
    }
    if(!endedLf)++totalLines;
    if(totalLines>size_t(lines))skipLines=totalLines-size_t(lines);
  }

  // Pass 2 (or single pass for head): stream desired lines.
  size_t off=0,curLine=0,printedLines=0,emittedBytes=0;
  char rawBuf[260];
  while(off<sz){
    if(!isTail && printedLines>=size_t(lines))break;
    size_t want=sz-off;if(want>256)want=256;
    size_t got=0,curSz=0;
    auto re=S::readChunk(rel,off,rawBuf,want,got,curSz);
    if(re!=S::Error::Ok || got!=want || curSz!=sz || S::generation!=gen)
      return {Status::Failed,CT_TEXT(EdStale)};
    size_t i=0;
    while(i<got){
      if(!isTail && printedLines>=size_t(lines))break;
      int k=O::utf8(rawBuf+i,got-i);
      if(!k && i>0 && off+got<sz)break;
      if(k<=0)return {Status::Invalid,CT_TEXT(EdText)};
      if(rawBuf[i]=='\r'){
        if(i+1==got && i>0 && off+got<sz)break;
        if(i+1<got && rawBuf[i+1]=='\n'){++i;continue;}
      }
      bool emit=(curLine>=skipLines && (isTail || printedLines<size_t(lines)));
      if(emit){
        if(emittedBytes+size_t(k)>65536)return {Status::Denied,CT_TEXT(CatLimit)};
        if(k==1 && !redirSink && rawBuf[i]!='\n' && rawBuf[i]!='\t' &&
           (uint8_t(rawBuf[i])<32 || rawBuf[i]==127)){
          char q='?';shellDataWrite(&q,1);
        }else{
          shellDataWrite(rawBuf+i,size_t(k));
        }
        emittedBytes+=size_t(k);
        emittedAny=true;
        lastEndedLf=(rawBuf[i]=='\n');
        if(redirSink && redirSink->overflow)return {Status::Denied,CT_TEXT(RedirectLimit)};
      }
      if(rawBuf[i]=='\n'){
        if(curLine>=skipLines)++printedLines;
        ++curLine;
      }
      i+=size_t(k);
    }
    off+=i;
  }
  if(!redirSink && emittedAny && !lastEndedLf)shellWrite("\r\n");
  shellPrinted=true;
  return {};
}

static CT_NOINLINE Result runDfV23(const char *args){
  V::Path raw{};
  const char *p=args?args:"";
  while(*p==' ')++p;
  if(*p){
    if(!O::parse(p,raw))return {Status::Invalid,CT_TEXT(UsageDf)};
  }else strcpy(raw,"/mnt/sd");
  V::Target target;
  if(!target.resolve(cwd(),raw))return {Status::Invalid,CT_TEXT(VfsPath)};
  if(target.kind!=K::Sd)return {Status::Denied,CT_TEXT(UsageDf)};
  S::SpaceInfo sp{};
  auto e=S::statFs(sp);
  if(e!=S::Error::Ok)return O::result(e);
  char tot[16],usd[16],avl[16],line[64];
  CT::ShellV23::formatBytesHuman(sp.total,tot,sizeof tot);
  CT::ShellV23::formatBytesHuman(sp.used,usd,sizeof usd);
  CT::ShellV23::formatBytesHuman(sp.free,avl,sizeof avl);
  unsigned pct=sp.total?unsigned((sp.used*100ULL)/sp.total):0;
  shellDataWriteLn("Filesystem  Total   Used  Avail Use%");
  snprintf(line,sizeof line,"/mnt/sd  %7s %6s %6s %3u%%",tot,usd,avl,pct);
  shellDataWriteLn(line);
  shellPrinted=true;
  return {};
}

static Result runFreeV23(){
#ifdef ARDUINO_ARCH_ESP32
  uint32_t ramTot=ESP.getHeapSize(),ramFree=ESP.getFreeHeap();
  uint32_t psTot=ESP.getPsramSize(),psFree=ESP.getFreePsram();
#else
  uint32_t ramTot=327680,ramFree=ESP.getFreeHeap();
  uint32_t psTot=ESP.getPsramSize(),psFree=ESP.getFreePsram();
#endif
  uint32_t ramUsed=ramTot>=ramFree?ramTot-ramFree:0;
  uint32_t psUsed=psTot>=psFree?psTot-psFree:0;
  char line[64];
  shellDataWriteLn("          total       used       free");
  snprintf(line,sizeof line,"RAM   %9lu  %9lu  %9lu",(unsigned long)ramTot,(unsigned long)ramUsed,(unsigned long)ramFree);
  shellDataWriteLn(line);
  snprintf(line,sizeof line,"PSRAM %9lu  %9lu  %9lu",(unsigned long)psTot,(unsigned long)psUsed,(unsigned long)psFree);
  shellDataWriteLn(line);
  shellPrinted=true;
  return {};
}

static Result runUptimeV23(){
  uint64_t s=V::uptimeSeconds();
  uint64_t days=s/86400ULL;
  unsigned h=unsigned((s%86400ULL)/3600ULL);
  unsigned m=unsigned((s%3600ULL)/60ULL);
  unsigned sec=unsigned(s%60ULL);
  char line[64];
  if(days)snprintf(line,sizeof line,"up %llud %02u:%02u:%02u (%llus)",(unsigned long long)days,h,m,sec,(unsigned long long)s);
  else snprintf(line,sizeof line,"up %02u:%02u:%02u (%llus)",h,m,sec,(unsigned long long)s);
  shellDataWriteLn(line);
  shellPrinted=true;
  return {};
}

static Result runDateV23(){
  struct tm t{};
  if(!Clock::currentLocal(t)){
    shellDataWriteLn(CT_TEXT(DateUnsynced));
    shellPrinted=true;
    return {};
  }
  char line[48];
  snprintf(line,sizeof line,"%04d-%02d-%02d %02d:%02d:%02d CST",
           t.tm_year+1900,t.tm_mon+1,t.tm_mday,t.tm_hour,t.tm_min,t.tm_sec);
  shellDataWriteLn(line);
  shellPrinted=true;
  return {};
}

static CT_NOINLINE Result runSha256V23(const char *args){
  V::Path raw{};
  if(!args || !*args || !O::parse(args,raw))return {Status::Invalid,CT_TEXT(UsageSha256)};
  V::Target src;
  if(!src.resolve(cwd(),raw))return {Status::Invalid,CT_TEXT(VfsPath)};
  if(O::trailing(raw))return O::result(S::Error::NotFile);
  if(src.kind==K::Sd && S::isProtectedPath(src.relative()))
    return {Status::Denied,CT_TEXT(ProtectedFile)};

  Profiles::Sha256 ctx;
  ctx.init();
  if(src.kind==K::Sd){
    const char *rel=src.relative();
    if(!*rel)return O::result(S::Error::NotFile);
    bool isDir=false;size_t sz=0;
    auto st=S::statPath(rel,isDir,sz);
    if(st!=S::Error::Ok)return O::result(st);
    if(isDir)return O::result(S::Error::NotFile);
    if(sz>1048576)return {Status::Denied,CT_TEXT(FileTooLarge)};
    uint32_t gen=S::generation;
    size_t off=0;
    char buf[256];
    while(off<sz){
      size_t want=sz-off;if(want>sizeof buf)want=sizeof buf;
      size_t got=0,curSz=0;
      auto re=S::readChunk(rel,off,buf,want,got,curSz);
      if(re!=S::Error::Ok || got!=want || curSz!=sz || S::generation!=gen)
        return {Status::Failed,CT_TEXT(EdStale)};
      ctx.update(reinterpret_cast<const uint8_t*>(buf),got);
      off+=got;
    }
  }else if(src.kind==K::Connections || src.kind==K::Dev || src.kind==K::Proc){
    char vbuf[256];
    size_t vlen=0;
    Result vr=CT::ShellV23::readPublicVirtual(src,false,vbuf,sizeof vbuf,vlen);
    if(!vr.ok())return vr;
    ctx.update(reinterpret_cast<const uint8_t*>(vbuf),vlen);
  }else{
    return O::result(S::Error::NotFile);
  }
  uint8_t digest[32];
  ctx.finish(digest);
  char hex[65];
  static constexpr char Hex[]="0123456789abcdef";
  for(int i=0;i<32;++i){hex[i*2]=Hex[digest[i]>>4];hex[i*2+1]=Hex[digest[i]&15];}
  hex[64]=0;
  char line[280];
  snprintf(line,sizeof line,"%s  %s",hex,src.path);
  shellDataWriteLn(line);
  shellPrinted=true;
  return {};
}

static Result runIpV23(){
  if(!Net::online()){
    shellDataWriteLn(CT_TEXT(WifiNotConnected));
    shellPrinted=true;
    return {};
  }
  char line[80];
  snprintf(line,sizeof line,"wlan0: UP (%s)",Net::ssid);
  shellDataWriteLn(line);
  snprintf(line,sizeof line,"inet %s mask %s",
           WiFi.localIP().toString().c_str(),WiFi.subnetMask().toString().c_str());
  shellDataWriteLn(line);
  snprintf(line,sizeof line,"gw %s",WiFi.gatewayIP().toString().c_str());
  shellDataWriteLn(line);
  shellPrinted=true;
  return {};
}

static CT_NOINLINE Result objects(CT::Action action,const char *args){
  using A=CT::Action;
  if(action==A::SdRemove)return {Status::Denied,CT_TEXT(MigrateRm)};
  if(action==A::CtBrowse)return {Status::Denied,CT_TEXT(MigrateCdRoot)};
  if(action==A::SdBrowse)return {Status::Denied,CT_TEXT(MigrateCdSd)};
  if(action==A::List)return runLsV23(args);
  if(action==A::Cat)return runCatV23(args);
  if(action==A::Copy)return runCopyV23(args);
  if(action==A::Mkdir)return runMkdirV23(args);
  while(*args==' ')++args;
  bool pair=action==A::Move;
  V::Path first{},second{};
  if(*args && !O::parse(args,first,pair?&second:nullptr))
    return {Status::Invalid,pair?CT_TEXT(UsageMv):CT_TEXT(VfsPath)};
  if(action==A::Pwd)return {Status::Ok,cwd()};
  if(action==A::ChangeDir){
    if(!*first)strcpy(first,"/home");
    else if(!strcmp(first,"-")){
      if(!*shellPrevDir)return {Status::Failed,CT_TEXT(NoPreviousDir)};
      if(previousGeneration!=UINT32_MAX &&
         (S::ensureMounted()!=S::Error::Ok || !S::sameMedium(previousGeneration,previousSerial))){
        shellPrevDir[0]=0;return {Status::Failed,CT_TEXT(MountLost)};
      }
      strlcpy(first,shellPrevDir,sizeof first);
    }
  }
  if(!*first)return {Status::Invalid,action==A::ChangeDir?CT_TEXT(UsageCd):action==A::Copy?CT_TEXT(UsageCp):
      action==A::Cat?CT_TEXT(UsageCat):action==A::Ed?CT_TEXT(UsageEd):action==A::Touch?CT_TEXT(UsageTouch):CT_TEXT(UsageRm)};
  V::Target src,dst;
  const Result bad{Status::Invalid,CT_TEXT(VfsPath)};
  if(!src.resolve(cwd(),first))return bad;
  if(pair && (!dst.resolve(cwd(),second) || src.kind!=dst.kind))
    return {Status::Denied,CT_TEXT(SameBackend)};
  bool sd=src.kind==K::Sd;
  const char *rel=src.relative();
  if(src.home && !strcmp(src.path,"/home") && action!=A::ChangeDir)
    return {Status::Denied,CT_TEXT(ProtectedFile)};
  if(action==A::ChangeDir){
    V::Path &oldCwd=second;
    strlcpy(oldCwd,cwd(),sizeof oldCwd);
    auto oldGen=sdContext()?mountedGeneration:UINT32_MAX;
    auto oldSerial=mountedSerial;
    if(src.home && !strcmp(src.path,"/home")){
      selectMount(K::Home);sdDir[0]=0;
    }else if(sd){
      auto e=loadSdDir(rel);
      if(e!=S::Error::Ok){
        if(page==SdBrowser)loadSdDir(sdDir);
        return O::result(e);
      }
      selectMount(src.home?K::Home:K::Sd);
      sdRow=sdCount || !*sdDir?0:-1;
      if(!shellActive){
        if(page!=SdBrowser && page!=SdViewer)sdReturn=page;
        go(SdBrowser);
      }
    }else if(src.kind==K::Usb){
      bool isDir=false;size_t sz=0;
      auto e=CT::UsbExchange::statPath(rel,isDir,sz);
      if(e!=S::Error::Ok)return O::result(e);
      if(!isDir)return O::result(S::Error::NotDir);
      selectMount(K::Usb);
      strlcpy(usbDir,rel,sizeof usbDir);
      if(!shellActive && (page==Accounts || page==SdBrowser || page==SdViewer))go(Home);
    }else if(src.kind==K::Connections){
      int id=*rel?T::resolve(0,rel):0;
      if(id!=0 && !T::group(id))return O::result(T::Error::Missing);
      selectMount(K::Connections);ctDir=id;accountSearch={};
      if(!shellActive)openAccounts();
    }else{
      if(*rel)return O::result(S::Error::NotDir);
      selectMount(src.kind);
      if(!shellActive && (page==Accounts || page==SdBrowser || page==SdViewer))go(Home);
    }
    if(shellActive && strcmp(oldCwd,cwd())){
      strlcpy(shellPrevDir,oldCwd,sizeof shellPrevDir);
      previousGeneration=oldGen;previousSerial=oldSerial;
    }
    prefix.reset();
    return {};
  }
  if(!src.writable()){
    if(action==A::Cat && !O::trailing(first)){
      auto r=V::snapshot(src);
      if(!shellActive && r.ok()){
        auto opened=openLocalShell(false);
        if(!opened.ok())return opened;
        shellWriteLn(r.message);shellPrompt();return {};
      }
      return r;
    }
    return {Status::Denied,CT_TEXT(ReadOnlyNode)};
  }
  if(!*rel || O::pseudo(first) || (action==A::Mkdir && !strncmp(first,"-p ",3)) ||
     (action==A::Remove && first[0]=='-' && strchr(first,' ')))return bad;
  if(action==A::Remove && !sd && strspn(first,"0123456789")==strlen(first))
    return {Status::Invalid,CT_TEXT(NumericRemoval)};
  // Pass normalized backend-relative paths and explicitly use backend root.
  auto operand=[](const V::Target &node,const char *raw,V::Path &out){
    const char *p=node.relative();
    if(!*p){strcpy(out,"/");return;}
    bool slash=O::trailing(raw);
    strcpy(out,p);
    if(slash)strcat(out,"/");
  };
  operand(src,first,first);
  if(pair)operand(dst,second,second);
  const char *a=first,*b=second;
  if(action==A::Cat || action==A::Copy || action==A::Ed)return readObject(action,sd,a,b);
  if(!sd){
    if(anySshActive())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
    if(action==A::Touch){
      auto e=T::create(0,a);
      if(e==T::Error::Full)return {Status::Failed,CT_TEXT(LoginLimit)};
      return O::result(e);
    }
    int id=T::resolve(0,a);
    if(id<0)return O::result(T::Error::Missing);
    if(action==A::Remove)return confirmCt(id);
    return O::result(T::move(id,0,b));
  }
  Result r;
  if(action==A::Move){
    O::Path sa{},sb{};
    if(!O::sdPath("",a,sa) || !O::sdPath("",b,sb))return bad;
    if(S::isProtectedPath(sa) || (*sb && S::isProtectedPath(sb)))
      return {Status::Denied,CT_TEXT(ProtectedFile)};
    r=O::moveSd("",a,b);
  }else{
    O::Path resolved;
    if(!O::sdPath("",a,resolved) || !*resolved)return bad;
    if(S::isProtectedPath(resolved))return {Status::Denied,CT_TEXT(ProtectedFile)};
    if(action==A::Remove){
      bool folder;size_t size;
      auto e=S::statPath(resolved,folder,size);
      if(e!=S::Error::Ok)return O::result(e);
      if(!folder && O::trailing(a))return O::result(S::Error::NotDir);
      return confirmSd(resolved,folder,size);
    }
    auto e=O::checkParent(resolved);
    if(e!=S::Error::Ok)return O::result(e);
    r=O::result(O::trailing(a)?S::Error::NotFile:S::touchFile(resolved));
  }
  if(r.ok() && action==A::Move && *sdDir){
    bool dir=false;size_t size;
    if(S::statPath(sdDir,dir,size)!=S::Error::Ok || !dir){
      sdDir[0]=0;sdRow=0;r.message=CT_TEXT(CwdReset);
    }
  }
  if(r.ok() && page==SdBrowser)loadSdDir(sdDir);
  return r;
}
static S::Error sdFile(const char *file,O::Path &out){
  if(!shellActive && location==K::Root && *file!='/' && *file!='~' && strncmp(file,"mnt/",4))
    return S::resolveReadPath(file,out,sizeof out);
  V::Target target;
  if(!target.resolve(cwd(),file) || target.kind!=K::Sd || !*target.relative())return S::Error::InvalidPath;
  strcpy(out,target.relative());return S::Error::Ok;
}
static bool staleCard(){
  return sdContext() && (S::ensureMounted()!=S::Error::Ok ||
      !S::sameMedium(mountedGeneration,mountedSerial));
}
static CT_NOINLINE Result performAccounts(){
  if(shellActive){
    if(!Profiles::ssh.count)shellWriteLn(CT_TEXT(NoSavedSshAccounts));
    else{
      char line[80];
      for(int i=0;i<Profiles::ssh.count;++i){
        Profiles::Login t{};
        if(!Profiles::ssh.read(i,t))continue;
        if(t.alias[0])
          snprintf(line,sizeof line,"%2d. %-10.10s %.12s@%.18s:%u %s",
                   i+1,t.alias,t.user,t.host,t.port,!t.configured()?"[-]":t.usesKey()?"[K]":"[P]");
        else
          snprintf(line,sizeof line,"%2d. %.14s@%.20s:%u %s",
                   i+1,t.user,t.host,t.port,t.usesKey()?"[K]":"[P]");
        shellWriteLn(line);
      }
    }
    shellPrinted=true;return {};
  }
  switchDirectory(false);ctDir=0;Sound::play(Sound::Confirm);openAccounts();return {};
}
static CT_NOINLINE Result performSshCopyId(const char *args){
  if(!*args || strchr(args,' ') || strchr(args,'@') || strchr(args,':'))
    return {Status::Invalid,CT_TEXT(UsageSshCopyId)};
  O::Path target;
  if(!O::parse(args,target))return {Status::Invalid,CT_TEXT(UsageSshCopyId)};
  int idx=strchr(target,'/')?V::connection(cwd(),target):Profiles::accountByAlias(target);
  Profiles::Login t{};
  if(idx<0 || !Profiles::ssh.read(idx,t))
    return {Status::Failed,CT_TEXT(UnknownAlias)};
  if(!t.configured())return {Status::Denied,CT_TEXT(DraftFields)};
  if(!Profiles::hasKey())return {Status::Failed,CT_TEXT(NoDeviceKeyRunKeygen)};
  int liveSlot=-1;
  for(int i=0;i<Remote::MaxSessions;++i){
    if(sshSlots[i].sess.isLive() && sshSlots[i].term &&
       !strcmp(sshSlots[i].meta.alias,t.alias) &&
       !strcmp(sshSlots[i].meta.host,t.host) &&
       sshSlots[i].meta.port==t.port &&
       !strcmp(sshSlots[i].meta.user,t.user)){
      liveSlot=i;
      break;
    }
  }
  if(liveSlot<0)return {Status::Denied,CT_TEXT(ConnectTargetSshFirst)};
  return askSession(liveSlot,true);
}
#if CT_FEATURE_PING
static CT_NOINLINE Result performPing(const char *args){
  CT::Ping::Request req{};
  Result parsed=CT::Ping::parseArgs(args,req);
  if(!parsed.ok())return parsed;
  Result started=CT::Ping::start(req,Net::online());
  if(started.status!=Status::Pending)return started;
  if(!shellActive){
    Result sr=openLocalShell(false);
    if(!sr.ok()){CT::Ping::cancel();return sr;}
  }
  char hdr[96];
  snprintf(hdr,sizeof hdr,"PING %s (%s): %u packets",req.host,CT::Ping::targetIp(),unsigned(req.count));
  shellWriteLn(hdr);
  shellPrinted=true;
  return started;
}
#endif
#if CT_FEATURE_SCP
static CT_NOINLINE Result performScp(const char *args){
  CT::Scp::Spec spec{};
  Result parsed=CT::Scp::parseArgs(args,cwd(),spec);
  if(!parsed.ok())return parsed;
  int activeSsh=0;
  for(int i=0;i<Remote::MaxSessions;++i)if(!sshSlots[i].sess.isIdle())++activeSsh;
  Result started=CT::Scp::start(spec,false,Net::online(),activeSsh,
                                ESP.getFreeHeap(),ESP.getMaxAllocHeap());
  if(started.status==Status::Confirm){
    scpPendingSpec=spec;scpAwaitConfirm=true;scpConfirmGen=S::generation;
    if(!shellActive){
      Result sr=openLocalShell(false);
      if(!sr.ok()){scpAwaitConfirm=false;return sr;}
    }
    overwritePrompt();
    shellPrinted=true;
    return started;
  }
  if(started.status!=Status::Pending)return started;
  scpPendingSpec=spec;
  if(!shellActive){
    Result sr=openLocalShell(false);
    if(!sr.ok()){CT::Scp::cancel();return sr;}
  }
  shellPrinted=true;
  return started;
}
#endif
static CT_NOINLINE Result performAccountLogin(CT::Action action,const char *args){
  using A=CT::Action;
  if(action==A::EditAccount){
    formId=T::Missing;
    if(location!=K::Root && location!=K::Connections)return {Status::Denied,CT_TEXT(CtOnly)};
    if(T::damaged)return {Status::Denied,CT_TEXT(TreeDamaged)};
    if(anySshActive())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
    if(!*args || (!strchr(args,'@') && Profiles::validAlias(args))){
      addressReturn=page;alias.set(args);user.clear();host.clear();port.set("22");
      useKeyAuth=useSaved=false;focus=*args?1:0;Sound::play(Sound::Confirm);go(Address);return {};
    }
  }
  if(action==A::Login && *args && !strchr(args,'@') && (!strchr(args,' ') || *args=='"')){
    O::Path target;
    if(!O::parse(args,target))return {Status::Invalid,CT_TEXT(UsageSsh)};
    int idx=strchr(target,'/')?V::connection(cwd(),target):Profiles::accountByAlias(target);
    Profiles::Login t{};
    if(idx<0 || !Profiles::ssh.read(idx,t))
      return {Status::Failed,CT_TEXT(UnknownAlias)};
    if(!t.configured())return {Status::Denied,CT_TEXT(DraftFields)};
    setFields(t);useSaved=true;
  }else{
    bool kf=false;char p[6]{};
    Profiles::Login spec{};
    auto kind=action==A::Login?CT::SshSpec::Temporary:CT::SshSpec::Form;
    if(!CT::parseSshSpec(kind,args,kf,spec.alias,sizeof spec.alias,spec.user,sizeof spec.user,
                         spec.host,sizeof spec.host,p,sizeof p))
      return {Status::Invalid,action==A::EditAccount || !strncmp(args,"-a ",3)?
              CT_TEXT(UsageAdd):CT_TEXT(UsageSshKAliasUserHost)};
    spec.port=parsePort(p);
    if(kf)strlcpy(spec.password,Profiles::Login::KeyMarker,sizeof spec.password);
    if(action==A::Login){
      Result r=connect(&spec);
      Profiles::wipe(&spec,sizeof spec);
      return r;
    }
    setFields(spec);
    addressReturn=Accounts;focus=0;Sound::play(Sound::Confirm);go(Address);return {};
  }
  return connect();
}
static CT_NOINLINE Result performSdView(const char *args){
  if(!*args)return {Status::Invalid,CT_TEXT(UsageViewPath)};
  static char norm[CT::Storage::MaxPath];
  norm[0]=0;
  V::Path file;
  if(!O::parse(args,file) || O::trailing(file))return {Status::Invalid,CT_TEXT(InvalidSdPath)};
  if(file[0]=='~')return {Status::Invalid,CT_TEXT(TildeMovedToConnections)};
  auto rerr=sdFile(file,norm);
  if(rerr!=CT::Storage::Error::Ok)
    return {rerr==CT::Storage::Error::InvalidPath?Status::Invalid:Status::Failed,
            CT::Storage::errorMessage(rerr)};
  if(shellActive){
    size_t got=0,fs=0;
    auto err=CT::Storage::readChunk(norm,0,viewChunk,sizeof viewChunk-1,got,fs);
    if(err!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(err)};
    viewChunk[got]=0;
    if(!fs){shellWriteLn(CT_TEXT(EmptyFile));}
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
      if(fs>got)shellWriteLn(CT_TEXT(ViewTruncated));
    }
    shellPrinted=true;return {};
  }
  Page ret=(page==SdBrowser || page==SdViewer || page==ScriptConfirm)?sdReturn:page;
  auto err=openSdViewer(norm,false);
  if(err!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(err)};
  sdReturn=ret;
  Sound::play(Sound::Confirm);go(SdViewer);return {};
}
static CT_NOINLINE Result performSdSource(const char *args){
  if(!*args)return {Status::Invalid,CT_TEXT(UsageSourcePath)};
  V::Path file;O::Path resolved;
  char absolute[S::MaxPath+2];
  if(!O::parse(args,file) || O::trailing(file))return {Status::Invalid,CT_TEXT(InvalidSdPath)};
  if(file[0]=='~')return {Status::Invalid,CT_TEXT(TildeMovedToConnections)};
  const char *target=file;
  if(!strcmp(file,"%")){
    if(page!=SdViewer || !viewPath[0] || viewMedium!=S::generation)return {Status::Invalid,CT_TEXT(NoOpenFile)};
    snprintf(absolute,sizeof absolute,"/%s",viewPath);target=absolute;
  }else{
    auto error=sdFile(file,resolved);
    if(error!=S::Error::Ok)return O::result(error);
    snprintf(absolute,sizeof absolute,"/%s",resolved);target=absolute;
  }
  static CT::Script::Plan draftPlan;
  draftPlan.clear();
  Result r=CT::Script::check(target,context(),Net::online(),ESP.getFreePsram(),draftPlan);
  if(!r.ok())return r;
  if(scriptOp.active())scriptOp.update(scriptOp.serial,Status::Cancelled,CT_TEXT(Replaced));
  scriptMedium=S::generation;scriptRevision=T::revision;
  scriptPlan=draftPlan;
  draftPlan.clear();
  scriptSshOp=0;
  scriptAppliedNote[0]=0;
  scriptReturn=(page==ScriptConfirm)?scriptReturn:page;
  scriptOp.begin(millis());
  scriptOp.update(scriptOp.serial,Status::Confirm,CT_TEXT(ConfirmOnDevice));
  Sound::play(Sound::Confirm);
  go(ScriptConfirm);
  return scriptOp.result;
}
static CT_NOINLINE Result performBackupLoad(const char *args){
  backupSearch={};
  Page ret=(page==BackupSavePage || page==BackupListPage || page==BackupLoadPage)?backupReturn:page;
  if(*args){
    if(*args=='~')return {Status::Invalid,CT_TEXT(TildeMovedToConnections)};
    V::Target target;
    auto rst=CT::Backup::Status::Ok;
    if(strchr(args,'/')){
      if(!target.resolve(cwd(),args) || target.kind!=K::Sd || !*target.relative() || O::trailing(args))
        return {Status::Invalid,CT_TEXT(VfsPath)};
      strcpy(backupPath,target.relative());
    }else rst=CT::Backup::resolveLoadPath(args,backupPath,sizeof backupPath);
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
    return {Status::Confirm,CT_TEXT(EnterBackupPassphraseOnDevice)};
  }
  auto merr=CT::Storage::ensureMounted();
  if(merr!=CT::Storage::Error::Ok)return {Status::Failed,CT::Storage::errorMessage(merr)};
  auto lerr=loadBackupEntries();
  if(lerr!=CT::Storage::Error::Ok || !backupCount){
    if(page==SdBrowser)loadSdDir(sdDir);
    return {Status::Failed,CT_TEXT(NoBackups)};
  }
  backupReturn=ret;backupRow=int(backupCount)-1; // newest at bottom/end
  Sound::play(Sound::Confirm);
  go(BackupListPage);
  return {};
}
static CT_NOINLINE Result performHistory(const char *args){
  auto mode=shellActive?CT::History::Mode::Shell:CT::History::Mode::Vi;
  if(!strcmp(args,"list")){
    int total=CT::History::count(mode);
    if(!total){
      if(shellActive){shellWriteLn(CT_TEXT(NoHistory));shellPrinted=true;return {};}
      return {Status::Ok,CT_TEXT(NoHistory)};
    }
    if(shellActive){
      for(int i=total-1,num=1;i>=0;--i,++num){
        char line[CT::History::MaxLine+16];
        snprintf(line,sizeof line,"%2d  %s",num,CT::History::at(mode,i));
        shellWriteLn(line);
      }
      shellPrinted=true;
      return {};
    }
    static char viHist[96];
    if(total==1)snprintf(viHist,sizeof viHist,"1  %s",CT::History::at(mode,0));
    else snprintf(viHist,sizeof viHist,"#1-%d: %s",total,CT::History::at(mode,0));
    return {Status::Ok,viHist};
  }
  historyMode=mode;
  historyTarget=CT::History::target();
  historyReturn=page==HistoryConfirm?historyReturn:page;
  Sound::play(Sound::Confirm);
  go(HistoryConfirm);
  return {Status::Confirm,CT_TEXT(ConfirmOnDevice)};
}
// Resolve navigation in the UI adapter. The engine and modules know no pages.
static Result perform(CT::Action action,const char *args){
  using A=CT::Action;
  auto display=[](Page target)->Result{Sound::play(Sound::Confirm);go(target);return {};};
  if(action!=A::Lock && action!=A::Sleep && staleCard()){
    leaveSd();
    return {Status::Failed,CT_TEXT(MountLost)};
  }
  switch(action){
    case A::Man:{
      if(pcFeedback.protocol())return {Status::Denied,CT_TEXT(ManualLocal)};
      if(!*args){
        if(shellActive){
          shellWriteLn(shellUsageText(*CT::commands.find("man")));
          shellPrinted=true;
          return {};
        }
        return {Status::Ok,CT_TEXT(UsageMan)};
      }
      const char *target=args;
      if(shellActive){
        if(*target==':')return {Status::Denied,CT_TEXT(ShellNoColon)};
        const auto *entry=CT::commands.find(target,CT::Origin::Shell);
        if(!entry){
          const auto *any=CT::commands.find(target);
          if(any){
            if(any->policy&CT::LegacyBlocked)
              return {Status::Denied,!strcmp(any->name,"ct")?CT_TEXT(MigrateCdRoot):
                      !strcmp(any->name,"sd")?CT_TEXT(MigrateCdSd):CT_TEXT(MigrateRm)};
            return {Status::Denied,CT_TEXT(UseInViMode)};
          }
          return {Status::Unknown,CT_TEXT(ShellUnknownCommand)};
        }
        if((entry->policy&CT::NotBuilt) || !entry->manual)return {Status::Denied,CT_TEXT(FeatureNotBuilt)};
        openShellManual(entry);return {};
      }
      // Vi :man optionally accepts one leading ':' as a manual argument only.
      if(*target==':' && target[1] && target[1]!=':')++target;
      const auto *entry=CT::commands.find(target,CT::Origin::Vi);
      if(!entry){
        const auto *any=CT::commands.find(target);
        if(any){
          if(any->policy&CT::LegacyBlocked)
            return {Status::Denied,!strcmp(any->name,"ct")?CT_TEXT(MigrateCdRoot):
                    !strcmp(any->name,"sd")?CT_TEXT(MigrateCdSd):CT_TEXT(MigrateRm)};
          return {Status::Denied,CT_TEXT(UseInShellMode)};
        }
        return {Status::Unknown,CT_TEXT(UnknownCommandTypeHelp)};
      }
      if((entry->policy&CT::NotBuilt) || !entry->manual)return {Status::Denied,CT_TEXT(FeatureNotBuilt)};
      openHelp(entry);return {};
    }
    case A::Help:
      if(shellActive){
        auto catOf=[](const char *n)->int{
          if(!strcmp(n,"ls")||!strcmp(n,"ll")||!strcmp(n,"cd")||!strcmp(n,"pwd")||!strcmp(n,"tree")||
             !strcmp(n,"mkdir")||!strcmp(n,"touch")||!strcmp(n,"cp")||!strcmp(n,"mv")||!strcmp(n,"rm"))return 0;
          if(!strcmp(n,"cat")||!strcmp(n,"less")||!strcmp(n,"head")||!strcmp(n,"tail")||
             !strcmp(n,"ed")||!strcmp(n,"sha256sum"))return 1;
          if(!strcmp(n,"ssh")||!strcmp(n,"ps")||!strcmp(n,"fg")||!strcmp(n,"bg")||!strcmp(n,"kill")||
             !strcmp(n,"ssh-keygen")||!strcmp(n,"ssh-copy-id")||!strcmp(n,"ping")||!strcmp(n,"scp")||!strcmp(n,"ip")||!strcmp(n,"sshd")||!strcmp(n,"tunnel"))return 3;
          return 2;
        };
        const CT::I18n::TextId headers[4]={
          CT::I18n::TextId::HelpCatFiles,CT::I18n::TextId::HelpCatText,
          CT::I18n::TextId::HelpCatSystem,CT::I18n::TextId::HelpCatSessions
        };
        shellWriteLn(CT_TEXT(ShellHelpHeader));
        for(int g=0;g<4;++g){
          bool any=false;
          for(size_t i=0;i<CT::commands.count;++i){
            const auto &cmd=CT::commands.entries[i];
            if(!(cmd.policy&CT::ShellEntry) || (cmd.policy&(CT::NotBuilt|CT::LegacyBlocked)))continue;
            if(anySshActive() && (cmd.policy&CT::OfflineOnly))continue;
            if(catOf(cmd.name)!=g)continue;
            if(!any){shellWriteLn(CT::I18n::tr(headers[g]));any=true;}
            shellWriteLn(shellUsageText(cmd));
          }
        }
        shellWriteLn(CT_TEXT(ClearExitCtrlCShiftPgup));
        shellPrinted=true;return {};
      }
      openHelp();return {};
    case A::ShellExit:{
      needsPrompt=true;
      shellField.clear();shellHistPos=-1;inputOverflow=false;
      Sound::play(Sound::Back);
      Page ret=shellReturn;
      if(ret==Settings && !window.lookup(7).id)ret=Home;
      go(ret);
      if(pc && pcFeedback.protocol())pcFeedback.emitStatus({});
      return {};
    }
    case A::ShellClear:{
      shellWrite("\x1b[2J\x1b[H");
      shellPrinted=true;
      if(pc && pcFeedback.protocol())pcFeedback.emitStatus({});
      return {};
    }
    case A::Passwd:
      return startShellPasswd();
    case A::Quit:
      if(fgSlot>=0 && sshSlots[fgSlot].sess.isLive() && ((page==Settings && shortcut && resume==Shell) || page==Leave)){
        Sound::play(Sound::Confirm);
        return askSession(fgSlot);
      }
      back();return {};
    case A::Home:return display(Home);
    case A::Tty:
      if(pc)return {Status::Denied,CT_TEXT(ReturnToTty)};
      return display(Cable);
    case A::LocalShell:
      return openLocalShell(!shellActive || pcFeedback.protocol());
    case A::Accounts:return performAccounts();
    case A::Intro:
      if(shellActive){
        shellWriteLn("CyberTerm " CT_VERSION);
        shellWriteLn(CT_TEXT(UsbTtySshAndLocalShell));
        shellWriteLn(CT_TEXT(IntroHints));
        shellPrinted=true;return {};
      }
      if(page!=Intro && !(page==Help && helpReturn==Intro))introReturn=page;
      return display(Intro);
    case A::Info:
      if(shellActive){printInfoToShell();shellPrinted=true;return {};}
      infoScroll=0;
      return display(Info);
    case A::Hostname:
      if(!*args)return {Status::Ok,CT::Identity::name()};
      if(!Profiles::validDeviceName(args))return {Status::Invalid,CT_TEXT(DeviceNameRules)};
      if(!CT::Identity::setName(args))return {Status::Failed,CT_TEXT(CannotSaveDeviceName)};
      return {};
    case A::Uname:{
      if(!*args){
        if(shellActive){shellDataWriteLn("CyberTerm");shellPrinted=true;return {};}
        return {Status::Ok,"CyberTerm"};
      }
      if(!strcmp(args,"-a")){
        const char *verNum=(version[0]=='V' || version[0]=='v')?version+1:version;
        static char full[48];
        snprintf(full,sizeof full,"CyberTerm %s.0 xtensa",verNum);
        if(shellActive){
          shellDataWriteLn(full);
          shellDataWriteLn("");
          shellDataWriteLn("Hello, time traveler.");
          shellDataWriteLn("Born in 2026. A soul from 1969.");
          shellPrinted=true;
          return {};
        }
        return {Status::Ok,full};
      }
      return {Status::Invalid,CT_TEXT(UsageUnameA)};
    }
    case A::Version:{
      versionHeader=args;
      if(shellActive){
        shellDataWriteLn(args);
        shellDataWriteLn("");
        shellDataWriteLn("Features included (+) or not (-):");
        char rowBuf[48];
        for(size_t r=0;r<CT::Features::rowCount;++r){
          CT::Features::formatRow(r,rowBuf,sizeof rowBuf);
          shellDataWriteLn(rowBuf);
        }
        shellPrinted=true;
        return {Status::Ok,args};
      }
      if(page!=VersionPage && !(page==Help && helpReturn==VersionPage))versionReturn=page;
      go(VersionPage);
      return {Status::Ok,args};
    }
    case A::DeviceKey:
      if(remote)return askSession(fgSlot,true);
      loadKeyView();return display(KeyInfo);
    case A::SshKeygen:{
      loadKeyView();
      if(!keyLoaded){
        if(!local(LocalOp::CreateKey,createDeviceKey))
          return {Status::Failed,CT_TEXT(CouldNotGenerateSshKey)};
        Sound::play(Sound::Confirm);
        if(shellActive){

          shellWriteLn(keyFinger);
          shellPrinted=true;
          return {};
        }
        display(KeyInfo);
        return {};
      }
      regenReturn=page;
      Sound::play(Sound::Confirm);
      go(RegenKey);
      return {Status::Confirm};
    }
    case A::SshCopyId:return performSshCopyId(args);
#if CT_FEATURE_PING
    case A::Ping:return performPing(args);
#endif
#if CT_FEATURE_SCP
    case A::Scp:return performScp(args);
#endif
#if CT_FEATURE_SSHD
    case A::Sshd:{
      if(pc && pcFeedback.protocol())return {Status::Denied,CT_TEXT(SshdLocalOnly)};
      if(!*args || !strcmp(args,"status")){
        auto ss=CT::Sshd::snapshot();
        static char stBuf[112];
        if(ss.state==CT::Sshd::State::Off){
          if(ss.lastError)snprintf(stBuf,sizeof stBuf,"sshd: Off (last: %s)",ss.lastError);
          else snprintf(stBuf,sizeof stBuf,"sshd: Off");
        }else{
          snprintf(stBuf,sizeof stBuf,"sshd: %s %s %s:%u  share:%s%s",
                   CT::Sshd::stateName(ss.state),CT::Sshd::entryModeName(ss.entryMode),
                   ss.bindIp,unsigned(ss.port),
                   ss.shareEnabled?"on":"off",ss.activeUser?"  client:active":"");
        }
        if(shellActive){shellWriteLn(stBuf);shellPrinted=true;return {};}
        return {Status::Ok,stBuf};
      }
      if(!strcmp(args,"start")){
        if(!Profiles::hasPin())return {Status::Denied,CT_TEXT(SshdNeedPin)};
        if(CT::RemoteAuth::damaged() || !CT::RemoteAuth::hasHostKey() || !CT::RemoteAuth::hasUserKey())
          return {Status::Denied,CT_TEXT(SshdNeedIdentity)};
        if(!Net::online())return {Status::Denied,CT_TEXT(OfflineConnectWiFiFirst)};
        auto ss=CT::Sshd::snapshot();
        if(ss.entryMode==CT::Sshd::EntryMode::Loopback)return {Status::Busy,CT_TEXT(SshdBusy)};
        if(ss.state==CT::Sshd::State::Listening || ss.state==CT::Sshd::State::Active ||
           ss.state==CT::Sshd::State::Handshake || ss.state==CT::Sshd::State::AwaitPTY)
          return {Status::Ok};
        if(ss.state==CT::Sshd::State::Starting || ss.state==CT::Sshd::State::Closing)
          return {Status::Busy,CT_TEXT(SshdBusy)};
        strlcpy(remoteConfirmIp,WiFi.localIP().toString().c_str(),sizeof remoteConfirmIp);
        remoteConfirmPort=22;
        remoteReturn=page;
        remoteConfirm=RemoteConfirmKind::Start;
        Sound::play(Sound::Confirm);
        go(RemoteConfirmPage);
        return {Status::Confirm};
      }
      if(!strcmp(args,"stop")){
        auto ss=CT::Sshd::snapshot();
        if(ss.state==CT::Sshd::State::Off)return {Status::Ok};
#if CT_FEATURE_TUNNEL
        if(ss.entryMode==CT::Sshd::EntryMode::Loopback || CT::Tunnel::isRunning()){
          auto ts=CT::Tunnel::snapshot();
          tunnelStopDisableAuto=ts.autoConnect;
          remoteReturn=page;
          remoteConfirm=RemoteConfirmKind::TunnelStop;
          Sound::play(Sound::Confirm);
          go(RemoteConfirmPage);
          return {Status::Confirm};
        }
#endif
        if(ss.activeUser){
          remoteReturn=page;
          remoteConfirm=RemoteConfirmKind::Stop;
          Sound::play(Sound::Confirm);
          go(RemoteConfirmPage);
          return {Status::Confirm};
        }
        return CT::commands.submit(LocalOp::SshdStop,context(),[]{return CT::Sshd::stop();});
      }
      return {Status::Invalid,shellActive?CT_TEXT(ShellUsageSshd):CT_TEXT(UsageSshd)};
    }
#endif
#if CT_FEATURE_TUNNEL
    case A::Tunnel:{
      if(pc && pcFeedback.protocol())return {Status::Denied,CT_TEXT(SshdLocalOnly)};
      if(!*args || !strcmp(args,"status")){
        auto ts=CT::Tunnel::snapshot();
        static char tBuf[128];
        if(ts.state==CT::Tunnel::State::Off){
          if(ts.lastError)snprintf(tBuf,sizeof tBuf,"tunnel: Off (last: %s)",ts.lastError);
          else snprintf(tBuf,sizeof tBuf,"tunnel: Off");
        }else if(ts.state==CT::Tunnel::State::Backoff){
          snprintf(tBuf,sizeof tBuf,"tunnel: Backoff retry:%us (%s)",
                   unsigned(ts.nextRetryInSec),ts.lastError?ts.lastError:"transient");
        }else if(ts.state==CT::Tunnel::State::Blocked){
          snprintf(tBuf,sizeof tBuf,"tunnel: Blocked (%s)",ts.lastError?ts.lastError:"error");
        }else{
          snprintf(tBuf,sizeof tBuf,"tunnel: %s %s:%u proxy:%s user:%s",
                   CT::Tunnel::stateName(ts.state),ts.host,unsigned(ts.remotePort),
                   ts.proxyName,ts.activeUser?"1/1":"0/1");
        }
        if(shellActive){shellWriteLn(tBuf);shellPrinted=true;return {};}
        return {Status::Ok,tBuf};
      }
      if(!strcmp(args,"start")){
        if(!Profiles::hasPin())return {Status::Denied,CT_TEXT(SshdNeedPin)};
        if(CT::RemoteAuth::damaged() || !CT::RemoteAuth::hasHostKey() || !CT::RemoteAuth::hasUserKey())
          return {Status::Denied,CT_TEXT(SshdNeedIdentity)};
        if(CT::TunnelAuth::damaged() || !CT::TunnelAuth::hasConfig() || !CT::TunnelAuth::hasClientKey())
          return {Status::Denied,CT_TEXT(TunnelNeedConfig)};
        auto ss=CT::Sshd::snapshot();
        if(ss.state!=CT::Sshd::State::Off && ss.entryMode==CT::Sshd::EntryMode::Lan)
          return {Status::Busy,CT_TEXT(TunnelLanConflict)};
        if(CT::Tunnel::isRunning())return {Status::Ok};
        CT::TunnelAuth::Config cfg{};
        if(!CT::TunnelAuth::readConfig(cfg))return {Status::Denied,CT_TEXT(TunnelNeedConfig)};
        strlcpy(remoteConfirmIp,cfg.host,sizeof remoteConfirmIp);
        remoteConfirmPort=cfg.remotePort;
        remoteReturn=page;
        remoteConfirm=RemoteConfirmKind::TunnelStart;
        Sound::play(Sound::Confirm);
        go(RemoteConfirmPage);
        return {Status::Confirm};
      }
      if(!strcmp(args,"stop")){
        auto ts=CT::Tunnel::snapshot();
        if(ts.state==CT::Tunnel::State::Off)return {Status::Ok};
        tunnelStopDisableAuto=ts.autoConnect;
        if(ts.activeUser || ts.autoConnect){
          remoteReturn=page;
          remoteConfirm=RemoteConfirmKind::TunnelStop;
          Sound::play(Sound::Confirm);
          go(RemoteConfirmPage);
          return {Status::Confirm};
        }
        return CT::commands.submit(LocalOp::TunnelStop,context(),[]{return CT::Tunnel::stop(false);});
      }
      return {Status::Invalid,shellActive?CT_TEXT(ShellUsageTunnel):CT_TEXT(UsageTunnel)};
    }
#endif
    case A::Scroll:{
      Page target=(page==LocalShellPage)?LocalShellPage:resume;
      if(target!=Cable && target!=Shell && target!=LocalShellPage)
        return {Status::Denied,CT_TEXT(OpenTtySshOrShellFirst)};
      return enterScrollOn(target)?Result{}:Result{Status::Failed,hint};
    }
    case A::Bluetooth:
      if(shellActive){
        char line[72];
        snprintf(line,sizeof line,"BLE: %.20s (%s)",keyboardName(),keyboardStatus());
        shellWriteLn(line);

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
      if(action==A::Lock && !Profiles::hasPin())return {Status::Denied,CT_TEXT(PinRequired)};
      Sound::play(Sound::Confirm);
      if(action==A::Lock)startPinLock(ret);else enterStandby(ret);
      return {};
    }
    case A::Pin:openPinSetup();return {};
    case A::AccountsChanged:
      if(page==Accounts)refreshCt();
      Sound::play(Sound::Confirm);return {};
    case A::EditAccount:case A::Login:return performAccountLogin(action,args);
    case A::DeleteAccount:{
      int idx=CT::resolveAccountArg(args);
      if(idx<0)return {Status::Failed,CT_TEXT(AccountNotFound)};
      return confirmCt(T::leaf(Profiles::ssh.slot(idx)));
    }
    case A::List:return runLsV23(args,false);
    case A::ListLong:return runLsV23(args,true);
    case A::Cat:return runCatV23(args);
    case A::Copy:return runCopyV23(args);
    case A::Mkdir:return runMkdirV23(args);
    case A::CtBrowse:case A::SdBrowse:case A::ChangeDir:case A::Pwd:
    case A::Move:case A::Remove:case A::SdRemove:case A::Touch:case A::Ed:
      return objects(action,args);
    case A::SdView:return performSdView(args);
    case A::SdSource:return performSdSource(args);
    case A::SshPs:{
      Result r=listSessions(shellActive);
      if(!shellActive && onlineCount()){
        if(page!=Sessions)sessionReturn=page;
        sessionRow=0;refreshSessions();go(Sessions);
      }
      if(shellActive)shellPrinted=true;
      return r;
    }
    case A::SshFg:{
      int idx=-1;
      if(*args){
        idx=parseSidArg(args);
        if(idx<0)return {Status::Invalid,CT_TEXT(UsageFg)};
      }else{
        if(lastFgSlot>=0 && sshSlots[lastFgSlot].sess.isLive())idx=lastFgSlot;
        else if(fgSlot>=0 && sshSlots[fgSlot].sess.isLive())idx=fgSlot;
        else if(prevSlot>=0 && sshSlots[prevSlot].sess.isLive())idx=prevSlot;
        else{
          int liveN=onlineCount();
          if(liveN==1)idx=findNextLiveSlot(-1,+1);
          else if(liveN>1)return {Status::Invalid,CT_TEXT(SpecifySessionId)};
        }
      }
      if(idx<0 || !switchToSlot(idx))return {Status::Failed,CT_TEXT(NoActiveSshSession)};
      return {};
    }
    case A::SshBg:
      return backgroundCurrent();
    case A::SshKill:{
      if(!strcmp(args,"all")){
        if(!anySshActive())return {Status::Failed,CT_TEXT(NoActiveSshSession)};
        return askSession(-1);
      }
      int idx=-1;
      if(*args){
        idx=parseSidArg(args);
        if(idx<0)return {Status::Invalid,CT_TEXT(UsageKillAll)};
      }else{
        idx=(fgSlot>=0 && sshSlots[fgSlot].sess.isLive())?fgSlot:-1;
      }
      if(idx<0 || sshSlots[idx].sess.isIdle())return {Status::Failed,CT_TEXT(SessionNotActive)};
      return askSession(idx);
    }
    case A::SshBuf:
      if(!*args){
        if(page!=Sessions)sessionReturn=page;
        sessionCount=sessionRow=0;refreshSessions();go(Sessions);
        return {};
      }
      if(strcmp(args,"#")){
        if(args[1] || *args<'1' || *args>'8')return {Status::Invalid,CT_TEXT(UsageB)};
        return chooseBuffer(window.lookup(*args-'0'));
      }
      [[fallthrough]];
    case A::SshAlt:return chooseBuffer(window.alternate());
    case A::SshNext:case A::SshPrev:{
      auto access=accessPolicy();
      auto next=window.neighbor(action==A::SshNext?1:-1,access);
      return chooseBuffer(next);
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
      return {Status::Confirm,CT_TEXT(EnterBackupPassphraseOnDevice)};
    }
    case A::BackupLoad:return performBackupLoad(args);
    case A::History:return performHistory(args);
    case A::Tree:return runTreeV23(args);
    case A::Less:return runLessV23(args);
    case A::Head:return runHeadTailV23(false,args);
    case A::Tail:return runHeadTailV23(true,args);
    case A::Df:return runDfV23(args);
    case A::Free:return runFreeV23();
    case A::Uptime:return runUptimeV23();
    case A::Date:return runDateV23();
    case A::Sha256Sum:return runSha256V23(args);
    case A::Ip:return runIpV23();
    case A::Reboot:{
      if(foregroundBusy())return {Status::Busy,CT_TEXT(EndSshFirstQ)};
      rebootReturn=page==RebootConfirm?rebootReturn:page;
      Sound::play(Sound::Confirm);
      go(RebootConfirm);
      return {Status::Confirm,CT_TEXT(ConfirmOnDevice)};
    }
  }
  return {Status::Invalid};
}
Result execCommand(const char *raw){
  if(ownsShellInput())return {Status::Busy};
  while(*raw==' ')++raw;
  if(!*raw)return {};
  auto ctx=context();
  Result r=CT::commands.parse(raw,ctx,CT::Origin::Vi);
  if(!ctx.locked)CT::History::record(CT::History::Mode::Vi,raw,r,millis());
  return present(r);
}
static CT_NOINLINE Result prepareShellRedirect(const char *line,size_t &cmdLen){
  char cmdBuf[CT::CommandLimit+1]{};
  CT::Shell::RedirectSpec redir{};
  Result pr=CT::Shell::parseRedirect(line,cmdBuf,sizeof cmdBuf,redir);
  if(!pr.ok())return pr;
  cmdLen=strlen(cmdBuf);
  if(!redir.active)return {};
  if(pcFeedback.protocol())return {Status::Denied,CT_TEXT(RedirectSyntax)};
  size_t vn=strcspn(cmdBuf," \t");
  char verb[24]{};
  if(!vn || vn>=sizeof verb)return {Status::Unknown,CT_TEXT(ShellUnknownCommand)};
  memcpy(verb,cmdBuf,vn);
  const CT::CommandSpec *spec=nullptr;
  Result rr=CT::commands.resolve({verb,"",CT::Origin::Shell},spec);
  if(!rr.ok())return rr;
  if(spec->policy&CT::NotBuilt)return {Status::Denied,CT_TEXT(FeatureNotBuilt)};
  if(!(spec->policy&CT::Redirectable))return {Status::Denied,CT_TEXT(RedirectDenied)};
  if(O::trailing(redir.targetRaw) || !redir.target.resolve(cwd(),redir.targetRaw))
    return {Status::Invalid,CT_TEXT(VfsPath)};
  if(!redir.target.writable() || !*redir.target.relative())
    return {Status::Denied,CT_TEXT(ReadOnlyNode)};
  if(redir.target.kind==K::Sd && (!strcasecmp(redir.target.relative(),"cyberterm") || S::isProtectedPath(redir.target.relative())))
    return {Status::Denied,CT_TEXT(ProtectedFile)};
  if(redir.append && redir.target.kind!=K::Sd)
    return {Status::Denied,CT_TEXT(RedirectAppendSdOnly)};
  if(redir.target.kind==K::Connections && anySshActive())
    return {Status::Busy,CT_TEXT(EndSshFirstQ)};
  {
    const char *p=cmdBuf+vn;
    bool skipNext=false;
    V::Path tok{};
    while(true){
      while(*p==' ' || *p=='\t')++p;
      if(!*p)break;
      if(!O::operand(p,tok,true))break;
      if(skipNext){skipNext=false;continue;}
      if(!strcmp(tok,"-n") || !strcmp(tok,"-L")){skipNext=true;continue;}
      if(tok[0]=='-' && tok[1])continue;
      V::Target src{};
      if(src.resolve(cwd(),tok) && src.kind==redir.target.kind &&
         (src.kind==K::Sd?!strcasecmp(src.relative(),redir.target.relative()):!strcmp(src.relative(),redir.target.relative())))
        return {Status::Denied,CT_TEXT(RedirectSameTarget)};
    }
  }
  redirSink=workspace<CT::Shell::RedirectSink>();
  if(!redirSink)return {Status::Failed,CT_TEXT(OutOfMemory)};
  redirSink->append=redir.append;
  redirSink->target=redir.target;
  strlcpy(redirSink->displayPath,redir.target.path,sizeof redirSink->displayPath);
  return {};
}
static CT_NOINLINE bool finishShellRedirect(const char *line,Result &r){
  if(!redirSink)return false;
  if(r.ok() && redirSink->overflow){
    r={Status::Denied,CT_TEXT(RedirectLimit)};
  }else if(r.ok() && !shellPrinted && r.message && *r.message){
    redirSink->writeLn(r.message);
    shellPrinted=true;
    if(redirSink->overflow)r={Status::Denied,CT_TEXT(RedirectLimit)};
  }
  if(r.ok()){
    bool needConfirm=false;
    char recovery[S::MaxPath]{};
    r=redirSink->commit(false,anySshActive(),needConfirm,recovery);
    if(needConfirm){
      redirSink->awaitingConfirm=true;
      if(page==LocalShellPage){
        shellWriteLn(redirSink->displayPath);
        shellWriteLn(r.message?r.message:CT_TEXT(RedirectOverwriteSd));
        Sound::play(Sound::Confirm);
      }
      CT::History::record(CT::History::Mode::Shell,line,r,millis());
      return true;
    }
    release(redirSink);
    if(!r.ok()){
      if(page==LocalShellPage){
        shellWrite("ERR: ");
        shellWriteLn((r.message && *r.message)?r.message:CT_TEXT(Failed));
        if(recovery[0]){shellWrite(CT_TEXT(RecoverFile));shellWrite(": ");shellWriteLn(recovery);}
        Sound::play(Sound::Error);
      }
      CT::History::record(CT::History::Mode::Shell,line,r,millis());
      return true;
    }
    CT::History::record(CT::History::Mode::Shell,line,r,millis());
    r={};
    return true;
  }
  release(redirSink);
  return false;
}
Result execShellLine(const char *raw){
  if(ownsShellInput())return {Status::Busy};
  if(!raw)return {};
  while(*raw==' ')++raw;
  if(!*raw)return {};
  if(context().locked)return {Status::Denied,CT_TEXT(UnlockFirst)};
  char line[CT::CommandLimit+1]{};
  size_t len=strlen(raw);
  if(len>CT::CommandLimit)return {Status::Invalid,CT_TEXT(CommandTooLong)};
  memcpy(line,raw,len);line[len]=0;
  while(len && line[len-1]==' ')line[--len]=0;
  if(!len)return {};
  auto failLine=[&](Result r)->Result{
    if(page==LocalShellPage){
      shellWrite("ERR: ");
      shellWriteLn((r.message && *r.message)?r.message:CT_TEXT(Failed));
      Sound::play(Sound::Error);
    }
    return r;
  };
  if(line[0]==':')return failLine({Status::Denied,CT_TEXT(ShellNoColon)});
  size_t cmdLen=len;
  Result pr=prepareShellRedirect(line,cmdLen);
  if(!pr.ok()){
    CT::History::record(CT::History::Mode::Shell,line,pr,millis());
    return failLine(pr);
  }
  // parseRedirect extracts an exact trimmed prefix of line before > / >>.
  char saved=line[cmdLen];
  line[cmdLen]=0;
  shellActive=true;
  shellPrinted=false;
  Result r=CT::commands.parse(line,context(),CT::Origin::Shell);
  shellActive=false;
  line[cmdLen]=saved;
  if(finishShellRedirect(line,r))return r;
  CT::History::record(CT::History::Mode::Shell,line,r,millis());
  if(page==LocalShellPage){
    if(pcFeedback.protocol() && (r.status==Status::Pending || r.status==Status::Confirm))pcFeedback.track(r);
    if(!r.ok() && r.status!=Status::Confirm && r.status!=Status::Pending){
      shellWrite("ERR: ");
      shellWriteLn((r.message && *r.message)?r.message:CT_TEXT(Failed));
      Sound::play(Sound::Error);
    }else if(r.message && *r.message && !shellPrinted){
      shellWriteLn(r.message);
    }else if(pcFeedback.protocol() && !shellPrinted && r.ok()){
      pcFeedback.emitStatus(r);
    }
  }else if(pc && pcFeedback.protocol() && (page==HistoryConfirm || page==RebootConfirm)){
    pcFeedback.emitStatus(r);
  }else if(pc && !pcFeedback.protocol() && !r.ok() && page!=Forget && page!=SdDeleteConfirm){
    // Script confirmation returns to the shell with its own completion/cancel text.
    if(page==ScriptConfirm)pcFeedback.emitStatus(r);
    else pcFeedback.track(r);
  }
  return r;
}
static void requestLogin(){
  // Submit form fields directly, without serializing credentials.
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
  if(manual){manualText(index);return manualLine;}
  if(index==normalCount-1)return helpReturn==SdBrowser || helpReturn==SdViewer?
      CT_TEXT(HelpSdDomain):CT_TEXT(HelpCtDomain);
  if(index<normalCount)return CT::I18n::tr(normalHelp[index]);
  index-=normalCount;
  const int cmdN=builtViCommandCount();
  if(index<cmdN)return builtViCommandUsage(index);
  index-=cmdN;
  if(index<optionCount)return CT::I18n::tr(optionHelp[index]);
  return CT::I18n::tr(scrollHelp[index-optionCount]);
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
    case Accounts:total=ctCount;break;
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
      if(T::group(ctIds[i]))return ciContains(T::name(ctIds[i]),q);
      return Profiles::ssh.read(T::accountIndex(ctIds[i]),t) &&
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
  if(!*q)hint=CT_TEXT(SearchFirst);
  else if(term)found=term->search(q,reverse,restart);
  else{
    if(restart){
      if(q!=last)strlcpy(state->text,q,sizeof state->text);
      state->reverse=reverse;
    }
    found=findText(q,reverse,restart);
  }
  searchField.clear();
  if(!found && !*hint)hint=CT_TEXT(PatternNotFound);
  if(pc && !found)pcFeedback.emitRaw("No match\r\n");
  Sound::play(found?Sound::Confirm:Sound::Error);
  return true;
}
static void advanceViewer(){
  bool ok=true;
  for(int i=0;i<32 && viewerSteps;i++){
    size_t next=viewerSteps>0?viewLineStep(viewOffset,nullptr,0,ok):viewPrevLine(viewOffset,ok);
    if(!ok || next>=viewFileSize || next==viewOffset){viewerSteps=0;break;}
    viewerSteps+=viewerSteps>0?-1:1;
    viewOffset=next;
  }
  if(!ok)hint=CT_TEXT(SdReadError);
  redraw=true;
}
static bool counted(uint8_t k,uint8_t m,char c,Terminal *t=nullptr){
  if(!t && page!=Accounts && page!=SdBrowser && page!=SdViewer && page!=Sessions)return false;
  if(Terminal::dispatchingRepeat && (prefix.count || (c>='0' && c<='9')))return true;
  if(viewerSteps){viewerSteps=0;if(k==41)return true;}
  using Motion=Vi::Prefix::Motion;
  int n=0;
  Motion motion=prefix.number(k,m,c,n);
  if(motion==Motion::None)return false;
  if(motion==Motion::Waiting || motion==Motion::Cancel)return true;
  if(motion==Motion::Overflow || motion==Motion::Invalid){
    hint=motion==Motion::Overflow?CT_TEXT(CountOverflow):CT_TEXT(CountInvalid);
    Sound::play(Sound::Error);return true;
  }
  if(!t && page==SdViewer){
    if(motion==Motion::Percent){
      if(viewFileSize>sizeof viewChunk){hint=CT_TEXT(NoPercent);return true;}
      int total=0;
      bool ok=true;
      for(size_t p=0;p<viewFileSize;){
        auto next=viewLineStep(p,nullptr,0,ok);
        if(!ok || next<=p){hint=CT_TEXT(SdReadError);return true;}
        ++total;p=next;
      }
      n=(n*total+99)/100;
    }
    if(motion!=Motion::Move){viewOffset=0;n=n>0?n-1:0;}
    viewerSteps=n;advanceViewer();return true;
  }
  int offset=page==SdBrowser && *sdDir;
  int total=t?t->scrollTotal()+1:page==Sessions?sessionCount:
            page==SdBrowser?int(sdCount)+offset:ctCount;
  int current=t?total-1-t->scrollOffset():page==Sessions?sessionRow:
              page==SdBrowser?sdRow+offset:row;
  int target=Vi::clamp(motion==Motion::Move?current+n:
                       motion==Motion::Line?n-1:(total*n+99)/100-1,total);
  if(t)t->scrollBy(current-target);
  else if(page==Sessions)sessionRow=target;
  else if(page==SdBrowser)sdRow=target-offset;
  else row=target;
  return true;
}
static bool handleScrollKey(Terminal *t,uint8_t k,uint8_t m,char c){
  scrollBarDirty=true;redraw=true;hint="";
  if(!scrollSearching){
    if(counted(k,m,c,t))return true;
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
  return p==GroupName || p==Manual || p==WifiPass || p==Password || p==Address || p==PinUnlock || p==PinSetup ||
         p==BackupSavePage || p==BackupLoadPage || p==RemoteImportPathPage;
}
static bool confirmation(Page p){
  switch(p){
    case Reconnect:case ForgetBt:case ForgetWifi:case Forget:case RegenKey:case ForgetKey:
    case Verify:case ScriptConfirm:case SdDeleteConfirm:case SessionConfirm:case HistoryConfirm:case RebootConfirm:
    case RemoteConfirmPage:return true;
    default:return false;
  }
}
static bool canJump(){
  switch(page){
    case Home:case Settings:case MoreSettings:case PowerSettings:case Bluetooth:case Wireless:
    case Networks:case Leave:case Help:case SdViewer:case Info:case LanguagePage:return true;
    case SavedWifi:return Profiles::wifi.count>0;
    case Accounts:return ctCount>0;
    case Sessions:return sessionCount>0;
    case BackupListPage:return backupCount>0;
    case SdBrowser:return sdCount>0 || *sdDir;
    default:return false;
  }
}
static bool canDelete(){
  switch(page){
    case Accounts:return selectedId()>0 && selectedId()!=T::Up;
    case Details:return row>=0 && row<Profiles::ssh.count;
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
  if(page==Accounts){
    if(first){deleteId=selectedId();deleteRevision=T::revision;}
    return selectedId()==deleteId && deleteRevision==T::revision;
  }
  if(page==Details){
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
  int id=selectedId();
  bool open=enter || k==79 || (isPlain(m) && c=='l');
  if(page==Accounts){
    if(moveRow(k,m,c,row,ctCount,8))return;
    if(isPlain(m) && k==20){back();return;}
    if(k==80 || (isPlain(m) && k==11) || (open && id==T::Up)){
      if(!ctDir){selectMount(K::Root);go(Home);return;}
      int prev=ctDir;ctDir=T::parent(prev);openAccounts();refreshCt(prev);return;
    }
    if(isPlain(m) && c=='o'){menu("add");return;}
    if(id<=0 || id==T::Up)return;
    if(deleting){present(confirmCt(id));return;}
    if(T::group(id)){
      if(open){ctDir=id;openAccounts();}
      else if(isPlain(m) && c=='i'){
        if(anySshActive()){hint=CT_TEXT(EndSshFirstQ);return;}
        groupEdit=id;groupRevision=T::revision;alias.set(T::name(id));go(GroupName);
      }
      return;
    }
  }else if(deleting){requestDelete(row);return;}
  if((isPlain(m) && c=='i') || open){
    if(!open && anySshActive()){hint=CT_TEXT(EndSshFirstQ);return;}
    Profiles::Login t{};
    if(!Profiles::ssh.read(page==Accounts?T::accountIndex(id):row,t))return;
    if(open && !t.configured()){hint=CT_TEXT(DraftFields);return;}
    setFields(t);focus=0;useSaved=open;
    if(open)requestLogin();
    else{formId=page==Accounts?id:T::leaf(Profiles::ssh.slot(row));addressReturn=page;Sound::play(Sound::Confirm);go(Address);}
  }
}
static CT_NOINLINE void handleShellRedirectConfirm(uint8_t k,uint8_t m,char c,bool enter){
  if(isPlain(m) && (c=='y' || c=='Y')){
    if(context().locked){
      release(redirSink);
      shellWriteLn(CT_TEXT(RedirectCancelled));
      Sound::play(Sound::Back);
      shellPrompt();
      return;
    }
    bool dummy=false;
    char recovery[S::MaxPath]{};
    Result r=redirSink->commit(true,anySshActive(),dummy,recovery);
    release(redirSink);
    if(!r.ok()){
      shellWrite("ERR: ");
      shellWriteLn((r.message && *r.message)?r.message:CT_TEXT(Failed));
      if(recovery[0]){shellWrite(CT_TEXT(RecoverFile));shellWrite(": ");shellWriteLn(recovery);}
      Sound::play(Sound::Error);
    }else{
      Sound::play(Sound::Confirm);
    }
    shellPrompt();
  }else if(enter || k==41 || ((m&0x11) && k==6) || c=='n' || c=='N'){
    release(redirSink);
    shellWriteLn(CT_TEXT(RedirectCancelled));
    Sound::play(Sound::Back);
    shellPrompt();
  }
}
static CT_NOINLINE void submitShellInput(){
  char line[CT::CommandLimit+1];
  bool overflow=inputOverflow;
  strlcpy(line,shellField.text,sizeof line);
  shellField.clear();shellHistPos=-1;inputOverflow=false;
  shellFinishInput();
  needsPrompt=true;
  if(shellTerm)shellTerm->receive("\r\n",2);
  if(pc)pcFeedback.echoSubmit();
  if(overflow)shellWriteLn(CT_TEXT(CommandTooLong));
  else execShellLine(line);
  Profiles::wipe(line,sizeof line);
  bool fgBusy=ownsShellInput();
#if CT_FEATURE_PING
  fgBusy|=CT::Ping::state()!=CT::Ping::State::Idle;
#endif
#if CT_FEATURE_SCP
  fgBusy|=CT::Scp::state()!=CT::Scp::State::Idle || scpAwaitConfirm;
#endif
  if(page==LocalShellPage && !fgBusy)shellPrompt();
}
static CT_NOINLINE void submitViInput(){
  char cmd[CT::CommandLimit+1];strlcpy(cmd,cmdField.text,sizeof cmd);
  cmdMode=false;cmdField.clear();cmdHistPos=-1;
  if(pc)pcFeedback.echoSubmit();
  Result r=inputOverflow?present({Status::Invalid,CT_TEXT(CommandTooLong)}):execCommand(cmd);
  bool hasCmd=*cmd!=0;
  Profiles::wipe(cmd,sizeof cmd);
  if(pc && !context().locked && (hasCmd || inputOverflow)){
    // File streams, SCP, ping and deletion pages already own their prompts.
    if(pcFeedback.protocol() || (page!=LocalShellPage && page!=Forget && page!=SdDeleteConfirm) ||
       (!r.ok() && r.status!=Status::Pending && r.status!=Status::Confirm))
      pcFeedback.track(r);
  }
}
static CT_NOINLINE void echoViMasked(){
  char masked[CT::CommandLimit+1];
  maskSensitiveLine(cmdField.text,masked,sizeof masked,false);
  pcFeedback.echoLine(masked,cmdField.pos);
}
bool key(uint8_t k,uint8_t m,char c){
#if CT_RLCD_42C
  finger.cancel();
#endif
  if(page==Splash)return true;
#ifdef CT_EXTERNAL_ENDPOINTS
  if(page==LocalShellPage && deviceTask){
    touchActivity();deviceKey(k,m,c);return true;
  }
#endif
  if(k!=43 || m)resetCompletion();
  ensureList();
  if(Terminal::dispatchingRepeat && (confirmation(page) || page==PinResetConfirm || page==StandbyPage))return true;
  if(page==StandbyPage){wakeKey();return true;}
  if((page==SdBrowser && staleCard()) ||
     (page==SdViewer && (S::ensureMounted()!=S::Error::Ok || viewMedium!=S::generation))){
    leaveSd();return true;
  }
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
          ctDir=0;listedDir=-1;row=0;
          pinFails=0;pinLockUntil=0;
          Sound::play(Sound::Confirm);
          if(pc)pcFeedback.emitRaw(pcFeedback.protocol()?"OK Factory reset\r\n":"Factory reset\r\n");
          notice(CT_TEXT(AllSavedDataPinErased),Home,false);
        }else{
          hint=CT_TEXT(FactoryResetFailed);Sound::play(Sound::Error);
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
        secret.clear();clearPinFailure();
#if CT_FEATURE_TUNNEL
        CT::Tunnel::onUnlock();
#elif CT_FEATURE_SSHD
        CT::Sshd::onUnlock();
#endif
        Sound::play(Sound::Confirm);
        if(pc)pcFeedback.emitRaw(pcFeedback.protocol()?"\r\nOK Unlocked\r\n":"\r\n");
        if(unlockTarget==TutorPage)startTutor();
        else if(unlockTarget==LocalShellPage){
          go(Home);
          auto result=openLocalShell();
          if(!result.ok())present(result);
          return true;
        }else go(unlockTarget);
        if(page==LocalShellPage && !pcFeedback.protocol()){
          if(pc)pcSyncShellView();
          else shellPrompt();
        }
      }else{
        secret.clear();
        bool lockedOut=recordPinFailure();
        Sound::play(Sound::Error);
        if(lockedOut){
          hint=CT_TEXT(TooManyWrongPinsPleaseWait);
          if(pc){pcFeedback.emitRaw("\r\n");emitPcPinPrompt();}
        }else{
          hint=CT_TEXT(WrongPinTryAgain);
          if(pc)pcFeedback.emitRaw("\r\nERROR Wrong PIN\r\nPIN: ");
        }
      }
      return true;
    }
    if((c>='0' && c<='9') || k==42 || k==76 || k==80 || k==79 || (m&0x11))
      secret.edit(k,m,(c>='0'&&c<='9')?c:0,6);
    else hint=CT_TEXT(PinUnlockPrompt);
    return true;
  }
  bool enter=k==40 || k==88,up=k==82,down=k==81;
  if(editingName){
    redraw=true;hint="";
    if(k==41 || (k==69 && !m)){
      go(Settings);
      Sound::play(Sound::Back);
    }else if(enter){
      if(Terminal::dispatchingRepeat)return true;
      Result r=*cmdField.text?menu("hostname",cmdField.text):
          present({Status::Invalid,CT_TEXT(NameCannotBeEmpty)});
      if(pc)pcFeedback.track(r);
      if(r.ok()){go(Settings);Sound::play(Sound::Confirm);}
    }else{
      cmdField.edit(k,m,c,25); // Keep an excess character visible, never save a truncated name.
      if(*cmdField.text && !Profiles::validDeviceName(cmdField.text))hint=CT_TEXT(DeviceNameRules);
    }
    return true;
  }
  if(page==LocalShellPage){
    if(redirSink && redirSink->awaitingConfirm){
      if(!Terminal::dispatchingRepeat){
        if(k==69)abortLocal();
        else handleShellRedirectConfirm(k,m,c,enter);
      }
      return true;
    }
    if(shellPasswd.active())return passwdKey(k,m,c);
    if(shellPager.active())return pagerKey(k,m,c);
    if(editor)return editKey(k,m,c);
    if(fileTask){
      if(k==41 || k==69 || ((m&0x11) && k==6))abortLocal();
      return true;
    }
#if CT_FEATURE_SCP
    if(scpAwaitConfirm || CT::Scp::state()!=CT::Scp::State::Idle){
      if(Terminal::dispatchingRepeat)return true;
      if(k==69){abortLocal();return true;}
      if(CT::Scp::state()==CT::Scp::State::Finished)return true;
    }
#endif
  }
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
#if CT_FEATURE_PING
    if(CT::Ping::state()!=CT::Ping::State::Idle){
      if(((m&0x11) && k==6) || k==41){ // Ctrl+C or Esc cancels active ping
        CT::Ping::cancel();
        shellWrite("^C\r\n");
        Sound::play(Sound::Back);
      }
      return true;
    }
#endif
#if CT_FEATURE_SCP
    if(scpAwaitConfirm){
      if(isPlain(m) && c=='y'){
        scpAwaitConfirm=false;
        if(context().locked || !Net::online() || S::generation!=scpConfirmGen){
          shellWriteLn(CT_TEXT(ScpCancelled));
          shellPrompt();
          return true;
        }
        int activeSsh=0;
        for(int i=0;i<Remote::MaxSessions;++i)if(!sshSlots[i].sess.isIdle())++activeSsh;
        Result r=CT::Scp::start(scpPendingSpec,true,Net::online(),activeSsh,
                                ESP.getFreeHeap(),ESP.getMaxAllocHeap());
        if(r.status==Status::Pending){
          if(pcFeedback.protocol())pcFeedback.emitStatus(r);
        }else{
          shellWrite("ERR: ");
          shellWriteLn(r.message?r.message:CT_TEXT(ScpFailed));
          shellPrompt();
        }
      }else if(enter || k==41 || ((m&0x11) && k==6) || c=='n' || c=='N'){
        scpAwaitConfirm=false;
        shellWriteLn(CT_TEXT(ScpCancelled));
        shellPrompt();
      }
      return true;
    }
    if(CT::Scp::active()){
      if(((m&0x11) && k==6) || k==41){
        CT::Scp::cancel();
        Sound::play(Sound::Back);
      }
      return true;
    }
#endif
    if(shellTerm && shellTerm->inScrollMode())return handleScrollKey(shellTerm,k,m,c);
    if(k==75 && isShiftOnly(m) && shellTerm && !shellTerm->inAltScreen() && shellTerm->enterScroll(9)){
      prefix.reset();scrollSearching=false;searchField.clear();scrollBarDirty=true;redraw=true;
      Sound::play(Sound::Move);return true;
    }
    if(k==43 && !m){complete(shellField,true);return true;}
    if((m&0x11) && k==6){ // Ctrl+C
      shellField.clear();shellHistPos=-1;inputOverflow=false;
      shellFinishInput();
      if(pc)pcFeedback.echoCancel();
      shellWrite("^C\r\n");
      shellPrompt();
      Sound::play(Sound::Back);
      return true;
    }
    if((m&0x11) && k==7 && !shellField.text[0]){ // Ctrl+D on empty line
      shellFinishInput();
      if(pc)pcFeedback.echoCancel();
      shellWriteLn(pcFeedback.protocol()?"exit":"");
      execShellLine("exit");
      if(page==LocalShellPage)shellPrompt();
      return true;
    }
    if((m&0x11) && k==15){ // Ctrl+L
      shellWrite("\x1b[2J\x1b[H");
      shellVisRows=1;shellCursorRow=0;
      shellRedrawInput();
      return true;
    }
    if(up){
      int total=CT::History::count(CT::History::Mode::Shell);
      if(total && shellHistPos+1<total){
        ++shellHistPos;shellField.set(CT::History::at(CT::History::Mode::Shell,shellHistPos));
        shellRedrawInput();
      }
      return true;
    }
    if(down){
      int total=CT::History::count(CT::History::Mode::Shell);
      if(shellHistPos>0 && shellHistPos<=total){
        --shellHistPos;shellField.set(CT::History::at(CT::History::Mode::Shell,shellHistPos));
      }else{
        shellHistPos=-1;shellField.clear();
      }
      shellRedrawInput();
      return true;
    }
    if(enter){submitShellInput();return true;}
    if(c>=32 && !(m&0x55) && strlen(shellField.text)>=CT::CommandLimit)inputOverflow=true;
    shellField.edit(k,m,c,CT::CommandLimit);
    if(!*shellField.text)inputOverflow=false;
    shellRedrawInput();
    return true;
  }
  redraw=true;hint="";
  if(cmdMode){
    if(k==43 && !m){complete(cmdField,false);return true;}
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
    if(up && CT::History::count(CT::History::Mode::Vi)){
      if(cmdHistPos+1<CT::History::count(CT::History::Mode::Vi))++cmdHistPos;
      cmdField.set(CT::History::at(CT::History::Mode::Vi,cmdHistPos));inputOverflow=false;
      if(pc)pcFeedback.echoLine(cmdField.text,cmdField.pos);
      return true;
    }
    if(down){
      int total=CT::History::count(CT::History::Mode::Vi);
      if(cmdHistPos>0 && cmdHistPos<=total){--cmdHistPos;cmdField.set(CT::History::at(CT::History::Mode::Vi,cmdHistPos));inputOverflow=false;}
      else{cmdHistPos=-1;cmdField.clear();inputOverflow=false;}
      if(pc)pcFeedback.echoLine(cmdField.text,cmdField.pos);
      return true;
    }
    if(enter){submitViInput();return true;}
    if(c>=32 && !(m&0x55) && strlen(cmdField.text)>=CT::CommandLimit){
      inputOverflow=true;
      Sound::play(Sound::Error);
    }
    cmdField.edit(k,m,c,CT::CommandLimit);
    if(!*cmdField.text)inputOverflow=false;
    if(pc)echoViMasked();
    return true;
  }
  bool deleting=false;
  bool normal=!isTextInputPage(page) && !confirmation(page) && page!=Connecting &&
              page!=Login && page!=Closing && page!=Scan && page!=Joining;
  if(normal){
    if(!searching){
      if(Terminal::dispatchingRepeat && !(m&0x11) && k!=81 && k!=82 && k!=75 && k!=78 &&
          c!='j' && c!='k')return true;
      if(counted(k,m,c))return true;
      auto action=prefix.feed(k,m,c,canJump(),canDelete());
      if((prefix.pending=='d' || action==Vi::Action::Delete) &&
         !sameDeleteTarget(prefix.pending=='d')){
        prefix.reset();hint=CT_TEXT(SelectionChangedTryAgain);Sound::play(Sound::Error);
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
    case Home:{
      // The dashboard uses Vi page motions only. Keep PgUp/PgDn in
      // the viewers and scrollback that already support them.
      int step=Vi::viPageStep(k,m,Grid::perPage);
      if(step==Grid::perPage || step==-Grid::perPage){turnHome(step>0?1:-1);break;}
      if(c>='1' && c<='4'){selected=c-'1';launch();}
      else if(enter || (isPlain(m) && k==15))launch();
      else if(k==79 || k==80 || k==81 || k==82 || step){
        int delta=step?step:k==79?1:k==80?-1:k==81?Grid::columns:-Grid::columns;
        int target=selected+delta;
        if(target>=0 && target<Grid::count){selected=target;Sound::play(Sound::Move);}
      }else moveRow(k,m,c,selected,Grid::count);
      break;
    }
    case Settings:{
#if CT_FEATURE_SSHD
      constexpr int count=6;
#else
      constexpr int count=5;
#endif
      if(moveRow(k,m,c,option,count))break;
      if(isBackKey(k,m)){back();break;}
      if(c>='1' && c<=char('0'+count)){option=c-'1';options();}
      else if(option==0 && isPlain(m) && c=='i'){activateSettings();editDeviceName();}
      else if(enter || (isPlain(m) && k==15) || k==79)options();
      else if((resume==Cable || resume==Shell || resume==LocalShellPage) && c=='[' && !(m&0x55))menu("scroll");
      break;
    }
    case MoreSettings:{
      int count=remote?6:5;
      if(moveRow(k,m,c,moreOpt,count))break;
      if(isBackKey(k,m)){back();break;}
      if(c>='1' && c<=char('0'+count)){moreOpt=c-'1';moreOptions();}
      else if(enter || (isPlain(m) && k==15) || k==79)moreOptions();
      break;
    }
#if CT_FEATURE_SSHD
    case RemoteAccessPage:{
      auto ss=CT::Sshd::snapshot();
#if CT_FEATURE_TUNNEL
      const int count=5;
#else
      const int count=4;
#endif
      if(moveRow(k,m,c,remoteOpt,count))break;
      if(isBackKey(k,m)){back();break;}
      if(enter || (isPlain(m) && k==15) || k==79){
        if(remoteOpt==0){
          if(ss.state==CT::Sshd::State::Off){
            Result r=menu("sshd","start");
            if(!r.ok() && r.status!=Status::Confirm)present(r);
          }else{
            remoteReturn=RemoteAccessPage;
            remoteConfirm=RemoteConfirmKind::Stop;
            Sound::play(Sound::Confirm);
            go(RemoteConfirmPage);
          }
        }else if(remoteOpt==1){
          remoteIdOpt=0;Sound::play(Sound::Confirm);go(RemoteIdentityPage);
        }else if(remoteOpt==2){
          if(CT::RemoteShare::isEnabled()){
            local(LocalOp::SshdShare,[]{CT::RemoteShare::disable();CT::Sshd::onShareChanged();return true;});
            Sound::play(Sound::Confirm);redraw=true;
          }else{
            remoteReturn=RemoteAccessPage;
            remoteConfirm=RemoteConfirmKind::Share;
            Sound::play(Sound::Confirm);
            go(RemoteConfirmPage);
          }
        }else if(remoteOpt==3){
#if CT_FEATURE_TUNNEL
          if(CT::Tunnel::isRunning()){
            CT::commands.submit(LocalOp::TunnelStop,context(),[]{return CT::Tunnel::stop(false,"Stopped by user");});
          }else
#endif
          CT::commands.submit(LocalOp::SshdStop,context(),[]{return CT::Sshd::stop("Stopped by user");});
          Sound::play(Sound::Confirm);redraw=true;
#if CT_FEATURE_TUNNEL
        }else if(remoteOpt==4){
          tunnelOpt=0;Sound::play(Sound::Confirm);go(TunnelPage);
#endif
        }
      }
      break;
    }
#if CT_FEATURE_TUNNEL
    case TunnelPage:{
      const int count=4;
      if(moveRow(k,m,c,tunnelOpt,count))break;
      if(isBackKey(k,m)){back();break;}
      if(enter || (isPlain(m) && k==15) || k==79){
        if(tunnelOpt==0){
          Result r=CT::Tunnel::isRunning()?menu("tunnel","stop"):menu("tunnel","start");
          if(!r.ok() && r.status!=Status::Confirm)present(r);
        }else if(tunnelOpt==1){
          if(CT::Tunnel::isRunning()){notice(CT_TEXT(RemoteStopFirst),TunnelPage);break;}
          remoteReturn=TunnelPage;
          remoteConfirm=RemoteConfirmKind::TunnelKey;
          Sound::play(Sound::Confirm);go(RemoteConfirmPage);
        }else if(tunnelOpt==2 || tunnelOpt==3){
          CT::TunnelAuth::Config cfg{};
          if(!CT::TunnelAuth::readConfig(cfg)){notice(CT_TEXT(TunnelNeedConfig),TunnelPage);break;}
          if(tunnelOpt==2){
            cfg.keepOnLock=cfg.keepOnLock?0:1;
            if(!cfg.keepOnLock)cfg.autoConnect=0;
          }else{
            if(!cfg.keepOnLock)cfg.keepOnLock=1;
            cfg.autoConnect=cfg.autoConnect?0:1;
          }
          Result r=CT::commands.submit(LocalOp::TunnelPolicy,context(),[&]{
            return CT::TunnelAuth::saveConfig(cfg)?Result{Status::Ok}:Result{Status::Unsaved,CT_TEXT(FailedToSaveToNvs)};
          });
          Sound::play(r.ok()?Sound::Confirm:Sound::Error);redraw=true;
        }
      }
      break;
    }
#endif
    case RemoteIdentityPage:{
      const int count=3;
      if(moveRow(k,m,c,remoteIdOpt,count))break;
      if(isBackKey(k,m)){back();break;}
      if(enter || (isPlain(m) && k==15) || k==79){
        if(remoteIdOpt==0){
          if(CT::Sshd::isRunning()){notice(CT_TEXT(RemoteStopFirst),RemoteIdentityPage);break;}
          remoteReturn=RemoteIdentityPage;
          remoteConfirm=RemoteConfirmKind::HostKey;
          Sound::play(Sound::Confirm);go(RemoteConfirmPage);
        }else if(remoteIdOpt==1){
          remotePathField.set("/mnt/sd/ct-owner.pub");
          Sound::play(Sound::Confirm);go(RemoteImportPathPage);
        }else if(remoteIdOpt==2){
          if(!CT::RemoteAuth::hasUserKey())break;
          remoteReturn=RemoteIdentityPage;
          remoteConfirm=RemoteConfirmKind::Revoke;
          Sound::play(Sound::Confirm);go(RemoteConfirmPage);
        }
      }
      break;
    }
    case RemoteImportPathPage:{
      if(k==41){back();break;}
      if(enter){
        if(CT::RemoteAuth::previewUserKeyFromPath(remotePathField.text,remoteKeyPreview)!=S::Error::Ok ||
           !remoteKeyPreview.valid){
          notice(CT_TEXT(RemoteImportPathBad),RemoteImportPathPage);
          break;
        }
        remoteReturn=RemoteIdentityPage;
        remoteConfirm=RemoteConfirmKind::UserKey;
        Sound::play(Sound::Confirm);go(RemoteConfirmPage);
        break;
      }
      remotePathField.edit(k,m,c,CT::Storage::MaxPath-1);
      break;
    }
    case RemoteConfirmPage:{
      if(isBackKey(k,m) || (isPlain(m) && (c=='n' || c=='N'))){back();break;}
      if(isPlain(m) && (c=='y' || c=='Y')){
        auto kind=remoteConfirm;
        Page ret=remoteReturn;
        remoteConfirm=RemoteConfirmKind::None;
        Result r{};
        if(kind==RemoteConfirmKind::Start){
          r=CT::commands.submit(LocalOp::SshdStart,context(),[]{
            if(!Net::online())return Result{Status::Denied,CT_TEXT(OfflineConnectWiFiFirst)};
            return CT::Sshd::startLan(WiFi.localIP().toString().c_str(),remoteConfirmPort);
          });
        }else if(kind==RemoteConfirmKind::Stop){
          r=CT::commands.submit(LocalOp::SshdStop,context(),[]{return CT::Sshd::stop();});
        }else if(kind==RemoteConfirmKind::HostKey){
          r=CT::commands.submit(LocalOp::SshdHostKey,context(),[]{
            if(CT::Sshd::isRunning())return Result{Status::Busy,CT_TEXT(RemoteStopFirst)};
            return CT::RemoteAuth::generateHostKey()?Result{Status::Ok,CT_TEXT(RemoteKeySaved)}
                                                    :Result{Status::Failed,CT_TEXT(FailedToSaveToNvs)};
          });
        }else if(kind==RemoteConfirmKind::UserKey){
          r=CT::commands.submit(LocalOp::SshdUserKey,context(),[]{
            if(CT::Sshd::isRunning())CT::Sshd::onAuthRevoked();
            return CT::RemoteAuth::commitUserKey(remoteKeyPreview)?Result{Status::Ok,CT_TEXT(RemoteKeySaved)}
                                                                  :Result{Status::Failed,CT_TEXT(RemoteImportFailed)};
          });
          remoteKeyPreview=CT::RemoteAuth::UserKeyPreview{};
        }else if(kind==RemoteConfirmKind::Revoke){
          r=CT::commands.submit(LocalOp::SshdRevoke,context(),[]{
            bool ok=CT::RemoteAuth::revokeUserKey();
            CT::Sshd::onAuthRevoked();
            return ok?Result{Status::Ok,CT_TEXT(RemoteKeyRevoked)}
                     :Result{Status::Failed,CT_TEXT(FailedToSaveToNvs)};
          });
        }else if(kind==RemoteConfirmKind::Share){
          r=CT::commands.submit(LocalOp::SshdShare,context(),[]{
            auto err=CT::RemoteShare::enable();
            CT::Sshd::onShareChanged();
            return err==S::Error::Ok?Result{Status::Ok}:Result{Status::Failed,CT_TEXT(RemoteShareMissing)};
          });
#if CT_FEATURE_TUNNEL
        }else if(kind==RemoteConfirmKind::TunnelStart){
          r=CT::commands.submit(LocalOp::TunnelStart,context(),[]{
            return CT::Tunnel::start(Net::online(),Net::online()?Net::ssid:nullptr,false,millis());
          });
        }else if(kind==RemoteConfirmKind::TunnelStop){
          bool disableAuto=tunnelStopDisableAuto;
          tunnelStopDisableAuto=false;
          r=CT::commands.submit(LocalOp::TunnelStop,context(),[disableAuto]{
            return CT::Tunnel::stop(disableAuto);
          });
        }else if(kind==RemoteConfirmKind::TunnelKey){
          r=CT::commands.submit(LocalOp::TunnelKey,context(),[]{
            if(CT::Tunnel::isRunning())return Result{Status::Busy,CT_TEXT(RemoteStopFirst)};
            return CT::TunnelAuth::generateClientKey()?Result{Status::Ok,CT_TEXT(RemoteKeySaved)}
                                                      :Result{Status::Failed,CT_TEXT(FailedToSaveToNvs)};
          });
#endif
        }
        Sound::play(r.ok() || r.status==Status::Pending?Sound::Confirm:Sound::Error);
        go(ret);
        if(ret==LocalShellPage){
          if(r.message && *r.message)shellWriteLn(r.message);
          shellPrompt();
        }else if(!r.ok() && r.status!=Status::Pending && r.message && *r.message){
          notice(r.message,ret);
        }
      }
      break;
    }
#endif
    case LanguagePage:
      if(moveRow(k,m,c,languageOpt,2))break;
      if(isBackKey(k,m)){back();break;}
      if(open){
        Result r=menu("language",CT::I18n::locale(CT::I18n::Language(languageOpt)));
        if(pc)pcFeedback.track(r);
        if(r.ok()){Sound::play(Sound::Confirm);go(gridReturn==LanguagePage?Home:MoreSettings);}
      }
      break;
    case PowerSettings:{
      using CT::Options::minutes;
      constexpr int count=sizeof minutes/sizeof *minutes;
      if(isPlain(m) && c=='h')k=80;
      if(isPlain(m) && c=='q'){back();break;}
      if(moveRow(k,m,c,powerOpt,3))break;
      if(enter || k==79 || k==80 || k==44 || (isPlain(m) && k==15)){
        if(powerOpt==0){
          int idx=0;for(int i=0;i<count;i++)if(minutes[i]==idleMin)idx=i;
          menuOption(CT::Options::Key::Idle,minutes[(idx+(k==80?count-1:1))%count]);
        }else if(powerOpt==1){
          menuOption(CT::Options::Key::Standby,!stbStyle);
        }else{
          menu("clock");
        }
      }
      break;
    }
    case PinSetup:{
      if(enter){
        if(pinSetupStep==0){
          if(pinLockRemaining()){
            secret.clear();hint=CT_TEXT(TooManyWrongPinsPleaseWait);Sound::play(Sound::Error);break;
          }
          if(!local(LocalOp::VerifyPin,[]{return Profiles::verifyPin(secret.text);})){
            secret.clear();
            bool lockedOut=recordPinFailure();
            hint=lockedOut?CT_TEXT(TooManyWrongPinsPleaseWait):CT_TEXT(CurrentPinIncorrect);
            Sound::play(Sound::Error);break;
          }
          clearPinFailure();
          secret.clear();pinSetupStep=1;Sound::play(Sound::Confirm);break;
        }
        if(pinSetupStep==1){
          size_t len=strlen(secret.text);
          if(len==0){
            if(local(LocalOp::ClearPin,[]{return Profiles::clearPin();})){
              Sound::play(Sound::Confirm);notice(CT_TEXT(PinLockDisabled),Settings,false);
            }else{hint=CT_TEXT(CouldNotClearPin);Sound::play(Sound::Error);}
            break;
          }
          if(len<4 || len>6){hint=CT_TEXT(PinRules);Sound::play(Sound::Error);break;}
          strlcpy(pinDraft,secret.text,sizeof pinDraft);
          secret.clear();pinSetupStep=2;Sound::play(Sound::Confirm);break;
        }
        if(pinSetupStep==2){
          if(strcmp(secret.text,pinDraft)){
            secret.clear();Profiles::wipe(pinDraft,sizeof pinDraft);
            pinSetupStep=1;hint=CT_TEXT(PinsDidNotMatchTryAgain);Sound::play(Sound::Error);break;
          }
          bool ok=local(LocalOp::SavePin,[]{return Profiles::savePin(pinDraft);});
          secret.clear();Profiles::wipe(pinDraft,sizeof pinDraft);
          if(ok){Sound::play(Sound::Confirm);notice(CT_TEXT(PinLockEnabled),Settings,false);}
          else{hint=CT_TEXT(CouldNotSavePin);Sound::play(Sound::Error);}
          break;
        }
      }
      if((c>='0' && c<='9') || k==42 || k==76 || k==80 || k==79 || (m&0x11))
        secret.edit(k,m,(c>='0'&&c<='9')?c:0,6);
      break;
    }
    case Info:
      if(moveRow(k,m,c,infoScroll,5,10))break;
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
        if(!accepted){hint=CT_TEXT(ReconnectUnavailable);Sound::play(Sound::Error);}
        else Sound::play(Sound::Confirm);
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case ForgetBt:
      if(isPlain(m) && k==28){
        bool accepted=local(LocalOp::ConfirmForget,[]{return keyboardForget();});go(Bluetooth);
        if(!accepted){hint=CT_TEXT(ForgetUnavailable);Sound::play(Sound::Error);}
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
          go(SavedWifi);hint=CT_TEXT(NetworkForgotten);
        }else{hint=CT_TEXT(CouldNotDeleteNetwork);Sound::play(Sound::Error);}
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
          hint=CT_TEXT(WifiSecurityRequired);Sound::play(Sound::Error);break;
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
        if(protectedAP && strlen(secret.text)<8){hint=CT_TEXT(WifiPasswordLength);Sound::play(Sound::Error);break;}
        startJoin(ssid,protectedAP?secret.text:"");
      }else if(protectedAP)secret.edit(k,m,c,63);
      break;
    case Network:
      if(enter){Sound::play(Sound::Confirm);go(Home);}
      else if(isBackKey(k,m))back();
      break;
    case Sessions:
      if(isBackKey(k,m))back();
      else if(!moveRow(k,m,c,sessionRow,sessionCount,8) && open && sessionCount)
        present(chooseBuffer(sessionIds[sessionRow]));
      break;
    case GroupName:
      if(enter){
        if(groupRevision!=T::revision || anySshActive()){go(Accounts);hint=CT_TEXT(SelectionChangedTryAgain);break;}
        auto r=CT::commands.submit(LocalOp::RenameGroup,context(),[]{
          return O::result(T::rename(groupEdit,alias.text));
        });
        if(r.ok()){go(Accounts);refreshCt(groupEdit);}
        else present(r);
      }else alias.edit(k,m,c,25);
      break;
    case Accounts:case Details:
      if(page==Details && isBackKey(k,m)){back();break;}
      chooseAccount(k,m,c,enter,deleting);break;
    case Forget:
      if(isPlain(m) && k==28){
        if(local(LocalOp::DeleteAccount,[]{
          char current[T::Path];
          return deleteRevision==T::revision && T::path(deleteId,current) &&
                 !strcmp(current,deletePath) && T::remove(deleteId)==T::Error::Ok;
        })){host.clear();user.clear();port.set("22");Sound::play(Sound::Confirm);
          if(deleteReturn==LocalShellPage){go(LocalShellPage);if(pc)pcFeedback.emitStatus({});shellPrompt();}
          else{row=previousRow;go(deleteReturn==Details?Accounts:deleteReturn);}
        }
        else{
          hint=CT_TEXT(CouldNotDeleteAccount);Sound::play(Sound::Error);
          if(pc && !pcFeedback.protocol())pcFeedback.emitStatus({Status::Failed,hint});
        }
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case KeyInfo:
      if(isBackKey(k,m)){back();break;}
      if(enter){
        if(!keyLoaded){
          if(local(LocalOp::CreateKey,createDeviceKey))Sound::play(Sound::Confirm);
          else{hint=CT_TEXT(CouldNotGenerateSshKey);Sound::play(Sound::Error);}
        }else{regenReturn=KeyInfo;Sound::play(Sound::Confirm);go(RegenKey);}
      }else if(deleting && keyLoaded){Sound::play(Sound::Confirm);go(ForgetKey);}
      break;
    case RegenKey:
      if(isPlain(m) && k==28){
        Page ret=regenReturn;
        if(local(LocalOp::CreateKey,createDeviceKey)){
          Sound::play(Sound::Confirm);
          if(ret==LocalShellPage){
            go(LocalShellPage);

            shellWriteLn(keyFinger);
            shellPrompt();
          }else go(KeyInfo);
        }else{
          loadKeyView();
          Sound::play(Sound::Error);
          if(ret==LocalShellPage){
            go(LocalShellPage);
            shellWrite("ERR: ");shellWriteLn(CT_TEXT(CouldNotSaveNewSshKey));
            shellPrompt();
          }else{go(KeyInfo);hint=CT_TEXT(CouldNotSaveNewSshKey);}
        }
      }else if(k==17 || isBackKey(k,m))back();
      break;
    case ForgetKey:
      if(isPlain(m) && k==28){
        if(local(LocalOp::EraseKey,[]{return Profiles::eraseKey();})){loadKeyView();Sound::play(Sound::Confirm);go(KeyInfo);}
        else{go(KeyInfo);hint=CT_TEXT(CouldNotDeleteSshKey);Sound::play(Sound::Error);}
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
    case HistoryConfirm:
      if(isPlain(m) && c=='y'){
        Result r=CT::commands.submit(LocalOp::ClearHistory,context(),[]{
          return CT::History::clear(historyMode,historyTarget);
        });
        cmdHistPos=shellHistPos=-1;
        Page ret=historyReturn;
        go(ret);
        if(r.ok()){
          Sound::play(Sound::Confirm);
          if(ret==LocalShellPage){if(pc)pcFeedback.emitStatus({});shellPrompt();}
          else if(pc)pcFeedback.emitStatus({});
        }else{
          Sound::play(Sound::Error);
          const char *msg=(r.message && *r.message)?r.message:CT_TEXT(Failed);
          if(ret==LocalShellPage){
            if(pc && pcFeedback.protocol()){
              if(shellTerm){shellTerm->receive("ERR: ",5);shellTerm->receive(msg,strlen(msg));shellTerm->receive("\r\n",2);}
              pcFeedback.emitStatus(r);
            }else{
              shellWrite("ERR: ");shellWriteLn(msg);
            }
            shellPrompt();
          }else{
            hint=msg;
            if(pc)pcFeedback.emitStatus(r);
          }
        }
      }else if(isBackKey(k,m) || c=='n' || c=='N')back();
      break;
    case RebootConfirm:
      if(isPlain(m) && c=='y'){
        Result r=CT::commands.submit(LocalOp::Reboot,context(),[]{
          if(foregroundBusy())return Result{Status::Busy,CT_TEXT(EndSshFirstQ)};
          CT::Storage::unmount();
#ifdef ARDUINO_ARCH_ESP32
          if(pc && pcFeedback.protocol())Serial.print("OK\r\n");
          WiFi.disconnect(true);
          WiFi.mode(WIFI_OFF);
          Serial.flush();
          delay(50);
#endif
          ESP.restart();
          return Result{};
        });
        Page ret=rebootReturn;
        go(ret);
        if(r.ok()){
          if(pc)pcFeedback.emitStatus({});
        }else{
          Sound::play(Sound::Error);
          const char *msg=(r.message && *r.message)?r.message:CT_TEXT(Failed);
          if(ret==LocalShellPage){
            if(pc && pcFeedback.protocol())pcFeedback.emitStatus(r);
            shellWrite("ERR: ");shellWriteLn(msg);shellPrompt();
          }
          else{hint=msg;if(pc)pcFeedback.emitStatus(r);}
        }
      }else if(isBackKey(k,m) || c=='n' || c=='N')back();
      break;
    case Intro:
    case VersionPage:
      if(isBackKey(k,m) || enter)back();
      break;
    case Leave:
      if(isBackKey(k,m)){back();break;}
      if(moveRow(k,m,c,diagOpt,3))break;
      if(open){
        if(diagOpt==2)menu("q");
        else if(diagOpt==0)menuOption(CT::Options::Key::WifiMode,!fastWifi);
        else menuOption(CT::Options::Key::BleMode,!shareRadio);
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
      if(isPlain(m) && k==20){back();break;}
      if(c=='~' && !(m&0x55)){
        auto err=loadSdDir("cyberterm");
        if(err==S::Error::Ok){sdRow=sdCount?0:-1;prefix.reset();Sound::play(Sound::Confirm);}
        else hint=S::errorMessage(err);
        break;
      }
      if(k==80 || (isPlain(m) && k==11) || (open && sdRow<0)){
        if(!*sdDir){selectMount(K::Mnt);go(Home);break;}
        O::Path parent,old;
        const char *tail=strrchr(sdDir,'/');
        strcpy(old,tail?tail+1:sdDir);
        S::parentPath(sdDir,parent,sizeof parent);
        auto err=loadSdDir(parent);
        if(err!=S::Error::Ok){leaveSd();break;}
        sdRow=0;
        for(size_t i=0;i<sdCount;i++)if(sdEntries[i].isDir && !strcmp(sdEntries[i].name,old))sdRow=i;
        prefix.reset();Sound::play(Sound::Back);break;
      }
      if(isPlain(m) && c=='i'){hint=CT_TEXT(SdReadOnly);break;}
      int offset=!!*sdDir,index=sdRow+offset;
      if(moveRow(k,m,c,index,int(sdCount)+offset,8)){sdRow=index-offset;break;}
      if((deleting || open) && sdRow>=0 && sdRow<int(sdCount)){
        O::Path next;
        auto &e=sdEntries[sdRow];
        if(!S::joinPath(sdDir,e.name,next,sizeof next)){hint=CT_TEXT(InvalidSdPath);break;}
        if(deleting){present(confirmSd(next,e.isDir,e.size));break;}
        if(e.isDir){
          auto err=loadSdDir(next);
          if(err==S::Error::NoCard){leaveSd();break;}
          if(err!=S::Error::Ok){hint=S::errorMessage(err);break;}
          sdRow=sdCount?0:-1;prefix.reset();Sound::play(Sound::Confirm);
        }else{
          auto err=openSdViewer(next,true);
          if(err==S::Error::Ok)go(SdViewer);
          else hint=S::errorMessage(err);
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
        uint64_t stamp=0;
        auto err=CT::Storage::statPath(sdDeletePath,isDir,size,&stamp);
        if(deleteMedium!=S::generation || context().locked || err==S::Error::NoCard){leaveSd();break;}
        if(err==CT::Storage::Error::Ok){
          if(isDir!=sdDeleteIsDir || size!=sdDeleteSize || stamp!=deleteStamp){back();hint=CT_TEXT(TargetChangedRefreshAndRetry);break;}
          err=CT::Storage::removePath(sdDeletePath,deleteMedium);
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
          if(ret==LocalShellPage){if(pc)pcFeedback.emitStatus({});shellPrompt();}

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
          if(strlen(secret.text)<4){hint=CT_TEXT(PassphraseMinChars);Sound::play(Sound::Error);break;}
          strlcpy(backupPassDraft,secret.text,sizeof backupPassDraft);
          secret.clear();backupStep=1;Sound::play(Sound::Move);
        }else{
          if(strcmp(secret.text,backupPassDraft)!=0){
            secret.clear();Profiles::wipe(backupPassDraft,sizeof backupPassDraft);
            backupStep=0;hint=CT_TEXT(PassphrasesDidNotMatch);Sound::play(Sound::Error);
            break;
          }
          uint32_t nowUtc=0;
#ifdef ARDUINO_ARCH_ESP32
          time_t tnow=time(nullptr);
          if(tnow>=1700000000)nowUtc=uint32_t(tnow);
#endif
          CT::Backup::Status st=CT::Backup::Status::StorageErr;
          CT::commands.submit(LocalOp::BackupSave,context(),[&]()->Result{
            if(S::ensureMounted()!=S::Error::Ok || backupMedium!=S::generation)return {Status::Failed};
            st=CT::Backup::save(backupPath,version,nowUtc,secret.text,&backupMeta);
            return st==CT::Backup::Status::Ok?Result{}:Result{Status::Failed,CT::Backup::statusMessage(st)};
          });
          secret.clear();Profiles::wipe(backupPassDraft,sizeof backupPassDraft);
          if(!sdContext())CT::Storage::unmount();
          if(st==CT::Backup::Status::Ok){
            Sound::play(Sound::Confirm);
            Page ret=backupReturn;
            go(ret);
            if(ret==LocalShellPage){
              shellWriteLn(backupMeta.path);shellPrompt();
            }else{
              hint=backupMeta.path;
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
          present(confirmSd(sdDeletePath,false,sdEntries[backupRow].size));
        }
        break;
      }
      if((enter || k==79 || (isPlain(m) && k==15)) && backupCount && backupRow>=0 && backupRow<int(backupCount)){
        if(!CT::Storage::joinPath("cyberterm/backups",sdEntries[backupRow].name,backupPath,sizeof backupPath)){
          hint=CT_TEXT(InvalidBackupPath);Sound::play(Sound::Error);break;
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
        if(strlen(secret.text)<4){hint=CT_TEXT(EnterBackupPassphrase);Sound::play(Sound::Error);break;}
        CT::Backup::Status st=CT::Backup::Status::StorageErr;
        CT::commands.submit(LocalOp::BackupLoad,context(),[&]()->Result{
          if(S::ensureMounted()!=S::Error::Ok || backupMedium!=S::generation)return {Status::Failed};
          st=CT::Backup::load(backupPath,secret.text,&backupMeta);
          return st==CT::Backup::Status::Ok?Result{}:Result{Status::Failed,CT::Backup::statusMessage(st)};
        });
        secret.clear();
        if(st==CT::Backup::Status::Ok){
          ctDir=0;row=0;listedDir=-1;ctCount=0;accountSearch={};
          deleteId=0;deleteRevision=0;deletePath[0]=sdDeletePath[0]=0;
          listingOwner=Home;scriptPlan.clear();loadKeyView();
          Sound::setEnabled(Profiles::soundEnabled());
          idleMin=Profiles::idleMinutes();
          stbStyle=Profiles::standbyStyle();
          Net::idle();
          if(!sdContext())CT::Storage::unmount();
          Sound::play(Sound::Confirm);
          Page ret=backupReturn;
          go(ret);
          if(ret==LocalShellPage){
            char line[80];
            snprintf(line,sizeof line,CT_TEXT(RestoredFromWifiSsh),
                     backupMeta.fwVersion,unsigned(backupMeta.wifiCount),unsigned(backupMeta.sshCount));
            shellWriteLn(line);shellPrompt();
          }else{
            static char okMsg[64];
            snprintf(okMsg,sizeof okMsg,CT_TEXT(RestoredFrom),backupMeta.fwVersion);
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
  if(keyCmdOff<keyCmdLen && keyRecipient.id && keyRecipient==window.lookup(idx+1)){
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
  resetCompletion();
  abortLocal();
  if(editingName)go(Settings);
  prefix.reset();Tutor::prefix.reset();searching=scrollSearching=false;searchField.clear();
  redraw=scrollBarDirty=true;
  if(page==TutorPage)Tutor::confirming=false;
  if(page==SdDeleteConfirm || page==SessionConfirm || page==HistoryConfirm || page==RebootConfirm || page==PinResetConfirm ||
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
  fgSlot=lastFgSlot=idx;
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
#if CT_RLCD_42C
static bool acceptsTouch(){
  if(page!=paintedPage || cmdMode || searching || editingName || prefix.pending ||
     prefix.count || confirmation(page) || context().locked || ownsShellInput())return false;
  switch(page){
    case Accounts:return paintedTree==T::revision && listedDir==ctDir;
    case SdBrowser:case BackupListPage:return paintedCard==S::generation;
    case Home:case Settings:case MoreSettings:case LanguagePage:case PowerSettings:
    case Info:case Bluetooth:case Wireless:case SavedWifi:case Networks:case Network:
    case Sessions:case Details:case Help:case VersionPage:case Leave:case SdViewer:
    case Intro:case KeyInfo:case RemoteAccessPage:case RemoteIdentityPage:case TunnelPage:return true;
    default:return false;
  }
}
void touchSample(Touch::Sample sample,uint32_t now){
  if(!acceptsTouch()){finger.cancel();return;}
  auto action=finger.feed(sample,now);
  if(page==Home){
    if(action==Touch::Action::Back || action==Touch::Action::Next){
      turnHome(action==Touch::Action::Next?1:-1);
    }else if(action==Touch::Action::Tap){
      int hit=Grid::hit(selected,finger.x,finger.y);
      if(hit>=0 && hit==Grid::hit(selected,finger.endX,finger.endY)){
        selected=hit;key(40,0,0);
      }
    }
    return;
  }
  if(action==Touch::Action::Back){
    if(page==PowerSettings && gridReturn!=PowerSettings){
      touchActivity();Sound::play(Sound::Back);go(MoreSettings);
    }else if((page==Accounts && ctDir) || (page==SdBrowser && *sdDir)){
      key(80,0,0); // Parent directory, as with Left.
    }else key(41,0,0);
  }else if(action==Touch::Action::Tap){
    int hit=visibleMenu.hit(finger.x,finger.y);
    if(hit<0 || hit!=visibleMenu.hit(finger.endX,finger.endY))return;
    *visibleMenu.cursor=visibleMenu.rows[hit].index;
    key(40,0,0); // Same selection, policies and confirmations as Enter.
  }
}
#ifdef ARDUINO_ARCH_ESP32
static void pollTouch(){
  static uint32_t last;
  static unsigned interval=20;
  uint32_t now=millis();
  if(now-last<interval)return;
  last=now;
  if(!acceptsTouch()){finger.cancel();return;}
  Touch::Sample sample;
  if(!Touch::read(sample)){
    finger.cancel();interval=250;return;
  }
  interval=20;
  touchSample(sample,now);
}
#endif
#endif
void poll(){
#ifdef CT_EXTERNAL_ENDPOINTS
  pollDevices();
#endif
  if(candidates && (candidates->generation!=S::generation || candidates->revision!=T::revision)){
    resetCompletion();redraw=true;
  }
  if(page==SdViewer && viewerSteps)advanceViewer();
  if(fileTask && (!pc || !pcFeedback.pending())){
    Result r=fileTask->step(shellWrite);
    if(r.status!=Status::Pending)finishFile(r);
  }
  static uint32_t lastCardCheck;
  if(!editor && !fileTask &&
#ifdef CT_EXTERNAL_ENDPOINTS
     !deviceTask &&
#endif
#if CT_FEATURE_SCP
     CT::Scp::state()==CT::Scp::State::Idle && !scpAwaitConfirm &&
#endif
     (sdContext() || page==SdViewer || page==SdDeleteConfirm) && uint32_t(millis()-lastCardCheck)>=350){
    lastCardCheck=millis();
    if(S::ensureMounted()!=S::Error::Ok || (sdContext() && mountedGeneration!=S::generation) ||
       (page==SdViewer && viewMedium!=S::generation) ||
       (page==SdDeleteConfirm && deleteMedium!=S::generation))
      leaveSd();
  }
  if(page==Splash){
    if(!splashShown || millis()-since<3000)return;
    touchActivity();
    const Page first=CT::Board::firstRunTutor && !Profiles::tutorSeen()?TutorPage:Home;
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
#if CT_FEATURE_SSHD
  CT::Sshd::poll();
  if(CT::Sshd::isRunning()){
    CT::Sshd::onWifiState(Net::online(),Net::online()?WiFi.localIP().toString().c_str():nullptr);
  }
  if(page==RemoteConfirmPage && remoteConfirm==RemoteConfirmKind::Start &&
     (!Net::online() || strcmp(remoteConfirmIp,WiFi.localIP().toString().c_str())!=0)){
    remoteConfirm=RemoteConfirmKind::None;
    go(remoteReturn);
  }
#endif
#if CT_FEATURE_TUNNEL
  CT::Tunnel::poll(Net::online(),Net::online()?Net::ssid:nullptr,millis());
  if(CT::Tunnel::isRunning()){
    CT::Tunnel::onWifiState(Net::online(),Net::online()?Net::ssid:nullptr,millis());
  }
#endif
  if(Clock::consumeChanged()){
    clockChanged=true;
    if(page!=Splash && view()==Local)redraw=true;
  }
#if CT_FEATURE_PING
  if(CT::Ping::active() && (!Net::online() || context().locked))CT::Ping::cancel();
  {
    CT::Ping::Event ev{};
    while(CT::Ping::popEvent(ev)){
      char line[96];
      if(ev.type==CT::Ping::Event::Type::Reply){
        snprintf(line,sizeof line,"%u bytes from %s: seq=%u ttl=%u time=%u ms",
                 unsigned(ev.bytes),CT::Ping::targetIp(),unsigned(ev.seq),
                 unsigned(ev.ttl),unsigned(ev.rttMs));
        shellWriteLn(line);
      }else if(ev.type==CT::Ping::Event::Type::Timeout){
        snprintf(line,sizeof line,"Request timeout for seq=%u",unsigned(ev.seq));
        shellWriteLn(line);
      }else if(ev.type==CT::Ping::Event::Type::Done){
        CT::Ping::Summary sum{};
        CT::Ping::finish(sum);
        unsigned loss=sum.sent?unsigned(((sum.sent-sum.received)*100u)/sum.sent):0u;
        snprintf(line,sizeof line,"--- %s ping statistics ---",sum.host);
        shellWriteLn(line);
        snprintf(line,sizeof line,"%u sent, %u received, %u%% loss",
                 unsigned(sum.sent),unsigned(sum.received),loss);
        shellWriteLn(line);
        if(sum.received){
          unsigned avg=unsigned(sum.sumRtt/sum.received);
          snprintf(line,sizeof line,"rtt min/avg/max = %u/%u/%u ms",
                   unsigned(sum.minRtt),avg,unsigned(sum.maxRtt));
          shellWriteLn(line);
        }
        if(sum.cancelled)shellWriteLn(CT_TEXT(PingCancelled));
        if(page==LocalShellPage)shellPrompt();
      }
      redraw=true;
    }
  }
#endif
#if CT_FEATURE_SCP
  if(scpAwaitConfirm && (context().locked || !Net::online() || S::generation!=scpConfirmGen)){
    scpAwaitConfirm=false;
    if(page==LocalShellPage){shellWriteLn(CT_TEXT(ScpCancelled));shellPrompt();}
  }
  if(CT::Scp::active() && (!Net::online() || context().locked))CT::Scp::cancel();
  {
    CT::Scp::Progress prog{};
    if(CT::Scp::pollProgress(prog) && prog.done && prog.elapsedMs>=500 && page==LocalShellPage){
      auto fmtSize=[](uint64_t b,char *out,size_t cap){
        if(b<1024ULL)snprintf(out,cap,"%uB",unsigned(b));
        else if(b<1048576ULL){
          uint64_t kb=b/1024ULL,t=((b%1024ULL)*10ULL)/1024ULL;
          snprintf(out,cap,"%u.%uK",unsigned(kb),unsigned(t));
        }else{
          uint64_t mb=b/1048576ULL,t=((b%1048576ULL)*10ULL)/1048576ULL;
          snprintf(out,cap,"%u.%uM",unsigned(mb),unsigned(t));
        }
      };
      char dStr[16],tStr[16],rStr[16],eStr[16]{};
      fmtSize(prog.done,dStr,sizeof dStr);
      uint64_t bps=prog.elapsedMs?(prog.done*1000ULL)/prog.elapsedMs:0;
      fmtSize(bps,rStr,sizeof rStr);
      char line[80];
      if(prog.hasTotal && prog.total>0){
        unsigned pct=unsigned((prog.done*100u)/prog.total);
        fmtSize(prog.total,tStr,sizeof tStr);
        if(bps>0 && prog.total>prog.done){
          uint64_t sec=(prog.total-prog.done)/bps;
          if(sec<60)snprintf(eStr,sizeof eStr," %us",unsigned(sec));
          else snprintf(eStr,sizeof eStr," %um%02us",unsigned(sec/60),unsigned(sec%60));
        }
        snprintf(line,sizeof line,"SCP %s/%s %u%% %s/s%s",dStr,tStr,pct,rStr,eStr);
      }else{
        snprintf(line,sizeof line,"SCP %s %s/s",dStr,rStr);
      }
      shellWrite("\r\x1b[K");shellWrite(line);scpProgress=true;
      redraw=true;
    }
    CT::Scp::Summary sum{};
    if(CT::Scp::finish(sum)){
      if(scpProgress){shellWrite("\r\x1b[K");scpProgress=false;}
      if(sum.outcome==CT::Scp::Outcome::NeedOverwrite && page==LocalShellPage &&
         Net::online() && scpPendingSpec.generation==S::generation){
        if(sum.resolvedRemotePath[0]){
          strlcpy(scpPendingSpec.remotePath,sum.resolvedRemotePath,sizeof scpPendingSpec.remotePath);
          scpPendingSpec.remoteTrailingSlash=false;
        }
        scpAwaitConfirm=true;scpConfirmGen=S::generation;
        overwritePrompt();
        if(pcFeedback.protocol())pcFeedback.emitStatus({Status::Confirm});
      }else if(sum.outcome==CT::Scp::Outcome::Ok){
        if(pc)pcFeedback.emitStatus({});
        if(page==LocalShellPage)shellPrompt();
      }else{
        shellWrite("ERR: ");
        shellWriteLn(sum.outcome==CT::Scp::Outcome::NeedOverwrite?CT_TEXT(ScpCancelled):
                     sum.message?sum.message:CT_TEXT(ScpFailed));
        if(sum.cleanupNote[0])shellWriteLn(sum.cleanupNote);
        if(page==LocalShellPage)shellPrompt();
      }
      redraw=true;
    }
  }
#endif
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
  if(redirSink && redirSink->awaitingConfirm &&
     (context().locked ||
      (redirSink->target.kind==K::Sd &&
       !S::sameMedium(redirSink->expectedGen,redirSink->expectedSerial)) ||
      (redirSink->target.kind==K::Connections &&
       (anySshActive() || T::revision!=redirSink->expectedRev)))){
    release(redirSink);
    if(page==LocalShellPage){shellWriteLn(CT_TEXT(RedirectCancelled));shellPrompt();}
  }
  for(int i=0;i<Remote::MaxSessions;++i){
    auto &sl=sshSlots[i];
    if(sl.sess.isIdle())continue;
    auto phase=Remote::phase(sl.sess.remoteId);
    if(phase==Remote::Finished){
      bool wasLive=(sl.term!=nullptr);
      bool wasFg=(i==fgSlot);
      bool visible=window.front().id==i+1;
      bool wasPend=(i==pendingSlot);
      bool temporary=sl.sess.temporary();
      bool stopped=sl.userStopped;
      delete sl.term;sl.term=nullptr;
      retireBuffer(i+1);
      const char *status=sl.sess.finish();
      if(temporary)Profiles::wipe(&sl.meta,sizeof sl.meta);
      if(scriptSshOp && scriptSshOp==sl.sess.login.serial){
        scriptOp.update(scriptOp.serial,sl.sess.login.result.status,sl.sess.login.result.message);
        scriptSshOp=0;
      }
      if(wasPend)pendingSlot=-1;
      if(keyRecipient.id==i+1)keyCmdOff=keyCmdLen=0;
      if(wasFg){fgSlot=-1;syncFgRemote();}
      if(prevSlot==i)prevSlot=-1;
      if(lastFgSlot==i)lastFgSlot=-1;
      if(!anySshActive()){
        if(shareRadio)keyboardShareRadio(false);
        shareRadio=false;wifiLatency(false);
      }
      prefix.reset();
      if(wasFg && resume==Shell)resume=Home;
      if(wasFg && shellReturn==Shell)shellReturn=Home;
      if(page==SessionConfirm && sessionRequest.ids[i])finishSessionRequest(false);
      bool fgVisible=wasPend || (wasFg && visible && (page==Shell || page==Leave || page==Closing ||
                     page==Settings || page==PinUnlock || page==PinResetConfirm || page==StandbyPage));
      if(fgVisible){
        row=0;resume=Home;
        if(page==StandbyPage || page==PinUnlock || page==PinResetConfirm){
          standbyReturn=unlockTarget=Home;
          afterNotice=helpReturn=Home;
        }else if(wasLive && !temporary && !stopped && !keyChanged){
          setFields(sl.meta);
          message=status;Sound::play(Sound::Error);go(Disconnected);
        }else if(stopped && onlineCount()>0){
          int alt=(prevSlot>=0 && sshSlots[prevSlot].sess.isLive())?prevSlot:findNextLiveSlot(-1,+1);
          if(alt>=0)switchToSlot(alt);
          else notice(status,Accounts);
        }else{
          const char *baseMsg=keyChanged?CT_TEXT(HostKeyChangedConnectionBlocked):status;
          if(scriptAppliedNote[0]){
            static char failNote[96];
            snprintf(failNote,sizeof failNote,"%s (%s)",baseMsg?baseMsg:CT_TEXT(SshFailed),scriptAppliedNote);
            scriptAppliedNote[0]=0;
            notice(failNote,Accounts);
          }else notice(baseMsg,Accounts);
        }
        scriptAppliedNote[0]=0;
        wasOnline=(onlineCount()>0);userStopped=false;keyChanged=false;
      }else{
        // Background session ended: record status without disturbing foreground.
        if(!stopped && !temporary){sl.disconnected=true;sl.disconnectMsg=status;}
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
      if(i==fgSlot && window.front().id==i+1)pumpSlot(i,16,true);
      else pumpSlot(i,2,false); // throttle background sessions to protect foreground responsiveness
    }
  }
  if(!context().locked && !anySshActive() && !ownsShellInput() &&
     !cmdMode && !searching && !editingName &&
     page!=Splash && page!=Cable && page!=Shell && page!=StandbyPage && !confirmation(page) &&
     page!=BackupSavePage && page!=BackupLoadPage && page!=Connecting && page!=Login && page!=Closing &&
     page!=Scan && page!=Joining && !(page==LocalShellPage && shellField.text[0])
#if CT_FEATURE_PING
     && CT::Ping::state()==CT::Ping::State::Idle
#endif
#if CT_FEATURE_SCP
     && CT::Scp::state()==CT::Scp::State::Idle && !scpAwaitConfirm
#endif
  ){
    CT::History::poll(millis());
  }
  if(pc)pcFeedback.poll(operationResult);
  CT::UsbExchange::poll(context().locked, foregroundBusy());
  if(CT::UsbExchange::busyIo())touchActivity();
#if CT_RLCD_42C && defined(ARDUINO_ARCH_ESP32)
  pollTouch();
#endif
}
static void label(U8G2 *g,int y,const char *s,bool selected=false){
  if(selected){CT::Display::listFocus(y);g->drawBox(8,y-15,384,21);g->setDrawColor(0);}
  g->setFont(selected?u8g2_font_8x13B_tf:u8g2_font_8x13_tf);
  CT::Text::draw(g,16,y,s,368);g->setDrawColor(1);
}
static inline void choice(U8G2 *g,int y,const char *s,int &cursor,int index){
#if CT_RLCD_42C
  visibleMenu.add(cursor,index,y-15);
#endif
  label(g,y,s,cursor==index);
}
template<unsigned Size>
static void field(U8G2 *g,int y,const char *name,const InputField<Size> &f,bool active,bool masked=false){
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
  CT::Text::draw(g,16,y,text,368);
}
static void splash(U8G2 *g){
  g->drawFrame(13,13,374,274);
  g->drawBox(154,72,92,44);
  CT::Display::splashPrompt(g);
  g->setFont(u8g2_font_logisoso32_tf);
  g->drawStr((400-g->getStrWidth("CyberTerm"))/2,171,"CyberTerm");
  CT::Display::splashRule(g);
  g->setFont(u8g2_font_10x20_tf);
  g->drawStr((400-g->getStrWidth(version))/2,225,version);
  g->sendBuffer();
  if(!splashShown){splashShown=true;since=millis();}
}
static void information(U8G2 *g){
  char b[96];
  // Four identity rows above the ten existing diagnostics. Skip hidden
  // rows before passing coordinates to the unsigned display API.
  auto line=[&](int rowIndex,const char *s,bool selected=false){
    int i=rowIndex-infoScroll;
    if(i>=0 && i<10)label(g,47+i*20,s,selected);
  };
  line(0,CT_TEXT(Identity),true);
  for(int i=0;i<3;++i){identityLine(i,b,sizeof b);line(i+1,b);}
  snprintf(b,sizeof b,"ESP32-S3    %u MHz    Flash %u MiB    %s",
           unsigned(ESP.getCpuFreqMHz()),unsigned(ESP.getFlashChipSize()>>20),version);
  line(4,b,true);
  if(Net::online()){
    networkName(g,47+(5-infoScroll)*20,Net::ssid);
    snprintf(b,sizeof b,CT_TEXT(InfoChannel),WiFi.localIP().toString().c_str(),
             int(WiFi.channel()),int(WiFi.RSSI()));line(6,b);
    snprintf(b,sizeof b,CT_TEXT(InfoGateway),WiFi.gatewayIP().toString().c_str());line(7,b);
  }else line(5,wifiStatus());
  snprintf(b,sizeof b,"%.22s   %s",keyboardName(),keyboardStatus());line(8,b);
  unsigned us=keyboardIntervalUs();
  snprintf(b,sizeof b,CT_TEXT(InfoBle),us/1000,us%1000/10,remote?CT_TEXT(Active):CT_TEXT(Idle));
  line(9,b);
  snprintf(b,sizeof b,CT_TEXT(InfoHeap),unsigned(ESP.getFreeHeap()/1024),
           unsigned(ESP.getMinFreeHeap()/1024),unsigned(ESP.getMaxAllocHeap()/1024));line(10,b);
  snprintf(b,sizeof b,CT_TEXT(InfoStack),unsigned(ESP.getFreePsram()/1024),
           unsigned(ESP.getPsramSize()/1024),loopStackSpare(),Remote::stackSpare());line(11,b);
  static const unsigned appKiB=ESP.getSketchSize()/1024;
  char up[20];
  formatUptime(up,sizeof up);
  if(Battery::available()){
    unsigned mv=Battery::voltageMv();
    snprintf(b,sizeof b,CT_TEXT(InfoBattery),appKiB,
             mv/1000,(mv%1000)/10,Battery::percent(),up);
  }else{
    snprintf(b,sizeof b,CT_TEXT(InfoUptime),appKiB,up);
  }
  line(12,b);
  snprintf(b,sizeof b,CT_TEXT(InfoSaved),Profiles::wifi.count,Profiles::ssh.count,
           Profiles::ssh.capacity,T::groups(),Profiles::ready && Profiles::nameReady && !Profiles::damaged && !T::damaged?"":CT_TEXT(NvsError));line(13,b);
}
void draw(U8G2 *g){
  ensureList();
#if CT_RLCD_42C
  visibleMenu.clear();paintedPage=page;
  paintedTree=T::revision;paintedCard=S::generation;
#endif
  char buf[112];
  CT::Display::clear(g);g->setDrawColor(1);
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
  if(confirmation(page))CT::Display::confirmation();
  g->setFont(u8g2_font_8x13B_tf);
  const char *title=page==Home?CT_TEXT(Terminal):page==Info?CT_TEXT(SystemInfo):
    page==Settings?CT_TEXT(Settings):page==MoreSettings?CT_TEXT(More):page==LanguagePage?CT_TEXT(Language):page==PowerSettings?CT_TEXT(Power):
    page==PinUnlock || page==PinSetup || page==PinResetConfirm?CT_TEXT(Security):
    page==Bluetooth || page==Reconnect || page==ForgetBt?CT_TEXT(Bluetooth):
    page>=Wireless && page<=ForgetWifi?CT_TEXT(WiFi):page==Notice?CT_TEXT(Status):
    page==Intro?CT_TEXT(Intro):page==VersionPage?CT_TEXT(VersionTitle):page==SessionConfirm || page==HistoryConfirm || page==RebootConfirm?CT_TEXT(Confirm):page==Help?(manual?manual->name:CT_TEXT(ViHelp)):page==Disconnected?CT_TEXT(Offline):
    page==SdBrowser || page==SdViewer || page==ScriptConfirm || page==SdDeleteConfirm?CT_TEXT(SdCard):
    page==BackupSavePage || page==BackupListPage || page==BackupLoadPage?CT_TEXT(Backup):
    page==RemoteAccessPage || page==RemoteIdentityPage || page==RemoteImportPathPage?CT_TEXT(SshdTitle):
    page==TunnelPage?CT_TEXT(TunnelTitle):
    page==RemoteConfirmPage?CT_TEXT(Confirm):
    page>=KeyInfo && page<=ForgetKey?CT_TEXT(SshKey):"SSH";
  const char *clk=Clock::text();
  int rightX=388-g->getStrWidth(clk);
  g->drawStr(rightX,18,clk);
  const char *bat=Battery::text();
  if(*bat){
    int bw=g->getStrWidth(bat);
    rightX-=bw+8;
    if(Battery::isLow()){
      CT::Display::lowBattery(rightX,bw);
      g->setDrawColor(0);g->drawBox(rightX-2,5,bw+4,16);
      g->setDrawColor(1);g->drawStr(rightX,18,bat);
      g->setDrawColor(0);
    }else g->drawStr(rightX,18,bat);
  }
  if(page==Accounts || page==SdBrowser){
    bool sd=page==SdBrowser;
    snprintf(buf,sizeof buf,"%s  %s",sd?"SD":"CT",shortPath((rightX-30)/8-4));
    CT::Text::draw(g,12,18,buf,rightX-24);
  }else{
#if CT_FEATURE_TUNNEL
  if(page!=PinUnlock && page!=StandbyPage && CT::Tunnel::isRunning()){
    const char *tag=CT::Tunnel::hasActiveClient()?"TUN*":"TUN";
    int tw=g->getStrWidth(tag);
    rightX-=tw+8;
    g->drawStr(rightX,18,tag);
  }else
#endif
#if CT_FEATURE_SSHD
  if(page!=PinUnlock && page!=StandbyPage && CT::Sshd::isRunning()){
    const char *tag=CT::Sshd::hasActiveClient()?"SSH*":"SSHD";
    int tw=g->getStrWidth(tag);
    rightX-=tw+8;
    g->drawStr(rightX,18,tag);
  }
#endif
  const int titleX=rightX-10-CT::Text::width(g,title);
  CT::drawDeviceLabel(g,12,18,titleX-10);
  CT::Text::draw(g,titleX,18,title);
  }
  g->setDrawColor(1);
  const char *help=CT_TEXT(LocalKeys);
  switch(page){
    case Intro:
      g->setFont(u8g2_font_10x20_tf);
      g->drawStr(32,81,"CyberTerm " CT_VERSION);
      label(g,121,CT_TEXT(UsbTtySshAndLocalShell));
      label(g,152,CT_TEXT(IntroMotto));
      label(g,206,CT_TEXT(IntroReference));
      help=CT_TEXT(IntroKeys);
      break;
    case VersionPage:{
      label(g,52,versionHeader && *versionHeader?versionHeader:CT_VERSION,true);
      label(g,82,"Features included (+) or not (-):");
      char rowBuf[48];
      for(size_t r=0;r<CT::Features::rowCount;++r){
        CT::Features::formatRow(r,rowBuf,sizeof rowBuf);
        label(g,108+int(r)*22,rowBuf);
      }
      help=CT_TEXT(IntroKeys);
      break;
    }
    case SessionConfirm:{
      const auto &req=sessionRequest;
      label(g,54,req.deploy?CT_TEXT(DeployDeviceKeyToSshSession):
            req.target<0?CT_TEXT(CloseAllSshSessions):CT_TEXT(CloseSshSession),true);
      int y=90;
      for(int i=0;i<Remote::MaxSessions;i++)if(req.ids[i]){
        auto &t=sshSlots[i].meta;
        snprintf(buf,sizeof buf,"#%d  %.12s %.9s@%.18s",i+1,t.alias,t.user,t.host);
        label(g,y,buf);y+=25;
      }
      label(g,215,req.deploy?CT_TEXT(KeyDeployWarning):CT_TEXT(SavedLoginsWillBeKept));
      help=CT_TEXT(ConfirmKeys);break;
    }
    case HistoryConfirm:
      label(g,54,historyMode==CT::History::Mode::Shell?CT_TEXT(ClearShellHistory):CT_TEXT(ClearViHistory),true);
      label(g,100,historyTarget.serial?CT_TEXT(ClearHistoryScopeCard):CT_TEXT(ClearHistoryScopeRam));
      label(g,140,CT_TEXT(ThisCannotBeUndone));
      help=CT_TEXT(ConfirmKeys);break;
    case RebootConfirm:
      label(g,54,CT_TEXT(RebootDevicePrompt),true);
      label(g,100,CT_TEXT(RebootDeviceDetail));
      help=CT_TEXT(ConfirmKeys);break;
    case Home:
      Grid::draw(g,selected);
      break;
    case Settings:{
      if(editingName){
        field(g,48,CT_TEXT(SettingsDeviceName),cmdField,true);
        label(g,104,CT_TEXT(DeviceNameCharset));
        help=CT_TEXT(NameEditorKeys);break;
      }
      snprintf(buf,sizeof buf,CT_TEXT(SettingsNameValue),CT::Identity::name());
      choice(g,48,buf,option,0);
      choice(g,78,CT_TEXT(SettingsWifi),option,1);
      choice(g,108,CT_TEXT(SettingsBluetooth),option,2);
#if CT_FEATURE_SSHD
      constexpr int count=6;
      choice(g,138,CT_TEXT(SettingsRemoteAccess),option,3);
      snprintf(buf,sizeof buf,CT_TEXT(SettingsInfo),5);
      choice(g,168,buf,option,4);
      snprintf(buf,sizeof buf,CT_TEXT(SettingsMore),6);
      choice(g,198,buf,option,5);
      if(resume==Cable || resume==Shell || resume==LocalShellPage)label(g,228,CT_TEXT(ScrollbackLinesVim));
      if(remote && shortcut && resume==Shell){
        snprintf(buf,sizeof buf,CT_TEXT(SessionShortcuts),onlineCount(),Remote::MaxSessions);
        label(g,252,buf);
        if(saveFailed)hint=CT_TEXT(AccountNotSavedCheckStorage);
      }
#else
      constexpr int count=5;
      snprintf(buf,sizeof buf,CT_TEXT(SettingsInfo),4);
      choice(g,138,buf,option,3);
      snprintf(buf,sizeof buf,CT_TEXT(SettingsMore),5);
      choice(g,168,buf,option,4);
      if(resume==Cable || resume==Shell || resume==LocalShellPage)label(g,198,CT_TEXT(ScrollbackLinesVim));
      if(remote && shortcut && resume==Shell){
        snprintf(buf,sizeof buf,CT_TEXT(SessionShortcuts),onlineCount(),Remote::MaxSessions);
        label(g,232,buf);
        if(saveFailed)hint=CT_TEXT(AccountNotSavedCheckStorage);
      }
#endif
      static char settingsHelp[96];
      snprintf(settingsHelp,sizeof settingsHelp,option==0?CT_TEXT(NameKeys):CT_TEXT(SettingsKeys),count);
      help=settingsHelp;break;
    }
    case MoreSettings:{
      choice(g,56,Sound::isEnabled()?CT_TEXT(SoundOn):CT_TEXT(SoundOff),moreOpt,0);
      if(idleMin)snprintf(buf,sizeof buf,CT_TEXT(PowerTimeout),idleMin,stbStyle?CT_TEXT(Blank):CT_TEXT(Clock));
      else snprintf(buf,sizeof buf,CT_TEXT(PowerOff),stbStyle?CT_TEXT(Blank):CT_TEXT(Clock));
      choice(g,90,buf,moreOpt,1);
      choice(g,124,Profiles::hasPin()?CT_TEXT(SettingsPinEnabled):CT_TEXT(PinLockOff),moreOpt,2);
      choice(g,158,CT_TEXT(SettingsTutor),moreOpt,3);
      choice(g,192,CT_TEXT(SettingsLanguage),moreOpt,4);
      if(remote)choice(g,226,CT_TEXT(SettingsDiagnostics),moreOpt,5);
      help=remote?CT_TEXT(MoreSessionKeys):CT_TEXT(MoreKeys);break;
    }
#if CT_FEATURE_SSHD
    case RemoteAccessPage:{
      auto ss=CT::Sshd::snapshot();
      if(ss.state==CT::Sshd::State::Off)label(g,48,CT_TEXT(RemoteAccessOff),true);
      else if(ss.activeUser){
        snprintf(buf,sizeof buf,CT_TEXT(RemoteAccessActive),ss.bindIp,unsigned(ss.port));
        label(g,48,buf,true);
      }else{
        snprintf(buf,sizeof buf,CT_TEXT(RemoteAccessLan),ss.bindIp,unsigned(ss.port));
        label(g,48,buf,true);
      }
      if(ss.lastError)label(g,74,ss.lastError);
      choice(g,106,ss.state==CT::Sshd::State::Off?CT_TEXT(RemoteStartServer):CT_TEXT(RemoteStopServer),remoteOpt,0);
      choice(g,136,CT_TEXT(RemoteIdentity),remoteOpt,1);
      choice(g,166,CT::RemoteShare::isEnabled()?CT_TEXT(RemoteShareOn):CT_TEXT(RemoteShareOff),remoteOpt,2);
      choice(g,196,CT_TEXT(RemoteStopServer),remoteOpt,3);
#if CT_FEATURE_TUNNEL
      choice(g,226,CT_TEXT(RemoteTunnelMenu),remoteOpt,4);
#endif
      help=CT_TEXT(RemoteAccessKeys);break;
    }
#if CT_FEATURE_TUNNEL
    case TunnelPage:{
      auto ts=CT::Tunnel::snapshot();
      CT::TunnelAuth::Config cfg{};
      bool hasCfg=CT::TunnelAuth::readConfig(cfg);
      if(hasCfg){
        snprintf(buf,sizeof buf,"%s  %s:%u",CT::Tunnel::stateName(ts.state),cfg.host,unsigned(cfg.remotePort));
      }else{
        snprintf(buf,sizeof buf,"%s  (%s)",CT::Tunnel::stateName(ts.state),CT_TEXT(RemoteKeyNotSet));
      }
      label(g,46,buf,true);
      char cfp[56]{};
      snprintf(buf,sizeof buf,"Key: %s",CT::TunnelAuth::clientKeyFingerprint(cfp,sizeof cfp)?cfp:CT_TEXT(RemoteKeyNotSet));
      label(g,72,buf);
      choice(g,104,CT::Tunnel::isRunning()?CT_TEXT(TunnelStopLabel):CT_TEXT(TunnelStartLabel),tunnelOpt,0);
      choice(g,134,CT_TEXT(TunnelGenKeyLabel),tunnelOpt,1);
      choice(g,164,(hasCfg && cfg.keepOnLock)?CT_TEXT(TunnelKeepLockOn):CT_TEXT(TunnelKeepLockOff),tunnelOpt,2);
      choice(g,194,(hasCfg && cfg.autoConnect)?CT_TEXT(TunnelAutoOn):CT_TEXT(TunnelAutoOff),tunnelOpt,3);
      help=CT_TEXT(RemoteAccessKeys);break;
    }
#endif
    case RemoteIdentityPage:{
      char hfp[56]{},ufp[56]{};
      snprintf(buf,sizeof buf,CT_TEXT(RemoteHostKey),
               CT::RemoteAuth::hostKeyFingerprint(hfp,sizeof hfp)?hfp:CT_TEXT(RemoteKeyNotSet));
      label(g,48,buf);
      snprintf(buf,sizeof buf,CT_TEXT(RemoteUserKey),
               CT::RemoteAuth::userKeyFingerprint(ufp,sizeof ufp)?ufp:CT_TEXT(RemoteKeyNotSet));
      label(g,76,buf);
      choice(g,114,CT_TEXT(RemoteGenHostKey),remoteIdOpt,0);
      choice(g,146,CT_TEXT(RemoteImportUserKey),remoteIdOpt,1);
      choice(g,178,CT_TEXT(RemoteRevokeUserKey),remoteIdOpt,2);
      help=CT_TEXT(RemoteAccessKeys);break;
    }
    case RemoteImportPathPage:{
      field(g,60,CT_TEXT(RemoteImportPathLabel),remotePathField,true);
      label(g,132,CT_TEXT(RemoteImportPathHint));
      help=CT_TEXT(RemoteImportPathKeys);break;
    }
    case RemoteConfirmPage:{
      if(remoteConfirm==RemoteConfirmKind::Start){
        snprintf(buf,sizeof buf,CT_TEXT(RemoteConfirmStart),remoteConfirmIp,unsigned(remoteConfirmPort));
        label(g,72,buf,true);
        label(g,108,CT::RemoteShare::isEnabled()?CT_TEXT(RemoteShareOn):CT_TEXT(RemoteShareOff));
      }else if(remoteConfirm==RemoteConfirmKind::Stop){
        label(g,84,CT_TEXT(RemoteConfirmStop),true);
      }else if(remoteConfirm==RemoteConfirmKind::HostKey){
        label(g,84,CT_TEXT(RemoteConfirmHostKey),true);
      }else if(remoteConfirm==RemoteConfirmKind::UserKey){
        label(g,68,CT_TEXT(RemoteConfirmUserKey),true);
        label(g,104,remoteKeyPreview.algo);
        label(g,130,remoteKeyPreview.finger);
      }else if(remoteConfirm==RemoteConfirmKind::Revoke){
        label(g,76,CT_TEXT(RemoteConfirmRevoke),true);
        char ufp[56]{};
        if(CT::RemoteAuth::userKeyFingerprint(ufp,sizeof ufp))label(g,112,ufp);
      }else if(remoteConfirm==RemoteConfirmKind::Share){
        label(g,84,CT_TEXT(RemoteConfirmShare),true);
#if CT_FEATURE_TUNNEL
      }else if(remoteConfirm==RemoteConfirmKind::TunnelStart){
        snprintf(buf,sizeof buf,CT_TEXT(TunnelConfirmStart),remoteConfirmIp,unsigned(remoteConfirmPort));
        label(g,84,buf,true);
      }else if(remoteConfirm==RemoteConfirmKind::TunnelStop){
        label(g,84,tunnelStopDisableAuto?CT_TEXT(TunnelConfirmStopAuto):CT_TEXT(TunnelConfirmStop),true);
      }else if(remoteConfirm==RemoteConfirmKind::TunnelKey){
        label(g,84,CT_TEXT(TunnelConfirmKey),true);
#endif
      }
      help=CT_TEXT(RemoteConfirmKeys);break;
    }
#endif
    case LanguagePage:{
      choice(g,70,"English",languageOpt,0);
      choice(g,104,"简体中文",languageOpt,1);
      help=CT_TEXT(LanguageKeys);break;
    }
    case PowerSettings:{
      label(g,48,CT_TEXT(StandbyPowerSaving));
      if(idleMin)snprintf(buf,sizeof buf,CT_TEXT(IdleMinutes),idleMin);
      else strlcpy(buf,CT_TEXT(IdleDisabled),sizeof buf);
      choice(g,84,buf,powerOpt,0);
      snprintf(buf,sizeof buf,CT_TEXT(StandbyStyle),stbStyle?CT_TEXT(BlankScreen):CT_TEXT(DeskClock));
      choice(g,114,buf,powerOpt,1);
      choice(g,144,CT_TEXT(StandbyNow),powerOpt,2);
      label(g,188,CT_TEXT(StandbyPowerModes));
      label(g,210,CT_TEXT(AnyKeyOrKeyButtonWakes));
      help=CT_TEXT(PowerKeys);break;
    }
    case PinUnlock:{
      label(g,52,CT_TEXT(DeviceLocked),true);
      if(pinLockUntil && int32_t(millis()-pinLockUntil)<0){
        unsigned rem=unsigned(pinLockUntil-millis()+999)/1000;
        snprintf(buf,sizeof buf,CT_TEXT(PinRetrySeconds),rem);
        label(g,108,buf);
      }else{
        field(g,90,CT_TEXT(PinEntry),secret,true,true);
      }
      label(g,188,CT_TEXT(ForgotPin));
      if(!pc)label(g,212,CT_TEXT(PcKeyboardTip));
      help=CT_TEXT(UnlockKeys);break;
    }
    case PinResetConfirm:
      label(g,68,CT_TEXT(EraseAllSavedDataPin),true);
      label(g,108,CT_TEXT(ResetErasesAccounts));
      label(g,130,CT_TEXT(ResetErasesKeys));
      label(g,166,CT_TEXT(PinResetWarning));
      help=CT_TEXT(ResetKeys);break;
    case PinSetup:{
      const char *prompt=pinSetupStep==0?CT_TEXT(EnterCurrentPin):
                         pinSetupStep==1?CT_TEXT(NewPinDigitsEmptyDisable):
                         CT_TEXT(ConfirmNewPin);
      label(g,48,Profiles::hasPin()?CT_TEXT(PinLockIsCurrentlyOn):CT_TEXT(PinLockIsCurrentlyOff));
      field(g,84,prompt,secret,true,true);
      label(g,176,CT_TEXT(AutoLockHint));
      help=CT_TEXT(PinSetupKeys);break;
    }
    case Info:
      information(g);
      help=CT_TEXT(InfoKeys);break;
    case Bluetooth:{
      label(g,58,keyboardName());label(g,90,keyboardStatus(),true);
      unsigned us=keyboardIntervalUs();
      snprintf(buf,sizeof buf,CT_TEXT(ConnectionIntervalMs),us/1000,us%1000/10);
      label(g,124,buf);label(g,154,CT_TEXT(GenericBleHidKeyboardAutoPair));
      if(remote)label(g,190,CT_TEXT(EndSshBeforeChangingTheKeyboard));
      else{
        for(int i=0;i<2;i++)choice(g,186+i*28,CT::I18n::tr(btActions[i]),btOpt,i);
        help=CT_TEXT(SelectionKeys);
      }
      break;
    }
    case Reconnect:
      label(g,90,CT_TEXT(ReconnectKeyboardAndKeepPairing));
      label(g,128,CT_TEXT(InputStopsUntilTheKeyboardReconnects));
      help=CT_TEXT(ReconnectKeys);break;
    case ForgetBt:
      label(g,90,CT_TEXT(ForgetKeyboardPrompt));
      label(g,128,CT_TEXT(KeyboardPairingMode));
      help=CT_TEXT(ForgetKeys);break;
    case Wireless:
      label(g,54,wifiStatus(),true);
      if(Net::online()){
        networkName(g,82,Net::ssid);
        snprintf(buf,sizeof buf,"IP %s   %d dBm",WiFi.localIP().toString().c_str(),int(WiFi.RSSI()));
        label(g,105,buf);
      }
      if(remote)label(g,157,CT_TEXT(EndSshToChangeWiFi));
      else{
        for(int i=0;i<4;i++)choice(g,136+i*25,CT::I18n::tr(wifiActions[i]),wifiOpt,i);
        help=CT_TEXT(SelectionKeys);
      }
      break;
    case SavedWifi:
      label(g,50,Profiles::wifi.count?CT_TEXT(SavedNetworks):CT_TEXT(NoSavedNetworks));
      for(int i=0;i<Profiles::wifi.count;i++){
        Profiles::Wifi w{};
        if(!Profiles::wifi.read(i,w))continue;
        int y=80+i*27;
        choice(g,y,"",row,i);
        if(i==row)g->setDrawColor(0);
        networkName(g,y,w.name);g->setDrawColor(1);
      }
      help=CT_TEXT(SavedWifiKeys);break;
    case ForgetWifi:{
      Profiles::Wifi w{};
      if(Profiles::wifi.read(row,w))networkName(g,75,w.name);
      snprintf(buf,sizeof buf,CT_TEXT(ForgetWiFiNetwork),row+1);
      label(g,125,buf);
      if(Net::online() && !strcmp(w.name,Net::ssid))label(g,157,CT_TEXT(ThisWillDisconnectWiFi));
      help=CT_TEXT(ForgetKeys);break;
    }
    case Scan:label(g,90,CT_TEXT(ScanningGhzNetworks));break;
    case Networks:{
      label(g,48,CT_TEXT(WiFiNetworksDbm));
      int first=focus/8*8;
      for(int i=first;i<=nets+1 && i<first+8;i++){
        int y=73+(i-first)*22;
        if(i>=nets){choice(g,y,i==nets?CT_TEXT(EnterHiddenSsid):CT_TEXT(ScanAgain),focus,i);continue;}
        choice(g,y,"",focus,i);
        if(i==focus)g->setDrawColor(0);
        g->setClipWindow(14,y-15,290,y+6);
        networkName(g,y,WiFi.SSID(i).c_str());g->setMaxClipWindow();
        snprintf(buf,sizeof buf,"%s %4d",WiFi.encryptionType(i)==WIFI_AUTH_OPEN?CT_TEXT(WifiOpen):CT_TEXT(WifiSecured),int(WiFi.RSSI(i)));
        g->setFont(u8g2_font_8x13_tf);CT::Text::draw(g,305,y,buf,82);g->setDrawColor(1);
      }
      help=CT_TEXT(SelectionKeys);break;
    }
    case Manual:
      field(g,80,CT_TEXT(HiddenSsidWpaWpaPersonal),secret,true);
      help=CT_TEXT(HiddenWifiKeys);break;
    case WifiPass:
      networkName(g,65,ssid);
      if(protectedAP)field(g,111,CT_TEXT(WiFiPassword),secret,true,true);
      else label(g,111,CT_TEXT(OpenNetworkJoinWithoutEncryption));
      label(g,185,CT_TEXT(SavedLocallyAfterASuccessfulJoin));
      help=CT_TEXT(JoinWifiKeys);break;
    case Joining:
      label(g,75,CT_TEXT(JoiningNetwork));networkName(g,113,ssid);break;
    case Network:
      label(g,64,CT_TEXT(Connected));networkName(g,101,Net::ssid);
      snprintf(buf,sizeof buf,"IP    %s",WiFi.localIP().toString().c_str());label(g,144,buf);
      label(g,180,Net::saved?CT_TEXT(SavedForAutomaticConnection):CT_TEXT(NotSavedCheckWiFiSlots));
      help=CT_TEXT(ConnectedKeys);break;
    case GroupName:
      field(g,78,CT_TEXT(FolderName),alias,true);
      help=CT_TEXT(RenameKeys);break;
    case Sessions:
      label(g,48,CT_TEXT(BufferColumns));
      for(int i=0;i<sessionCount;i++){
        auto ref=sessionIds[i];
        const char *name=ref.id<=4?"SSH":ref.id==5?"Desktop":ref.id==6?"Shell":ref.id==7?"Settings":"TTY";
        char marker=ref==window.front()?'%':ref==window.alternate()?'#':' ';
        const char *state=!window.matches(ref,B::Phase::Ready)?"closed":
                          accessPolicy().check(ref.id)!=Status::Ok?"busy":"";
        if(ref.id<=4)snprintf(buf,sizeof buf,"%c B%d SSH   SID %d  %s",marker,ref.id,ref.id,state);
        else snprintf(buf,sizeof buf,"%c B%d %-10s %s",marker,ref.id,name,state);
        choice(g,76+26*i,buf,sessionRow,i);
      }
      help=CT_TEXT(SessionKeys);break;
    case Accounts:case SdBrowser:{
      bool sd=page==SdBrowser;
      int offset=sd && *sdDir;
      int total=sd?int(sdCount)+offset:ctCount;
      int cursor=sd?sdRow+offset:row;
      int first=cursor>=9?cursor-8:0;
      if(!total)label(g,88,sd?CT_TEXT(EmptyDirectory):CT_TEXT(AccountsEmpty));
      for(int i=first;i<total && i<first+9;i++){
        const char *name="";
        bool folder=false;
        char login[152];
        if(sd){
          if(i<offset){name="..";folder=true;}
          else{const auto &e=sdEntries[i-offset];name=e.name;folder=e.isDir;}
        }else{
          int id=ctIds[i];folder=T::group(id) || id==T::Up;
          name=id==T::Up?"..":T::name(id);
          if(!folder && !*name){
            Profiles::Login t{};
            if(!Profiles::ssh.read(T::accountIndex(id),t))continue;
            snprintf(login,sizeof login,"%s@%s:%u",t.user,t.host,t.port);name=login;
          }
        }
        const char *end=name;
        int cells=0;
        while(*end && cells<42)cells+=CT::Text::next(end)>=128?2:1;
        snprintf(buf,sizeof buf,"%.*s%s%s",int(end-name),name,*end?"...":"",folder?"/":"");
        choice(g,47+(i-first)*21,buf,sd?sdRow:row,i-offset);
      }
      if(!sd && T::damaged)help=CT_TEXT(TreeDamaged);
      else help=sd && sdTruncated?CT_TEXT(SdTruncated):CT_TEXT(FolderKeys);
      break;
    }
    case Forget:{
      label(g,46,T::group(deleteId)?CT_TEXT(DeleteGroup):CT_TEXT(DeleteLeaf),true);
      char full[T::Path+13];
      snprintf(full,sizeof full,"/connections%s",deletePath);
      CT::Text::wrapped(g,16,72,full,368,4);
      Profiles::Login record{};
      if(!T::group(deleteId) && deleteRevision==T::revision && Profiles::ssh.read(T::accountIndex(deleteId),record)){
        CT::Text::wrapped(g,16,155,record.user,368,2);
        CT::Text::wrapped(g,16,194,record.host,368,3);
        snprintf(buf,sizeof buf,"Port %u",record.port);label(g,256,buf);
      }
      help=CT_TEXT(DeleteKeys);break;
    }
    case Details:{
      Profiles::Login t{};
      if(!Profiles::ssh.read(row,t))break;
      if(page==Forget)snprintf(buf,sizeof buf,CT_TEXT(DeleteSavedLogin),row+1);
      else snprintf(buf,sizeof buf,CT_TEXT(SavedLogin),row+1);
      label(g,45,buf,true);
      int y=68;
      if(t.alias[0]){snprintf(buf,sizeof buf,CT_TEXT(Alias),t.alias);label(g,y,buf);y+=20;}
      for(unsigned i=0;i<strlen(t.host);i+=44){
        snprintf(buf,sizeof buf,"%.44s",t.host+i);label(g,y,buf);y+=16;
      }
      snprintf(buf,sizeof buf,t.usesKey()?CT_TEXT(KeyAuthPort):CT_TEXT(PortPassword),t.port);
      label(g,y+6,buf);
      snprintf(buf,sizeof buf,CT_TEXT(User),t.user);label(g,y+26,buf);
      label(g,192,CT_TEXT(HostKeySha));label(g,212,t.finger+7);
      help=page==Forget?CT_TEXT(DeleteKeys):CT_TEXT(AccountDetailKeys);
      break;
    }
    case KeyInfo:{
      if(!keyLoaded){
        label(g,70,CT_TEXT(NoDeviceSshKeyYet),true);
        label(g,106,CT_TEXT(GenerateKeyPrompt));
        label(g,132,CT_TEXT(PrivateKeyStorage));
        label(g,176,CT_TEXT(GenerateEdKey),true);
        help=CT_TEXT(GenerateKeyKeys);break;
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
      g->setFont(u8g2_font_8x13B_tf);CT::Text::draw(g,rx,58,CT_TEXT(Ed25519Key),388-rx);
      g->setFont(u8g2_font_6x10_tf);
      CT::Text::draw(g,rx,78,CT_TEXT(ScanQrToCopyPubkey),388-rx);
      CT::Text::draw(g,rx,96,CT_TEXT(KeyDestination),388-rx);
      CT::Text::draw(g,rx,113,CT_TEXT(FingerprintSha256),388-rx);
      snprintf(buf,sizeof buf,"%.22s",keyFinger+7);g->drawStr(rx,128,buf);
      g->drawStr(rx,142,keyFinger+29);
      g->setFont(u8g2_font_8x13_tf);
      CT::Text::draw(g,rx,178,CT_TEXT(EnterRegenerate),388-rx);
      CT::Text::draw(g,rx,202,CT_TEXT(DdDeleteKey),388-rx);
      help=CT_TEXT(KeyManagementKeys);break;
    }
    case RegenKey:
      label(g,86,CT_TEXT(ReplaceKeyPrompt),true);
      label(g,124,CT_TEXT(ReplaceKeyServers));
      label(g,146,CT_TEXT(ReplaceKeyUpdate));
      help=CT_TEXT(ReplaceKeys);break;
    case ForgetKey:
      label(g,86,CT_TEXT(DeleteKeyPrompt),true);
      label(g,124,CT_TEXT(DeleteKeyWarning));
      label(g,146,CT_TEXT(DeleteKeyRecovery));
      help=CT_TEXT(DeleteKeyKeys);break;
    case Address:{
      field(g,40,CT_TEXT(AliasOptional),alias,focus==0);
      // Row 2: Server/IP (left) + Port (right)
      char hLine[45],pLine[45];
      unsigned hCol=host.window(hLine,false,32),pCol=port.window(pLine,false,9);
      g->setFont(u8g2_font_8x13_tf);
      CT::Text::draw(g,16,88,CT_TEXT(ServerIp),388-16);
      g->drawFrame(12,93,276,24);if(focus==1)g->drawFrame(13,94,274,22);
      g->drawStr(20,109,hLine);if(focus==1)g->drawBox(20+8*hCol,111,8,2);
      CT::Text::draw(g,300,88,CT_TEXT(Port),388-300);
      g->drawFrame(296,93,92,24);if(focus==2)g->drawFrame(297,94,90,22);
      g->drawStr(304,109,pLine);if(focus==2)g->drawBox(304+8*pCol,111,8,2);
      field(g,136,CT_TEXT(Username),user,focus==3);
      label(g,196,useKeyAuth?CT_TEXT(AuthChoiceKey):
            CT_TEXT(AuthChoicePassword),focus==4);
      help=CT_TEXT(LoginFormKeys);break;
    }
    case Connecting:label(g,88,CT_TEXT(ConnectingToSshServer));break;
    case Verify:{
      if(pendingSlot<0)break;
      const auto &s=sshSlots[pendingSlot].sess;
      label(g,52,CT_TEXT(VerifyHostKey));
      snprintf(buf,sizeof buf,"%.37s:%u",s.pending.host,s.pending.port);
      label(g,87,buf);
      label(g,121,"SHA256");
      label(g,146,(pendingSlot>=0 && sshSlots[pendingSlot].sess.remoteId>=0)?
                  Remote::fingerprint(sshSlots[pendingSlot].sess.remoteId)+7:"",true);
      label(g,188,CT_TEXT(CompareFingerprint));
      label(g,214,s.temporary()?CT_TEXT(TemporarySsh):CT_TEXT(SavedWithASuccessfulLogin));
      help=CT_TEXT(HostTrustKeys);break;}
    case Password:{
      if(pendingSlot<0)break;
      const auto &s=sshSlots[pendingSlot].sess;
      snprintf(buf,sizeof buf,"%.18s @ %.18s:%u",s.pending.user,s.pending.host,s.pending.port);
      label(g,65,buf);
      field(g,110,CT_TEXT(SshPassword),secret,true,true);
      label(g,191,s.temporary()?CT_TEXT(TemporarySsh):canSave?CT_TEXT(PasswordSavedWarning):
            CT_TEXT(StorageUnavailableTemporaryLogin),!canSave);
      help=CT_TEXT(SignInKeys);break;}
    case Login:label(g,88,CT_TEXT(StartingRemoteShell));break;
    case Leave:{
      lastStats=millis();
      unsigned interval=keyboardIntervalUs();
      label(g,46,CT::I18n::tr(diagActions[diagOpt]),true);
      snprintf(buf,sizeof buf,"%s  %d dBm  BLE %u.%02u ms",
               fastWifi?CT_TEXT(LowLatency):CT_TEXT(PowerSave),int(WiFi.RSSI()),
               interval/1000,(interval%1000)/10);
      label(g,69,buf,true);
      if(measured){
        snprintf(buf,sizeof buf,CT_TEXT(DiagQueue),queueMs,replyMs);
        label(g,93,buf);
        snprintf(buf,sizeof buf,CT_TEXT(DiagWrite),dispatchMs,writeMs);
        label(g,112,buf);
        snprintf(buf,sizeof buf,CT_TEXT(DiagWait),waitMs,deliverMs);
        label(g,131,buf);
        snprintf(buf,sizeof buf,CT_TEXT(DiagDisplay),paintMs);
        label(g,150,buf);
      }else label(g,103,CT_TEXT(DiagInstructions));
      snprintf(buf,sizeof buf,CT_TEXT(DiagPty),
               fgSlot>=0?Remote::ptyMs(sshSlots[fgSlot].sess.remoteId):0u,shareRadio?CT_TEXT(Shared):CT_TEXT(Fast));
      label(g,169,buf);
      snprintf(buf,sizeof buf,CT_TEXT(FreeHeapKibPsramKib),
               unsigned(ESP.getFreeHeap()/1024),unsigned(ESP.getFreePsram()/1024));
      label(g,193,buf);
      snprintf(buf,sizeof buf,CT_TEXT(HeapKibLowLargest),unsigned(ESP.getMinFreeHeap()/1024),
               unsigned(ESP.getMaxAllocHeap()/1024));
      label(g,213,buf);
      snprintf(buf,sizeof buf,CT_TEXT(SshStackMinimumFreeB),Remote::stackSpare());
      label(g,232,buf);
      help=CT_TEXT(DiagKeys);break;}
    case Closing:label(g,88,CT_TEXT(ClosingConnection));break;
    case Disconnected:
      label(g,58,CT_TEXT(SshConnectionLost),true);
      snprintf(buf,sizeof buf,"%.18s @ %.20s:%u",user.text,host.text,parsePort(port.text));
      label(g,96,buf);
      label(g,128,message);
      label(g,176,CT_TEXT(ReconnectVerifyKey));
      label(g,202,CT_TEXT(ReturnAccounts));
      help=CT_TEXT(ReconnectAccountKeys);break;
    case Help:{
      for(int i=0;i<helpVisible && helpScroll+i<helpCount();i++){
        int n=helpScroll+i;
        const char *ln=helpLine(n);
        bool heading=manual?(n==0 || n==2 || n==4):(n<normalCount || n>=normalCount+builtViCommandCount()+optionCount);
        label(g,46+i*22,ln,helpMatch>=0?n==helpMatch:(heading && *ln!=' '));
      }
      help=manual?CT_TEXT(ManKeys):CT_TEXT(HelpKeys);break;
    }
    case Notice:
      g->setFont(u8g2_font_8x13_tf);
      CT::Text::wrapped(g,16,103,message,368,6);
      help=CT_TEXT(BackKeys);break;
    case SdViewer:{
      char hdr[52];
      unsigned pct=viewFileSize?unsigned((uint64_t(viewOffset)*100)/viewFileSize):100;
      size_t pl=strlen(viewPath);
      if(pl>31){
        snprintf(hdr,sizeof hdr,"/...%s %3u%%",CT::Text::boundary(viewPath+pl-31),pct);
      }else{
        snprintf(hdr,sizeof hdr,"/mnt/sd/%s %3u%%",viewPath,pct);
      }
      label(g,44,hdr,true);
      if(!viewFileSize){
        label(g,84,CT_TEXT(EmptyFile));
      }else{
        size_t cur=viewOffset;
        for(int i=0;i<ViewRows && cur<viewFileSize;++i){
          char line[ViewCols+1]{};
          bool ok=true;
          size_t next=viewLineStep(cur,line,sizeof line,ok);
          if(!ok){
            label(g,66+i*18,CT_TEXT(SdReadError));
            break;
          }
          label(g,66+i*18,line);
          if(next<=cur)break;
          cur=next;
        }
      }
      help=CT_TEXT(ViewerKeys);break;
    }
    case SdDeleteConfirm:{
      label(g,52,sdDeleteIsDir?CT_TEXT(DeleteEmptyFolder):CT_TEXT(DeleteFileFromSdCard),true);
      g->setFont(u8g2_font_8x13_tf);
      char full[V::Capacity];
      snprintf(full,sizeof full,"/mnt/sd/%s",sdDeletePath);
      CT::Text::wrapped(g,16,88,full,352,5);
      label(g,214,sdDeleteIsDir?CT_TEXT(OnlyEmptyDirectoriesCanBeDeleted):CT_TEXT(ThisCannotBeUndone));
      help=CT_TEXT(DeleteKeyKeys);break;
    }
    case BackupSavePage:{
      snprintf(buf,sizeof buf,CT_TEXT(EncryptedBackup),version);
      label(g,48,buf,true);
      size_t pl=strlen(backupPath);
      if(pl>34)snprintf(buf,sizeof buf,"/...%s",CT::Text::boundary(backupPath+pl-31));
      else snprintf(buf,sizeof buf,"/mnt/sd/%s",backupPath);
      label(g,76,buf);
      field(g,106,backupStep==0?CT_TEXT(SetPassphraseMinChars):CT_TEXT(ConfirmPassphrase),secret,true,true);
      snprintf(buf,sizeof buf,CT_TEXT(WiFiSshKeyPin),
               Profiles::wifi.count,Profiles::ssh.count,
               Profiles::hasKey()?CT_TEXT(Yes):CT_TEXT(No),Profiles::hasPin()?CT_TEXT(Yes):CT_TEXT(No));
      label(g,188,buf);
      label(g,212,CT_TEXT(BackupEncryption));
      help=CT_TEXT(PinSetupKeys);break;
    }
    case BackupListPage:{
      snprintf(buf,sizeof buf,CT_TEXT(BackupCount),unsigned(backupCount));
      label(g,46,buf);
      constexpr int vis=8;
      int first=0;
      if(backupRow>=vis)first=backupRow-vis+1;
      if(first+vis>int(backupCount))first=int(backupCount)>vis?int(backupCount)-vis:0;
      for(int vi=0;vi<vis && first+vi<int(backupCount);++vi){
        int idx=first+vi;
        int y=70+vi*22;
        const auto &e=sdEntries[idx];
        snprintf(buf,sizeof buf,"%-36.*s %4uB",CT::Text::prefixBytes(e.name,36),e.name,unsigned(e.size));
        choice(g,y,buf,backupRow,idx);
      }
      help=CT_TEXT(BackupListKeys);break;
    }
    case BackupLoadPage:{
      snprintf(buf,sizeof buf,CT_TEXT(RestoreBackupFromFw),backupMeta.fwVersion[0]?backupMeta.fwVersion:"?");
      label(g,46,buf,true);
      size_t pl=strlen(backupPath);
      if(pl>34)snprintf(buf,sizeof buf,"/...%s",CT::Text::boundary(backupPath+pl-31));
      else snprintf(buf,sizeof buf,"/mnt/sd/%s",backupPath);
      label(g,74,buf);
      snprintf(buf,sizeof buf,CT_TEXT(WiFiSshKeyPinFmt),
               unsigned(backupMeta.wifiCount),unsigned(backupMeta.sshCount),
               backupMeta.hasKey?CT_TEXT(Yes):CT_TEXT(No),backupMeta.hasPin?CT_TEXT(Yes):CT_TEXT(No),
               unsigned(backupMeta.formatVer));
      label(g,98,buf);
      field(g,124,CT_TEXT(EnterBackupPassphrase),secret,true,true);
      label(g,204,CT_TEXT(OverwritesCurrentDeviceNvsSettings));
      help=CT_TEXT(RestoreKeys);break;
    }
    case ScriptConfirm:{
      label(g,46,CT_TEXT(ConfirmScriptExecution),true);
      size_t pl=strlen(scriptPlan.path);
      if(pl>38)snprintf(buf,sizeof buf,CT_TEXT(ScriptFileTail),CT::Text::boundary(scriptPlan.path+pl-35));
      else snprintf(buf,sizeof buf,CT_TEXT(ScriptFile),scriptPlan.path);
      label(g,74,buf);
      int y=98;
      if(scriptPlan.hasSound){
        snprintf(buf,sizeof buf,CT_TEXT(SoundSessionOnly),scriptPlan.soundOn?CT_TEXT(On):CT_TEXT(Off));
        label(g,y,buf);y+=22;
      }
      if(scriptPlan.hasLanguage){
        snprintf(buf,sizeof buf,CT_TEXT(LanguageSessionOnly),CT::I18n::locale(scriptPlan.lang));
        label(g,y,buf);y+=22;
      }
      if(scriptPlan.idle>=0){
        if(scriptPlan.idle)snprintf(buf,sizeof buf,CT_TEXT(IdlePreview),int(scriptPlan.idle));
        label(g,y,scriptPlan.idle?buf:CT_TEXT(IdleOffPreview));y+=22;
      }
      if(scriptPlan.standby>=0){
        snprintf(buf,sizeof buf,CT_TEXT(StylePreview),scriptPlan.standby?CT_TEXT(Blank):CT_TEXT(Clock));
        label(g,y,buf);y+=22;
      }
      if(scriptPlan.hasSsh){
        snprintf(buf,sizeof buf,CT_TEXT(SshAlias),scriptPlan.target.alias);
        label(g,y,buf);y+=22;
        snprintf(buf,sizeof buf,"%.16s@%.20s:%u",scriptPlan.target.user,scriptPlan.target.host,scriptPlan.target.port);
        label(g,y,buf);y+=22;
        label(g,y,scriptPlan.target.usesKey()?CT_TEXT(AuthSshKeyEd):CT_TEXT(AuthSavedPassword));
      }
      help=CT_TEXT(RunScriptKeys);break;
    }
    default:break;
  }
  if(*hint && !cmdMode && !searching){
    if(page==Home){
      g->setDrawColor(0);g->drawBox(0,258,400,30);g->setDrawColor(1);
      CT::Display::accent(0,258,400,30,false);
    }
    if(CT::Text::width(g,hint)>368 && !confirmation(page)){
      g->setDrawColor(0);g->drawBox(0,142,400,112);g->setDrawColor(1);
      CT::Text::wrapped(g,14,158,hint,368,5);
    }else label(g,page==Home?277:248,hint);
  }
  if(cmdMode && candidates){
    g->setDrawColor(0);g->drawBox(0,26,400,230);g->setDrawColor(1);
    for(unsigned i=0;i<candidates->count && i<CT::Completion::Limit;++i)
      label(g,44+20*i,candidates->list[i]);
    if(candidates->incomplete || candidates->count>CT::Completion::Limit)label(g,244,"...");
  }
  if(cmdMode || searching){
    char cline[45];
    unsigned col=0;
    if(searching)col=searchField.window(cline,false);
    else{
      CommandField maskedCmd=cmdField;
      maskSensitiveLine(cmdField.text,maskedCmd.text,sizeof maskedCmd.text,false);
      col=maskedCmd.window(cline,false);
    }
    g->drawBox(0,256,400,32);g->setDrawColor(0);
    g->setFont(u8g2_font_8x13B_tf);
    g->drawStr(10,277,searching?(reverseDraft?"?":"/"):":");
    g->setFont(u8g2_font_8x13_tf);
    CT::Text::small(g,18,277,cline,368);
    g->drawBox(18+8*col,279,8,2);
    g->setDrawColor(1);
  }else if(page!=Home){
    if(prefix.count){snprintf(buf,sizeof buf,"%u",prefix.count);help=buf;}
    else if(prefix.pending)help=prefix.pending=='d'?CT_TEXT(DeletePending):CT_TEXT(FirstPending);
    g->drawHLine(10,256,380);label(g,277,help);
  }
  g->drawBox(0,288,400,12);g->setDrawColor(0);
  g->setFont(u8g2_font_6x10_tf);CT::Text::small(g,6,298,inputStatus(),268);CT::Text::small(g,284,298,wifiStatus(),112);g->setDrawColor(1);
  g->sendBuffer();
}
}
