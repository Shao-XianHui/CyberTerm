#pragma once
#include "ObjectOps.h"
#include "../config/ExternalPorts.h"

namespace CT::Vfs {
enum class Kind : uint8_t { Root, Connections, Dev, Proc, Mnt, Sd, Home, Usb, Unknown };
constexpr size_t Capacity=Storage::MaxPath+8;
using Path=char[Capacity];
struct Mount { Kind kind; const char *path; const char *children; };
constexpr Mount mounts[]={
  {Kind::Root,"/","connections/ dev/ home/ mnt/ proc/"},
  {Kind::Connections,"/connections",""},
  {Kind::Dev,"/dev","temperature humidity"},
  {Kind::Proc,"/proc","meminfo cpuinfo uptime version"},
  {Kind::Mnt,"/mnt","sd/ usb/"},
  {Kind::Sd,"/mnt/sd",""},
  {Kind::Home,"/home",""},
  {Kind::Usb,"/mnt/usb",""}
};
inline const Mount &mount(Kind k){return mounts[unsigned(k)];}
struct Target {
  Path path{};
  Kind kind=Kind::Unknown;
  // Keep the user's spelling for display and the canonical SD name for I/O.
  bool home=false;
  char backend[Storage::MaxPath];
  const char *relative() const {
    if(home)return backend;
    const char *p=path+strlen(mount(kind).path);
    return *p=='/'?p+1:p;
  }
#ifdef CT_EXTERNAL_ENDPOINTS
  const Devices::Endpoint *endpoint() const {
    return kind==Kind::Dev?Devices::lookup(relative()):nullptr;
  }
#endif
  bool writable() const {return kind==Kind::Connections || kind==Kind::Sd;}
  bool resolve(const char *cwd,const char *input){
    home=false;kind=Kind::Unknown;
    if(!input || !*input || strlen(input)>=sizeof path)return false;
    if(*input=='~'){
      if(input[1] && input[1]!='/')return false;
      cwd="/home";++input;
    }else if(*input=='/')cwd="/";
    size_t n=strlen(cwd);
    if(n>=sizeof path)return false;
    memcpy(path,cwd,n+1);
    while(*input){
      if(*input=='/'){++input;continue;}
      size_t part=strcspn(input,"/");
      if(part==1 && *input=='.'){++input;continue;}
      if(part==2 && !strncmp(input,"..",2)){
        while(n>1 && path[n-1]!='/')--n;
        if(n>1)--n;
        path[n]=0;input+=2;continue;
      }
      if(part>=Storage::MaxName || n+(n>1)+part>=sizeof path)return false;
      if(n>1)path[n++]='/';
      for(size_t j=0;j<part;++j){
        unsigned char c=*input++;
        if(c<32 || c==127 || c=='\\' || c==':' || c=='"')return false;
        path[n++]=char(c);
      }
      path[n]=0;
    }
    for(auto &m:mounts){
      size_t len=strlen(m.path);
      if(strncmp(path,m.path,len) || (path[len] && path[len]!='/'))continue;
      if(m.kind==Kind::Mnt && path[len])continue;
      kind=m.kind;
      const char *rel=relative();
      if(kind==Kind::Home){
        if(strlen(path+5)+sizeof("cyberterm")>sizeof backend)return false;
        strcpy(backend,"cyberterm");
        strcat(backend,path+5);
        home=true;kind=Kind::Sd;
        return true;
      }
      if(kind==Kind::Connections && strlen(rel)>=Tree::Path)return false;
      if((kind==Kind::Sd || kind==Kind::Usb) && (*rel=='~' || strlen(rel)>=Storage::MaxPath))return false;
      return true;
    }
    return false;
  }
};
inline int connection(const char *cwd,const char *s){
  Target target;
  return target.resolve(cwd,s) && target.kind==Kind::Connections && !Objects::trailing(s)
      ?Tree::accountIndex(Tree::resolve(0,target.relative())):-1;
}
template<class Fn> void fixed(Kind k,Fn add){
#ifdef CT_EXTERNAL_ENDPOINTS
  if(k==Kind::Dev)for(auto &endpoint:Devices::catalog)add(endpoint.name,false);
#endif
  for(const char *p=mount(k).children;*p;){
    size_t n=strcspn(p," ");
    bool dir=p[n-1]=='/';
    char name[20]{};
    memcpy(name,p,n-dir);
    add(name,dir);
    p+=n;if(*p)++p;
  }
}
}
