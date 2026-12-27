#pragma once
#include "../command/Engine.h"
namespace CT {
enum class SshSpec { Form, Temporary, Lookup };
bool parseSshSpec(SshSpec,const char*,bool&,char*,size_t,char*,size_t,char*,size_t,char*,size_t);
int resolveAccountArg(const char*);
Result renameAccount(const Request&,const Context&);
Result deleteAccount(const Request&,const Context&);
}
