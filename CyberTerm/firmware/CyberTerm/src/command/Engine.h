#pragma once
#include "../services/I18n.h"
#include <stddef.h>
#include <stdint.h>

namespace CT {
enum class Status : uint8_t {
  Ok, Invalid, Unknown, Busy, Denied, Pending, Confirm, Failed, Unsaved, Timeout, Cancelled
};
struct Result {
  Status status=Status::Ok;
  const char *message=nullptr;  // Static text only. Never retain input buffers.
  uint32_t operation=0;
  int32_t value=0;
  const char *unit=nullptr;
  bool ok() const {return status==Status::Ok;}
};
constexpr size_t CommandLimit=400;
const char *buildVersion();
enum class Origin : uint8_t { Vi, Menu, Script, Shell, Remote };
enum class Action : uint8_t {
  Help, Intro, Quit, Home, Tty, LocalShell, Accounts, Info, Uname, Version, DeviceKey,
  SshKeygen, SshCopyId, Ping, Scp, Sshd, Tunnel,
  Scroll, Tutorial, Sleep, Lock, Pin,
  Reconnect, ForgetBt, Bluetooth, Wireless, SavedWifi, Scan, WifiOff, WifiOn,
  EditAccount, Login, DeleteAccount, AccountsChanged,
  CtBrowse, List, ListLong, ChangeDir, Pwd, Remove, SdBrowse, SdView, SdSource, Mkdir, Touch, SdRemove, Move,
  Cat, Copy, Ed,
  SshPs, SshFg, SshBg, SshKill, SshBuf, SshNext, SshPrev, SshAlt,
  BackupSave, BackupLoad, Hostname, History, Reboot, Man,
  ShellExit, ShellClear, Passwd,
  Tree, Less, Head, Tail, Df, Free, Uptime, Date, Sha256Sum, Ip
};
namespace Options { struct Change; }
struct Context {
  bool locked, session, pc, keyboard;
  Result (*perform)(Action,const char*);
  Result (*option)(const Options::Change&,Origin)=nullptr;
  bool pcProtocol=false; // Output contract only. Input restrictions still use pc.
};
struct Request {
  const char *name;
  const char *args="";
  Origin source=Origin::Menu;
};
using Handler=Result (*)(const Request&,const Context&);
enum Policy : uint8_t {
  Normal=0, OfflineOnly=1, NoArgs=2, ScriptAllowed=4, NotBuilt=8,
  ViEntry=16, ShellEntry=32, LegacyBlocked=64, Redirectable=128, BothEntries=ViEntry|ShellEntry
};
// Resolve usage when displayed, including after a live language switch.
struct CommandUsage {
  I18n::TextId id;
  const char *literal;
  constexpr CommandUsage(I18n::TextId key):id(key),literal(nullptr){}
  constexpr CommandUsage(const char *s):id(I18n::TextId::Count),literal(s){}
  operator const char *() const{return literal?literal:I18n::tr(id);}
};
struct CommandSpec {
  const char *name;
  const char *aliases;  // space separated
  CommandUsage usage;
  uint8_t policy;
  Handler execute;
  // Flash strings: example, English, Chinese. Usage and policy stay authoritative.
  const char *manual=nullptr;
};
enum class Local : uint8_t;
struct Registry {
  const CommandSpec *entries;
  size_t count;
  const CommandSpec *find(const char *name) const;
  const CommandSpec *find(const char *name,Origin source) const;
  Result resolve(const Request &request,const CommandSpec *&spec) const;
  bool valid() const;
  Result submit(Request request,const Context &context) const;
  template<class Run> Result submit(Local op,const Context &context,Run run) const;
  Result parse(const char *line,const Context &context,Origin source=Origin::Vi) const;
};
extern const Registry commands;

// Private form submissions cannot be invoked by spelling a command. The
// credential lives in the caller's field and is consumed synchronously.
enum class Local : uint8_t {
  Unlock, Reset, VerifyPin, SavePin, ClearPin, SetOption, SaveTutor, RenameGroup,
  ForgetNetwork, JoinNetwork, CancelNetwork, ReleaseScan, AutoNetwork, DeleteAccount,
  CreateKey, EraseKey, ConfirmReconnect, ConfirmForget, Authenticate, CancelSsh,
  LoginForm, Wake, Standby, PcMode, ScriptConfirm, ScriptCancel,
  BackupSave, BackupLoad, ClearHistory, Reboot,
  SshdStart, SshdStop, SshdHostKey, SshdUserKey, SshdRevoke, SshdShare,
  TunnelStart, TunnelStop, TunnelKey, TunnelConfig, TunnelPolicy
};
bool isRemoteCommandAllowed(const char *name, bool shareEnabled);
template<class Run>
Result Registry::submit(Local op,const Context &ctx,Run run) const {
  if(ctx.locked && op!=Local::Unlock && op!=Local::Reset && op!=Local::CancelSsh &&
     op!=Local::PcMode && op!=Local::Wake && op!=Local::AutoNetwork)
    return {Status::Denied,CT_TEXT(UnlockFirst)};
  if(ctx.session && (op==Local::JoinNetwork || op==Local::ForgetNetwork ||
      op==Local::ConfirmReconnect || op==Local::ConfirmForget ||
      op==Local::BackupLoad || op==Local::BackupSave || op==Local::RenameGroup || op==Local::DeleteAccount || op==Local::EraseKey))
    return {Status::Busy,CT_TEXT(EndSshFirstQ)};
  return run();
}
} // namespace CT
