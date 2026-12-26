#pragma once
#include "../command/Engine.h"
namespace CT {
bool parseSshSpec(const char*,bool&,char*,size_t,char*,size_t,char*,size_t,char*,size_t);
int resolveAccountArg(const char*);
Result renameAccount(const Request&,const Context&);
Result deleteAccount(const Request&,const Context&);
}
