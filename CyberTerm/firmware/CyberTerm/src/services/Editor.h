#pragma once
#include "ObjectOps.h"
#include "../../Fields.h"
#include "../../Profiles.h"

namespace CT::Objects {
using Print=void (*)(const char *);

// Validate a complete code point. At a chunk boundary leave an unfinished
// character for the next read. Reject overlong encodings and surrogates.
inline int utf8(const char *s,size_t left){
  auto p=reinterpret_cast<const uint8_t*>(s);
  unsigned c=*p;
  if(!c)return -1;
  if(c<128)return 1;
  if(c<194 || c>244)return -1;
  int n=c<224?2:c<240?3:4;
  if(size_t(n)>left)return 0;
  for(int j=1;j<n;++j)if((p[j]&192)!=128)return -1;
  if((c==224 && p[1]<160) || (c==237 && p[1]>=160) ||
     (c==240 && p[1]<144) || (c==244 && p[1]>=144))return -1;
  return n;
}
inline bool control(const char *p){
  unsigned c=uint8_t(*p);
  return c<32 || c==127 || (c==194 && uint8_t(p[1])<160);
}

struct ConnectionText {
  static constexpr unsigned Count=6;
  static const char *label(unsigned i){
    static const char *const names[]={"HostName","Port","User","Authentication","Password","HostKey"};
    return names[i];
  }
  static void format(const Profiles::Login &t,unsigned i,char (&line)[513]){
    char number[6];
    snprintf(number,sizeof number,"%u",t.port);
    const char *values[]={t.host,number,t.user,t.usesKey()?"key":"password",
      !t.usesKey() && *t.password?"[saved]":"[not saved]",*t.finger?t.finger:"[not trusted]"};
    char *out=line+sprintf(line,"%s ",label(i));
    for(auto p=values[i];*p;++p){
      unsigned c=uint8_t(*p);
      if(c<32 || c>126 || c=='\\' || (c==' ' && i<4))out+=sprintf(out,"\\x%02X",c);
      else *out++=*p;
    }
    *out=0;
  }
  static bool field(const char *s,char *out,size_t cap){
    while(*s){
      unsigned c=uint8_t(*s++);
      if(c=='\\'){
        if(*s++!='x' || !s[0] || !s[1])return false;
        const char *digits="0123456789ABCDEF";
        auto a=strchr(digits,*s++),b=strchr(digits,*s++);
        if(!a || !b)return false;
        c=(a-digits)*16+(b-digits);
      }
      if(c<=32 || c>=127 || --cap==0)return false;
      *out++=char(c);
    }
    *out=0;
    return true;
  }
};

struct Editor {
  static constexpr int Bytes=8192, Lines=256;
  // NUL delimited lines. Each transaction is staged separately until '.'.
  char data[Bytes+2]{},scratch[Bytes+2]{};
  uint16_t offsets[Lines+1]{};
  int count=0,dot=0,first=0,end=0,added=0,used=0;
  bool dirty=false,input=false,mask=false,overflow=false,crlf=false,finalLF=false;
  InputField<513> line;
  Field password;
  Path path{};
  int id=Tree::Missing;
  uint32_t revision=0,order=0;
  uint8_t digest[32]{};
  bool sd()const{return id==Tree::Missing;}
  const char *at(int n)const{return data+offsets[n-1];}
  void index(int n){
    count=n;offsets[0]=0;
    for(int i=0;i<n;i++)offsets[i+1]=offsets[i]+strlen(at(i+1))+1;
  }
  bool fits(int n,int size)const{
    return n<=Lines && size+(crlf?n:0)-(n && !finalLF?1+int(crlf):0)<=Bytes;
  }
  void loadConfig(const Profiles::Login &t){
    char *p=data;
    for(unsigned i=0;i<ConnectionText::Count;i++){
      ConnectionText::format(t,i,line.text);
      strcpy(p,line.text);p+=strlen(p)+1;
    }
    line.clear();index(ConnectionText::Count);
    revision=Tree::revision;order=t.order;
  }
  Result readFile(size_t &n,uint8_t *hash){
    auto e=S::readBytes(path,reinterpret_cast<uint8_t*>(scratch),Bytes,n);
    if(e!=S::Error::Ok)return result(e);
    Profiles::sha256(reinterpret_cast<uint8_t*>(scratch),n,hash);
    return {};
  }
  Result openFile(const char *name){
    size_t len=strlen(name);
    if((len>=6 && !strcasecmp(name+len-6,".ctbak")) || !strncasecmp(name,"cyberterm/backups/",18))
      return {Status::Denied,CT_TEXT(EdText)};
    strcpy(path,name);revision=S::generation;
    size_t n=0;
    Result r=readFile(n,digest);
    if(!r.ok())return r;
    int style=0,lines=0;
    size_t pos=0,start=0;
    const Result invalid{Status::Invalid,CT_TEXT(EdText)};
    for(size_t i=0;i<n;){
      int k=utf8(scratch+i,n-i);
      if(k<=0)return invalid;
      char c=scratch[i];
      if(c=='\r' || c=='\n'){
        int next=c=='\r'?2:1;
        if(next==2 && (i+1>=n || scratch[i+1]!='\n'))return invalid;
        if(style && style!=next)return invalid;
        style=next;data[pos++]=0;start=pos;++lines;i+=next;
      }else{
        if(c!='\t' && control(scratch+i))return invalid;
        if(pos-start+k>512)return {Status::Invalid,CT_TEXT(EdLimit)};
        memcpy(data+pos,scratch+i,k);pos+=k;i+=k;
      }
    }
    finalLF=n && start==pos;crlf=style==2;
    if(start!=pos){data[pos]=0;++lines;}
    if(lines>Lines)return {Status::Invalid,CT_TEXT(EdLimit)};
    index(lines);
    return {};
  }
  Result saveConfig(){
    Profiles::Login t{};
    int slot=Tree::accountIndex(id);
    if(Tree::damaged || revision!=Tree::revision || slot<0 ||
       !Profiles::ssh.read(slot,t) || t.order!=order)return {Status::Denied,CT_TEXT(EdStale)};
    const Result invalid{Status::Invalid,CT_TEXT(EdConfig)};
    if(count!=ConnectionText::Count)return invalid;
    char host[97]{},user[49]{};
    unsigned port=0,seen=0;
    bool key=false;
    for(int n=1;n<=count;++n){
      const char *p=at(n);
      unsigned i=0;
      for(;i<ConnectionText::Count;++i){
        const char *name=ConnectionText::label(i);
        size_t l=strlen(name);
        if(!strncmp(name,p,l) && (!p[l] || p[l]==' ')){p+=l;if(*p)++p;break;}
      }
      if(i==ConnectionText::Count || (seen&(1u<<i)))return invalid;
      seen|=1u<<i;
      switch(i){
        case 0:if(!ConnectionText::field(p,host,sizeof host) || (*host && !validHost(host)))return invalid;break;
        case 1:if(!(port=parsePort(p)))return invalid;break;
        case 2:if(!ConnectionText::field(p,user,sizeof user))return invalid;break;
        case 3:key=!strcmp(p,"key");if(!key && strcmp(p,"password"))return invalid;break;
        default:{
          char expected[513];
          ConnectionText::format(t,i,expected);
          if(strcmp(at(n),expected))return invalid;
        }
      }
    }
    if(key && *password.text)return invalid;
    if(strcasecmp(t.host,host) || t.port!=port)memset(t.finger,0,sizeof t.finger);
    strcpy(t.host,host);strcpy(t.user,user);t.port=port;
    if(key || t.usesKey() || *password.text){
      Profiles::wipe(t.password,sizeof t.password);
      strcpy(t.password,key?Profiles::Login::KeyMarker:password.text);
    }
    if(!Profiles::ssh.put(slot,t))return {Status::Failed,CT_TEXT(NvsError)};
    password.clear();loadConfig(t);
    return {};
  }
  Result saveFile(Print print){
    size_t n=0;
    uint8_t hash[32];
    const Result stale{Status::Denied,CT_TEXT(EdStale)};
    if(revision!=S::generation || !readFile(n,hash).ok() || memcmp(hash,digest,32))return stale;
    n=0;
    for(int i=1;i<=count;i++){
      size_t len=strlen(at(i));
      memcpy(scratch+n,at(i),len);n+=len;
      if(i<count || finalLF){
        if(crlf)scratch[n++]='\r';
        scratch[n++]='\n';
      }
    }
    Path tmp,old{};
    if(!S::tempName(path,"tmp",tmp))return result(S::Error::InvalidPath);
    S::WriteStream ws;
    auto e=S::openWrite(tmp,ws);
    if(e!=S::Error::Ok)return result(e);
    auto raw=reinterpret_cast<uint8_t*>(scratch);
    Profiles::sha256(raw,n,hash);
    e=S::writeChunk(ws,raw,n);
    auto closed=S::closeWrite(ws,true);
    if(e==S::Error::Ok)e=closed;
    if(e==S::Error::Ok){
      uint8_t current[32];
      if(!readFile(n,current).ok() || memcmp(current,digest,32))e=S::Error::IoError;
      else e=S::replaceFile(tmp,path,revision,old);
    }
    if(e!=S::Error::Ok){
      if(*old){print(CT_TEXT(RecoverFile));print(old);}
      auto removed=S::removePath(tmp,revision);
      if(removed!=S::Error::Ok && removed!=S::Error::NotFound){print(CT_TEXT(RecoverFile));print(tmp);}
      return result(e);
    }
    memcpy(digest,hash,32);
    return {};
  }
  void cancel(){
    input=mask=overflow=false;
    line.clear();added=used=0;
  }
  int address(const char *&p)const{
    if(*p=='.'){++p;return dot;}
    if(*p=='$'){++p;return count;}
    if(*p<'0' || *p>'9')return -1;
    int n=0;
    while(*p>='0' && *p<='9'){
      n=n*10+*p++-'0';
      if(n>Lines)return -2;
    }
    return n;
  }
  void commit(){
    int start=offsets[first],tail=offsets[end];
    memmove(data+start+used,data+tail,offsets[count]-tail);
    memcpy(data+start,scratch,used);
    index(count-(end-first)+added);
    dot=first+added;
    if(!added && dot<count)++dot;
    dirty|=added || first!=end;
    input=false;
  }
  Result submit(bool &quit,bool busy,Print print){
    const Result invalid{Status::Invalid,CT_TEXT(EdInvalid)};
    const char *p=line.text;
    if(mask){
      mask=false;
      if(!*p || strlen(p)>96)return invalid;
      password.set(p);dirty=true;return {};
    }
    if(input){
      if(!strcmp(p,".")){commit();return {};}
      if(!sd() && (!strncasecmp(p,"Password",8) || !strncasecmp(p,"HostKey",7)))
        return {Status::Denied,CT_TEXT(EdConfig)};
      if(!strcmp(p,".."))++p;
      int bytes=strlen(p)+1;
      if(!fits(count-(end-first)+added+1,offsets[count]-offsets[end]+offsets[first]+used+bytes))
        return {Status::Invalid,CT_TEXT(EdLimit)};
      memcpy(scratch+used,p,bytes);used+=bytes;++added;
      return {};
    }
    if(!strcmp(p,"passwd") && !sd()){mask=true;return {};}
    if(!strcmp(p,"q") || !strcmp(p,"Q")){
      if(*p=='q' && dirty)return {Status::Denied,CT_TEXT(EdDirty)};
      quit=true;return {};
    }
    if(!strcmp(p,"w")){
      if(!sd() && busy)return {Status::Busy,CT_TEXT(EndSshFirstQ)};
      Result r=sd()?saveFile(print):saveConfig();
      if(r.ok())dirty=false;
      return r;
    }
    int a=address(p);
    bool implicit=a==-1;
    if(implicit)a=dot;
    int b=a;
    bool range=*p==',';
    if(range){++p;b=address(p);}
    if(!*p || p[1] || a<0 || b<a || b>count || (implicit && range))return invalid;
    if(!a && (count || *p!='a' || range || (!implicit && strcmp(line.text,"0a"))))return invalid;
    if(*p=='p' || *p=='n'){
      for(int i=a;i<=b;i++){
        if(*p=='n'){snprintf(scratch,sizeof scratch,"%d\t%s",i,at(i));print(scratch);}
        else print(at(i));
      }
      dot=b;return {};
    }
    if(!strchr("aicd",*p) || (range && (*p=='a' || *p=='i')))return invalid;
    first=*p=='a'?a:a-1;
    end=*p=='i'?first:b;
    added=used=0;
    if(*p=='d')commit();else input=true;
    return {};
  }
};
}
