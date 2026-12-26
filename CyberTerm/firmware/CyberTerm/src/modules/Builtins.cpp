#include <Arduino.h>
#include "../../Profiles.h"
#include "../../Sound.h"
#include "Accounts.h"
#include "../services/Options.h"
#include "../../Version.h"

namespace CT {
template<Action op>
static Result intent(const Request &r,const Context &ctx){
  return ctx.perform(op,r.args);
}

static Result language(const Request &r,const Context &){
  if(!*r.args && r.source!=Origin::Script)
    return {Status::Ok,I18n::locale(I18n::language())};
  I18n::Language lang;
  if(!I18n::parse(r.args,lang))
    return {Status::Invalid,CT_TEXT(UnsupportedLanguage)};
  if(!I18n::setLanguage(lang,r.source!=Origin::Script))
    return {Status::Failed,CT_TEXT(CannotSaveLanguage)};
  return {};
}

static Result sound(const Request &r,const Context &){
  bool next;
  if(r.source==Origin::Script){
    if(!strcmp(r.args,"on"))next=true;
    else if(!strcmp(r.args,"off"))next=false;
    else return {Status::Invalid,CT_TEXT(UsageSoundOnOff)};
    if(Sound::isEnabled()!=next){
      Sound::setEnabled(next);
      if(next)Sound::play(Sound::Confirm);
    }
    return {};
  }
  if(!*r.args || !strcmp(r.args,"toggle"))next=!Sound::isEnabled();
  else if(!strcmp(r.args,"on"))next=true;
  else if(!strcmp(r.args,"off"))next=false;
  else return {Status::Invalid,CT_TEXT(UsageSoundOnOffToggle)};
  if(Sound::isEnabled()!=next){
    Sound::setEnabled(next);
    if(next)Sound::play(Sound::Confirm);
  }
  if(Profiles::soundEnabled()!=next && !Profiles::saveSound(next))
    return {Status::Unsaved,CT_TEXT(SoundSettingNotSaved)};
  return {};
}

static Result setOption(const Request &r,const Context &ctx){
  Options::Change c{};
  auto parsed=Options::parse(r.args,r.source,c);
  if(!parsed.ok())return parsed;
  if(c.key==Options::Key::Sound){
    if(c.value==Options::Query)return {Status::Ok,Sound::isEnabled()?"sound":"nosound"};
    return sound({"sound",c.value?"on":"off",r.source},ctx);
  }
  return ctx.option?ctx.option(c,r.source):Result{Status::Denied,CT_TEXT(UsageSet)};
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
#ifndef CT_GIT_HASH
#define CT_GIT_HASH unknown
#endif
#ifndef CT_GIT_DIRTY
#define CT_GIT_DIRTY 0
#endif

static Result versionInfo(const Request &,const Context &){
  static const char info[]=
#if CT_GIT_DIRTY
    CT_VERSION " " CT_STR(CT_GIT_HASH) " (dirty) " __DATE__ " " __TIME__;
#else
    CT_VERSION " " CT_STR(CT_GIT_HASH) " " __DATE__ " " __TIME__;
#endif
  return {Status::Ok,info};
}

// A module contributes descriptors, not branches in the parser or UI.
static const CommandSpec builtins[]={
#include "Modules.h"
};
const Registry commands{builtins,sizeof builtins/sizeof *builtins};
}
