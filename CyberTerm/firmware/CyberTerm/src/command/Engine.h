#pragma once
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
enum class Origin : uint8_t { Vi, Menu, Script, Shell };
enum class Action : uint8_t {
  Help, Intro, Quit, Home, Tty, LocalShell, Accounts, Info, Uname, DeviceKey, Scroll, Tutorial, Sleep, Lock, Pin,
  Reconnect, ForgetBt, Bluetooth, Wireless, SavedWifi, Scan, WifiOff, WifiOn,
  EditAccount, Login, DeleteAccount, AccountsChanged,
  SdBrowse, SdView, SdSource, SdMkdir, SdTouch, SdRemove, SdRename,
  SshPs, SshFg, SshBg, SshKill, SshBuf, SshNext, SshPrev, SshAlt,
  BackupSave, BackupLoad
};
struct Context {
  bool locked, session, pc, keyboard;
  Result (*perform)(Action,const char*);
};
struct Request {
  const char *name;
  const char *args="";
  Origin source=Origin::Menu;
};
using Handler=Result (*)(const Request&,const Context&);
enum Policy : uint8_t { Normal=0, OfflineOnly=1, NoArgs=2, ScriptAllowed=4 };
struct CommandSpec {
  const char *name;
  const char *aliases;  // space separated
  const char *usage;
  uint8_t policy;
  Handler execute;
};
enum class Local : uint8_t;
struct Registry {
  const CommandSpec *entries;
  size_t count;
  const CommandSpec *find(const char *name) const;
  bool valid() const;
  Result submit(Request request,const Context &context) const;
  template<class Run> Result submit(Local op,const Context &context,Run run) const;
  Result parse(const char *line,const Context &context,Origin source=Origin::Vi) const;
};
extern const Registry commands;

// Private form submissions cannot be invoked by spelling a command. The
// credential lives in the caller's field and is consumed synchronously.
enum class Local : uint8_t {
  Unlock, Reset, VerifyPin, SavePin, ClearPin, SaveIdle, SaveStyle, SaveTutor,
  ForgetNetwork, JoinNetwork, CancelNetwork, ReleaseScan, AutoNetwork, DeleteAccount,
  CreateKey, EraseKey, ConfirmReconnect, ConfirmForget, Authenticate, CancelSsh,
  LoginForm, SetLatency, ShareRadio, Wake, Standby, PcMode, ScriptConfirm, ScriptCancel,
  BackupSave, BackupLoad
};
template<class Run>
Result Registry::submit(Local op,const Context &ctx,Run run) const {
  if(ctx.locked && op!=Local::Unlock && op!=Local::Reset && op!=Local::CancelSsh &&
     op!=Local::PcMode && op!=Local::Wake && op!=Local::AutoNetwork)
    return {Status::Denied,"Unlock first"};
  if(ctx.session && (op==Local::JoinNetwork || op==Local::ForgetNetwork ||
      op==Local::ConfirmReconnect || op==Local::ConfirmForget ||
      op==Local::DeleteAccount || op==Local::EraseKey))
    return {Status::Busy,"End SSH first (:q)"};
  return run();
}
} // namespace CT
