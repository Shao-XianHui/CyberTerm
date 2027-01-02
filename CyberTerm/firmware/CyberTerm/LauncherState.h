#pragma once
// State shared by the UI implementation and the desktop integration fixtures.
// Command handlers do not depend on this header.
#include "src/command/Engine.h"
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
#include "Version.h"
#include "src/services/Storage.h"
#include "src/services/Script.h"
#include "src/services/PcFeedback.h"
#include "src/services/Session.h"
#include "src/services/Backup.h"
#include "src/services/History.h"

#include "Networks.h"
namespace Launcher {
inline constexpr char version[]=CT_VERSION;
enum Page { Splash, Home, Cable, Settings, Info, Bluetooth, Reconnect, ForgetBt,
            Wireless, Scan, Networks, Manual, WifiPass, Joining, Network,
            SavedWifi, ForgetWifi, Accounts, Details, Forget, KeyInfo, RegenKey, ForgetKey, Address,
            Connecting, Verify, Password, Login, Shell, Leave, Closing, Disconnected, Help, Notice,
            PowerSettings, PinUnlock, PinSetup, PinResetConfirm, StandbyPage, TutorPage,
            SdBrowser, SdViewer, ScriptConfirm, SdDeleteConfirm, LocalShellPage, MoreSettings,
            BackupSavePage, BackupListPage, BackupLoadPage, Intro, VersionPage, SessionConfirm, HistoryConfirm, RebootConfirm, LanguagePage, Sessions, GroupName,
            RemoteAccessPage, RemoteIdentityPage, RemoteConfirmPage, TunnelPage, RemoteImportPathPage };
inline Page page=Splash,resume=Home,afterNotice=Home,helpReturn=Home,versionReturn=Home;
inline const char *versionHeader="";
inline Page unlockTarget=Home,standbyReturn=Home;
inline bool splashShown,useSaved,useKeyAuth,redraw=true,keyChanged,protectedAP,saveFailed,canSave,clockChanged;
inline bool pc,keyLoaded,batteryChanged,scrollBarDirty,userStopped,wasOnline;
inline bool cmdMode,scrollSearching,searching;
inline char keyPub[128],keyFinger[56];
inline QrCode::Matrix *keyQr;
inline char keyCmd[320];
inline size_t keyCmdOff,keyCmdLen;
using CommandField=InputField<CT::CommandLimit+1>;
inline CommandField cmdField;
inline Field searchField,alias;
inline int ctDir;
inline int cmdHistPos=-1,helpScroll;
inline Terminal *localTerm;
inline uint8_t idleMin=5,stbStyle=0;
inline uint32_t lastActivity=0,pinLockUntil=0;
inline int pinFails=0,pinSetupStep=0,powerOpt=0,moreOpt=0;
inline char pinDraft[8]{};
inline bool standbySlow=false;
inline uint32_t lastStats,since;
inline int selected,focus,nets,option,row;
inline const char *message="",*hint="";
inline Field host,port,user,secret;
inline char ssid[33];

inline Terminal *remote;
struct SshSlot {
  CT::Session sess;
  Terminal *term=nullptr;
  Profiles::Login meta{};
  bool userStopped=false;
  bool disconnected=false;
  const char *disconnectMsg="";
};
inline SshSlot sshSlots[Remote::MaxSessions]{};
inline int fgSlot=-1,prevSlot=-1,pendingSlot=-1;
inline VTermAllocatorFunctions *allocator;
// Durations only. No key codes, credentials or terminal output are retained.
inline uint32_t lastPress,waitingSince,receivedAt;
inline unsigned queueMs,replyMs,paintMs;
inline unsigned dispatchMs,writeMs,waitMs,deliverMs;
inline bool shareRadio;
inline bool waiting,paintPending,measured,fastWifi;

// V1.5 SD browser, chunked viewer, script confirmation, and PC feedback state.
inline char sdDir[CT::Storage::MaxPath]{};
inline CT::Storage::Entry sdEntries[CT::Storage::MaxEntries]{};
inline size_t sdCount=0;
inline bool sdTruncated=false;
inline int sdRow=0; // -1 denotes ../ below root
inline Page sdReturn=Home,scriptReturn=Home;
inline char viewPath[CT::Storage::MaxPath]{};
inline bool viewFromBrowser=false;
inline size_t viewFileSize=0,viewOffset=0,viewChunkStart=0,viewChunkLen=0;
inline char viewChunk[4096]{};
inline CT::Script::Plan scriptPlan{};
inline uint32_t scriptSshOp=0;
inline char scriptAppliedNote[48]{};
inline CT::PcFeedback pcFeedback;

// V1.6 Local Shell (REPL), SD delete confirmation, and SdViewer search state.
inline Terminal *shellTerm=nullptr;
inline Page shellReturn=Home;
inline bool shellActive=false,shellStarted=false;
inline CommandField shellField;
inline int shellHistPos=-1;
inline uint8_t shellVisRows=1,shellCursorRow=0;
struct ShellPager {
  const CT::CommandSpec *spec=nullptr;
  void *lessDoc=nullptr;
  int total=0,top=0,match=-1;
  bool searching=false;
  char query[33]{};
  InputField<33> input;
  static constexpr int PageRows=Terminal::rows-1;
  bool active()const{return spec!=nullptr || lessDoc!=nullptr;}
  void reset(){spec=nullptr;lessDoc=nullptr;total=top=0;match=-1;searching=false;query[0]=0;input.clear();}
};
struct ShellPasswd {
  enum class Step : uint8_t { Idle, VerifyOld, EnterNew, ConfirmNew };
  Step step=Step::Idle;
  InputField<8> input;
  char draft[8]{};
  bool active()const{return step!=Step::Idle;}
  void clear(){
    step=Step::Idle;
    input.clear();
    Profiles::wipe(draft,sizeof draft);
  }
};
inline ShellPager shellPager;
inline ShellPasswd shellPasswd;
inline char sdDeletePath[CT::Storage::MaxPath]{};
inline bool sdDeleteIsDir=false;
inline Page sdDeleteReturn=SdBrowser;
inline size_t viewSearchPos=0;

// V1.9.1 Encrypted versioned backup/restore state.
inline char backupPath[CT::Storage::MaxPath]{};
inline char backupPassDraft[65]{};
inline int backupStep=0,backupRow=0;
inline Page backupReturn=Home;
inline bool backupFromList=false;
inline CT::Backup::Summary backupMeta{};
inline size_t backupCount=0;

// V3.1/V3.2 Remote Access & Tunnel UI state.
inline int remoteOpt=0,remoteIdOpt=0,tunnelOpt=0;
inline Page remoteReturn=MoreSettings;
enum class RemoteConfirmKind : uint8_t {
  None, Start, Stop, HostKey, UserKey, Revoke, Share,
  TunnelStart, TunnelStop, TunnelKey
};
inline RemoteConfirmKind remoteConfirm=RemoteConfirmKind::None;
inline char remoteConfirmIp[20]{};
inline uint16_t remoteConfirmPort=22;
inline bool tunnelStopDisableAuto=false;
inline InputField<CT::Storage::MaxPath> remotePathField;
inline char usbDir[CT::Storage::MaxPath]{};

void online();
CT::Result execCommand(const char *raw);
CT::Result execShellLine(const char *raw);
CT::Result operationResult(uint32_t id);
}
