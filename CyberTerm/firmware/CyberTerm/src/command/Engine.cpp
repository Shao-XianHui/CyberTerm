#include "Engine.h"
#include <stdio.h>
#include <string.h>
namespace CT {
static constexpr size_t maxVerb=15,maxLine=CommandLimit;
static bool matches(const char *names,const char *name,size_t len){
  while(*names){
    const size_t n=strcspn(names," ");
    if(n==len && !memcmp(name,names,n))return true;
    names+=n;
    if(*names)++names;
  }
  return false;
}
static bool prefixMatches(const char *names,const char *prefix,size_t len,const char *&word,size_t &wlen){
  while(*names){
    const size_t n=strcspn(names," ");
    if(n>=len && !memcmp(names,prefix,len)){
      word=names;wlen=n;
      return true;
    }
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
    const bool stub=(s.policy&NotBuilt)!=0;
    if(stub){
      if(s.execute || strchr(s.name,' ') || find(s.name)!=&s)return false;
    }else{
      if(!s.execute || !*s.usage || strchr(s.name,' ') || find(s.name)!=&s)return false;
    }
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
Result Registry::resolve(const Request &request,const CommandSpec *&spec) const {
  spec=find(request.name);
  if(!spec && (request.source==Origin::Vi || request.source==Origin::Shell)){
    const size_t len=strlen(request.name);
    if(len>=2 && len<=maxVerb){
      static char ambig[64];
      const CommandSpec *sole=nullptr;
      size_t hits=0,pos=0;
      bool truncated=false;
      for(size_t i=0;i<count;++i){
        const auto &s=entries[i];
        const char *word=nullptr;
        size_t wlen=0;
        if(!strncmp(s.name,request.name,len)){word=s.name;wlen=strlen(s.name);}
        else if(!prefixMatches(s.aliases,request.name,len,word,wlen))continue;
        ++hits;
        if(hits==1){
          sole=&s;
          pos=size_t(snprintf(ambig,sizeof ambig,CT_TEXT(AmbiguousCommand),int(wlen),word));
        }else if(!truncated){
          if(pos+2+wlen<sizeof(ambig)-5){
            pos+=size_t(snprintf(ambig+pos,sizeof(ambig)-pos,", %.*s",int(wlen),word));
          }else{
            snprintf(ambig+pos,sizeof(ambig)-pos,", ...");
            truncated=true;
          }
        }
      }
      if(hits==1)spec=sole;
      else if(hits>1)return {Status::Invalid,ambig};
    }
  }
  if(!spec)return {Status::Unknown,CT_TEXT(UnknownCommandTypeHelp)};
  return {};
}
Result Registry::submit(Request request,const Context &ctx) const {
  if(ctx.locked)return {Status::Denied,CT_TEXT(UnlockFirst)};
  const CommandSpec *spec=nullptr;
  Result resolved=resolve(request,spec);
  if(!resolved.ok())return resolved;
  if(request.source==Origin::Script && !(spec->policy&ScriptAllowed))
    return {Status::Denied,CT_TEXT(CommandNotAllowedInScript)};
  if(spec->policy&NotBuilt)return {Status::Denied,CT_TEXT(FeatureNotBuilt)};
  if(ctx.session && (spec->policy&OfflineOnly))return {Status::Busy,CT_TEXT(EndSshFirstQ)};
  if(strlen(request.args)>maxLine || ((spec->policy&NoArgs) && *request.args))
    return {Status::Invalid,spec->usage};
  request.name=spec->name;
  return spec->execute(request,ctx);
}
Result Registry::parse(const char *text,const Context &ctx,Origin source) const {
  size_t n=strlen(text);
  if(n>maxLine || (source==Origin::Script && n>64))return {Status::Invalid,CT_TEXT(CommandTooLong)};
  char line[maxLine+1];
  memcpy(line,text,n+1);
  while(n && line[n-1]==' ')line[--n]=0;
  char *name=line;
  while(*name==' ')++name;
  char *args=name+strcspn(name," ");
  if(args-name>int(maxVerb) || !*name)return {Status::Invalid,CT_TEXT(InvalidCommandName)};
  while(*args==' ')*args++=0;
  return submit({name,args,source},ctx);
}
}
