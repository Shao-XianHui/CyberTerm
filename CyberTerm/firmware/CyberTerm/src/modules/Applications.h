#pragma once
#include "../services/I18n.h"

namespace CT::Apps {
enum class Type : uint8_t { Desktop, Tty, Ssh, Shell, Settings, Count };
struct Definition {
  Type type;
  I18n::TextId title;
  uint8_t first, limit; // public positions; menu order is independent
  const char *menuCommand;
  const char *badge;
  constexpr bool contains(unsigned id) const {
    return id>=first && id<first+limit;
  }
};

// SSH's menu opens the account picker; only authentication creates a session.
// Settings is a local action. Never turn a page name into an executable command.
inline constexpr Definition definitions[]={
  {Type::Desktop, I18n::TextId::TutorHome, 5,1,"home",nullptr},
  {Type::Tty, I18n::TextId::HomeTty, 8,1,"tty","USB"},
  {Type::Ssh, I18n::TextId::HomeSsh, 1,4,"accounts","Wi-Fi"},
  {Type::Shell, I18n::TextId::HomeShell, 6,1,"shell","REPL"},
  {Type::Settings, I18n::TextId::HomeSettings, 7,1,nullptr,"F12"}
};
inline constexpr unsigned count=sizeof definitions/sizeof *definitions;
static_assert(count==unsigned(Type::Count));
constexpr const Definition *find(Type t){
  for(auto &d:definitions)if(d.type==t)return &d;
  return nullptr;
}
inline constexpr Type menuOrder[]={Type::Tty,Type::Ssh,Type::Shell,Type::Settings};
inline constexpr unsigned menuCount=sizeof menuOrder/sizeof *menuOrder;
constexpr const Definition *item(unsigned index){
  return index<menuCount?find(menuOrder[index]):nullptr;
}
}
