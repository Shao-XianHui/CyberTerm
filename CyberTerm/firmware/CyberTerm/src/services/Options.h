#pragma once
#include <string.h>
#include "../command/Engine.h"

namespace CT::Options {
enum class Key : uint8_t { Summary, Idle, Standby, Sound, Language, Hostname, WifiMode, BleMode };
constexpr int Query=-1;
struct Change {
  Key key;
  int value=Query;
  const char *text=nullptr; // Borrowed only during synchronous submission.
};
inline constexpr uint8_t minutes[]={0,3,5,10,15};

// Exact atoms only. Preflight and execution must accept identical script input.
inline Result parse(const char *arg,Origin source,Change &out){
  struct Entry {const char *word;Change change;};
  static constexpr Entry entries[]={
    {"",{Key::Summary}},{"idle?",{Key::Idle}},{"standby?",{Key::Standby}},
    {"language?",{Key::Language}},{"hostname?",{Key::Hostname}},
    {"sound?",{Key::Sound}},{"wifimode?",{Key::WifiMode}},{"blemode?",{Key::BleMode}},
    {"idle=0",{Key::Idle,0}},{"idle=3",{Key::Idle,3}},{"idle=5",{Key::Idle,5}},
    {"idle=10",{Key::Idle,10}},{"idle=15",{Key::Idle,15}},
    {"standby=clock",{Key::Standby,0}},{"standby=blank",{Key::Standby,1}},
    {"sound",{Key::Sound,1}},{"nosound",{Key::Sound,0}},
    {"wifimode=fast",{Key::WifiMode,1}},{"wifimode=save",{Key::WifiMode,0}},
    {"blemode=shared",{Key::BleMode,1}},{"blemode=fast",{Key::BleMode,0}}
  };
  for(const auto &entry:entries){
    if(strcmp(arg,entry.word))continue;
    const auto &c=entry.change;
    if(source==Origin::Script && (c.value==Query ||
       (c.key!=Key::Idle && c.key!=Key::Standby && c.key!=Key::Sound)))
      return {Status::Denied,CT_TEXT(CommandNotAllowedInScript)};
    out=c;
    return {};
  }
  if(!strncmp(arg,"language=",9)){
    I18n::Language lang;
    if(!I18n::parse(arg+9,lang))return {Status::Invalid,CT_TEXT(UnsupportedLanguage)};
    out={Key::Language,int(lang)};
    return {};
  }
  if(!strncmp(arg,"hostname=",9)){
    if(source==Origin::Script)return {Status::Denied,CT_TEXT(CommandNotAllowedInScript)};
    if(!arg[9])return {Status::Invalid,CT_TEXT(DeviceNameRules)};
    out={Key::Hostname,0,arg+9};
    return {};
  }
  if(!strncmp(arg,"idle",4))return {Status::Invalid,CT_TEXT(HelpIdle)};
  if(!strncmp(arg,"standby",7))return {Status::Invalid,CT_TEXT(HelpStandby)};
  if(!strncmp(arg,"wifimode",8))return {Status::Invalid,CT_TEXT(HelpWifiMode)};
  if(!strncmp(arg,"blemode",7))return {Status::Invalid,CT_TEXT(HelpBleMode)};
  return {Status::Invalid,CT_TEXT(UsageSet)};
}
}
