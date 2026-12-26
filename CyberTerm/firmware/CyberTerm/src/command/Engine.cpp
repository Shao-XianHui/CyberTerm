#include "Engine.h"
#include <string.h>
namespace CT {
static constexpr size_t maxVerb=15,maxLine=64;
static bool matches(const char *names,const char *name,size_t len){
  while(*names){
    const size_t n=strcspn(names," ");
    if(n==len && !memcmp(name,names,n))return true;
    names+=n;
    if(*names)++names;
  }
  return false;
}
const CommandSpec *Registry::find(const char *name) const {
  const size_t n=strlen(name);
  if(!n || n>maxVerb)return nullptr;
  for(size_t i=0;i<count;++i){
    const auto &s=entries[i];
    if(!strcmp(s.name,name) || matches(s.aliases,name,n))return &s;
  }
  return nullptr;
}
bool Registry::valid() const {
  for(size_t i=0;i<count;++i){
    const auto &s=entries[i];
    if(!s.execute || !*s.usage || strchr(s.name,' ') || find(s.name)!=&s)return false;
    for(const char *p=s.aliases;*p;){
      size_t n=strcspn(p," ");
      if(!n || n>maxVerb)return false;
      char word[maxVerb+1]{};
      memcpy(word,p,n);
      p+=n;
      if(*p)++p;
      if(!strcmp(s.name,word) || matches(p,word,n) || find(word)!=&s)return false;
    }
  }
  return true;
}
Result Registry::submit(Request request,const Context &ctx) const {
  if(ctx.locked)return {Status::Denied,"Unlock first"};
  const auto *spec=find(request.name);
  if(!spec)return {Status::Unknown,"Unknown command. Type :help"};
  if(request.source==Origin::Script && !(spec->policy&ScriptAllowed))
    return {Status::Denied,"Command not allowed in script"};
  if(ctx.session && (spec->policy&OfflineOnly))return {Status::Busy,"End SSH first (:q)"};
  if(strlen(request.args)>maxLine || ((spec->policy&NoArgs) && *request.args))
    return {Status::Invalid,spec->usage};
  request.name=spec->name;
  return spec->execute(request,ctx);
}
Result Registry::parse(const char *text,const Context &ctx,Origin source) const {
  size_t n=strlen(text);
  if(n>maxLine)return {Status::Invalid,"Command too long"};
  char line[maxLine+1];
  memcpy(line,text,n+1);
  while(n && line[n-1]==' ')line[--n]=0;
  char *name=line;
  while(*name==' ')++name;
  char *args=name+strcspn(name," ");
  if(args-name>int(maxVerb) || !*name)return {Status::Invalid,"Invalid command name"};
  while(*args==' ')*args++=0;
  return submit({name,args,source},ctx);
}
}
