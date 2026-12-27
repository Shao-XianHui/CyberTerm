#include <Arduino.h>
#include "../../Fields.h"
#include "../../Profiles.h"
#include "Accounts.h"
namespace CT {
bool parseSshSpec(SshSpec kind,const char *arg,bool &keyFlag,char *aOut,size_t aLen,
                         char *uOut,size_t uLen,char *hOut,size_t hLen,char *pOut,size_t pLen){
  keyFlag=false;
  bool portFlag=false;
  const bool temporary=kind==SshSpec::Temporary;
  if(aOut && aLen)aOut[0]=0;
  while(*arg==' ')++arg;
  while(*arg=='-'){
    if(!strncmp(arg,"-k ",3) && !(temporary && keyFlag)){keyFlag=true;arg+=3;while(*arg==' ')++arg;}
    else if(temporary && !portFlag && !strncmp(arg,"-p ",3)){
      arg+=3;while(*arg==' ')++arg;
      size_t n=strcspn(arg," ");
      if(!n || n>=pLen || !arg[n])return false;
      memcpy(pOut,arg,n);pOut[n]=0;
      if(!parsePort(pOut))return false;
      portFlag=true;
      arg+=n;while(*arg==' ')++arg;
    }else if(kind==SshSpec::Form && !strncmp(arg,"-a ",3) && aOut && aLen){
      arg+=3;while(*arg==' ')++arg;
      const char *sp=strchr(arg,' ');
      if(!sp)return false;
      size_t al=size_t(sp-arg);
      if(!al || al>=aLen)return false;
      memcpy(aOut,arg,al);aOut[al]=0;
      if(!Profiles::validAlias(aOut))return false;
      arg=sp+1;while(*arg==' ')++arg;
    }else return false;
  }
  const char *at=strchr(arg,'@');
  if(!at || at==arg)return false;
  size_t ul=size_t(at-arg);
  if(ul>=uLen)return false;
  memcpy(uOut,arg,ul);uOut[ul]=0;
  if(strchr(uOut,' ') || (temporary && strpbrk(uOut,":/\t\r\n")))return false;
  const char *hp=at+1;
  const char *colon=strchr(hp,':');
  size_t hl=colon?size_t(colon-hp):strlen(hp);
  if(!hl || hl>=hLen)return false;
  memcpy(hOut,hp,hl);hOut[hl]=0;
  if(!validHost(hOut))return false;
  if(colon){
    const char *ps=colon+1;
    if(portFlag || !parsePort(ps) || strlen(ps)>=pLen)return false;
    strlcpy(pOut,ps,pLen);
  }else if(!portFlag)strlcpy(pOut,"22",pLen);
  return true;
}
int resolveAccountArg(const char *arg){
  if(!arg || !*arg)return -1;
  // 1..16 numeric index
  bool allDig=true;
  for(const char *p=arg;*p;++p)if(*p<'0'||*p>'9'){allDig=false;break;}
  if(allDig){
    unsigned n=parsePort(arg);
    if(n>=1 && n<=unsigned(Profiles::ssh.count))return int(n-1);
    return -1;
  }
  int byAlias=Profiles::accountByAlias(arg);
  if(byAlias>=0)return byAlias;
  bool kf=false;char u[49]{},h[97]{},p[6]{};
  if(parseSshSpec(SshSpec::Lookup,arg,kf,nullptr,0,u,sizeof u,h,sizeof h,p,sizeof p))
    return Profiles::account(h,parsePort(p),u);
  return -1;
}

Result renameAccount(const Request &r,const Context &ctx){
  const char *arg=r.args;
  const size_t length=strcspn(arg," ");
  if(!length || length>64)return {Status::Invalid,CT_TEXT(UsageAliasIdNew)};
  char target[65]{};
  memcpy(target,arg,length);
  const char *name=arg+length;
  while(*name==' ')++name;
  if(!Profiles::validAlias(name))return {Status::Invalid,CT_TEXT(AliasRules)};
  const int idx=resolveAccountArg(target);
  if(idx<0)return {Status::Failed,CT_TEXT(AccountNotFound)};
  int duplicate=*name?Profiles::accountByAlias(name):-1;
  if(duplicate>=0 && duplicate!=idx)return {Status::Invalid,CT_TEXT(AliasAlreadyInUse)};
  auto e=Tree::rename(Tree::leaf(Profiles::ssh.slot(idx)),name);
  if(e==Tree::Error::Exists)return {Status::Invalid,CT_TEXT(AliasAlreadyInUse)};
  if(e!=Tree::Error::Ok && e!=Tree::Error::Unchanged)return {Status::Failed,CT_TEXT(SaveAliasFailed)};
  ctx.perform(Action::AccountsChanged,"");
  return {Status::Ok,ctx.pcProtocol?(*name?CT_TEXT(AliasUpdated):CT_TEXT(AliasCleared)):nullptr};
}
Result deleteAccount(const Request &r,const Context &ctx){
  if(!*r.args)return {Status::Invalid,CT_TEXT(UsageDelIdAliasUserHost)};
  return ctx.perform(Action::DeleteAccount,r.args);
}
}
