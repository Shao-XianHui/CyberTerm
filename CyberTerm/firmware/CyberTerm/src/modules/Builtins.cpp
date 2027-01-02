#include <Arduino.h>
#include "../../Profiles.h"
#include "../../Sound.h"
#include "Accounts.h"
#include "../services/Options.h"
#include "../config/FeatureTable.h"
#include "../../Version.h"

namespace CT {
template<Action op>
static Result intent(const Request &r,const Context &ctx){
  return ctx.perform(op,r.args);
}

static Result apply(const Options::Change &c,Origin source,const Context &ctx,bool legacy=false){
  using Options::Key;
  const bool query=c.value==Options::Query;
  static char answer[36];
  switch(c.key){
    case Key::Language:
      if(!query && !I18n::setLanguage(I18n::Language(c.value),source!=Origin::Script))
        return {Status::Failed,CT_TEXT(CannotSaveLanguage)};
      if(legacy)return {Status::Ok,query?I18n::locale(I18n::language()):nullptr};
      snprintf(answer,sizeof answer,"language=%s",I18n::locale(I18n::language()));
      return {Status::Ok,answer};
    case Key::Hostname:{
      Result r=ctx.perform(Action::Hostname,query?"":c.text);
      if(!r.ok() || legacy)return r;
      snprintf(answer,sizeof answer,"hostname=%s",Profiles::deviceName);
      return {Status::Ok,answer};
    }
    case Key::Sound:{
      if(query)return {Status::Ok,Sound::isEnabled()?"sound":"nosound"};
      const bool next=c.value;
      if(source!=Origin::Script && (!Profiles::ready ||
         (Profiles::soundEnabled()!=next && !Profiles::saveSound(next))))
        return {Status::Unsaved,CT_TEXT(SoundSettingNotSaved)};
      if(Sound::isEnabled()!=next){
        Sound::setEnabled(next);
        if(next)Sound::play(Sound::Confirm);
      }
      return {};
    }
    default:return ctx.option?ctx.option(c,source):Result{Status::Denied,CT_TEXT(UsageSet)};
  }
}
static Result language(const Request &r,const Context &ctx){
  Options::Change c{Options::Key::Language};
  if(*r.args || r.source==Origin::Script){
    I18n::Language lang;
    if(!I18n::parse(r.args,lang))return {Status::Invalid,CT_TEXT(UnsupportedLanguage)};
    c.value=int(lang);
  }
  return apply(c,r.source,ctx,true);
}
static Result sound(const Request &r,const Context &ctx){
  bool next;
  if(!strcmp(r.args,"on"))next=true;
  else if(!strcmp(r.args,"off"))next=false;
  else if(r.source==Origin::Script)return {Status::Invalid,CT_TEXT(UsageSoundOnOff)};
  else if(!*r.args || !strcmp(r.args,"toggle"))next=!Sound::isEnabled();
  else return {Status::Invalid,CT_TEXT(UsageSoundOnOffToggle)};
  return apply({Options::Key::Sound,next},r.source,ctx);
}
static Result setOption(const Request &r,const Context &ctx){
  Options::Change c{};
  auto parsed=Options::parse(r.args,r.source,c);
  if(!parsed.ok())return parsed;
  Result result=apply(c,r.source,ctx);
  if(result.ok() && c.value!=Options::Query && !ctx.pcProtocol)result.message=nullptr;
  return result;
}

static Result wifi(const Request &r,const Context &ctx){
  if(!*r.args)return ctx.perform(Action::Wireless,"");
  if(ctx.session)return {Status::Busy,CT_TEXT(EndSshBeforeWiFiChanges)};
  if(!strcmp(r.args,"scan"))return ctx.perform(Action::Scan,"");
  if(!strcmp(r.args,"saved"))return ctx.perform(Action::SavedWifi,"");
  if(!strcmp(r.args,"on"))return ctx.perform(Action::WifiOn,"");
  if(!strcmp(r.args,"off"))return ctx.perform(Action::WifiOff,"");
  return {Status::Invalid,CT_TEXT(UsageWifiScanSavedOnOff)};
}
static Result bluetooth(const Request &r,const Context &ctx){
  if(!*r.args)return ctx.perform(Action::Bluetooth,"");
  if(ctx.session)return {Status::Busy,CT_TEXT(EndSshBeforeChangingBluetooth)};
  if(!strcmp(r.args,"forget"))return ctx.perform(Action::ForgetBt,"");
  if(!strcmp(r.args,"reconnect")){
    if(ctx.pc || !ctx.keyboard)return {Status::Denied,CT_TEXT(ReconnectUnavailable)};
    return ctx.perform(Action::Reconnect,"");
  }
  return {Status::Invalid,CT_TEXT(UsageBtReconnectForget)};
}

#define CT_STR_IMPL(x) #x
#define CT_STR(x) CT_STR_IMPL(x)
#ifdef CT_USE_BUILD_INFO
#include "BuildInfo.h"
#endif
#ifndef CT_GIT_HASH
#define CT_GIT_HASH unknown
#endif
#ifndef CT_GIT_REV
#define CT_GIT_REV unknown
#endif
#ifndef CT_GIT_DIRTY
#define CT_GIT_DIRTY 0
#endif

static Result clearHistory(const Request &r,const Context &ctx){
  if(!*r.args)return ctx.perform(Action::History,"list");
  if(!strcmp(r.args,"-c"))return ctx.perform(Action::History,"-c");
  return {Status::Invalid,r.source==Origin::Shell?CT_TEXT(ShellUsageHistoryClear):CT_TEXT(UsageHistoryClear)};
}

const char *buildVersion(){
  // One linked DROM record. Only the suffix is exposed on screen or CDC.
#define CT_BUILD_RECORD "CTFW1|" CT_SOFTWARE_VERSION "|" CT_BOARD_NAME "|" CT_STR(CT_GIT_REV) \
  "|" CT_STR(CT_GIT_DIRTY) "|" CT_STR(CT_FEATURE_PING) CT_STR(CT_FEATURE_SCP) CT_STR(CT_FEATURE_SSHD) CT_STR(CT_FEATURE_TUNNEL) "\0"
  static const char info[]=CT_BUILD_RECORD
#if CT_GIT_DIRTY
    CT_VERSION " " CT_STR(CT_GIT_HASH) " (dirty) " __DATE__ " " __TIME__;
#else
    CT_VERSION " " CT_STR(CT_GIT_HASH) " " __DATE__ " " __TIME__;
#endif
  return info+sizeof(CT_BUILD_RECORD)-1;
#undef CT_BUILD_RECORD
}
static Result versionInfo(const Request &,const Context &ctx){
  auto info=buildVersion();
  if(ctx.perform)return ctx.perform(Action::Version,info);
  return {Status::Ok,info};
}

// A module contributes descriptors, not branches in the parser or UI.
static const CommandSpec builtins[]={
#include "Modules.h"
};
const Registry commands{builtins,sizeof builtins/sizeof *builtins};
}
