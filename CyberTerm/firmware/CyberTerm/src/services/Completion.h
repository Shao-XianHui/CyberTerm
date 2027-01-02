#pragma once
#include "Vfs.h"
#include "UsbExchange.h"
#include "../../Fields.h"

namespace CT::Completion {
using K=Vfs::Kind;
constexpr unsigned Limit=10;
using Field=InputField<CommandLimit+1>;

// Scratch lives in PSRAM only during a local edit. Never read a file or
// resolve a Login just to obtain its name.
struct Matches {
  char list[Limit][Storage::MaxName+2]{};
  char common[Storage::MaxName+2]{};
  unsigned count=0;
  bool incomplete=false,insensitive=false,dirs=false;
  const char *prefix="";
  Storage::Entry entries[Storage::MaxEntries];
  Vfs::Path token{};
  char replacement[Vfs::Capacity+4]{};
  uint32_t generation=Storage::generation,revision=Tree::revision;
  void add(const char *name,bool dir,bool allowColon=false){
    if(!*name || (dirs && !dir) || strpbrk(name,allowColon?"\"\\":"\"\\:") || strlen(name)>=Storage::MaxName)return;
    for(auto p=name;*p;++p)if((unsigned char)*p<32 || *p==127)return;
    size_t len=strlen(prefix);
    if(strncmp(name,prefix,len))return;
    char item[Storage::MaxName+2];
    snprintf(item,sizeof item,"%s%s",name,dir?"/":"");
    if(count<Limit)strcpy(list[count],item);
    if(!count)strcpy(common,item);
    else{
      size_t i=0;
      while(common[i] && common[i]==item[i])++i;
      while(i && (common[i]&0xc0)==0x80)--i;
      common[i]=0;
    }
    ++count;
  }
  void commandsOnly(Origin source){
    for(size_t i=0;i<commands.count;i++){
      auto &spec=commands.entries[i];
      if(spec.policy&(NotBuilt|LegacyBlocked))continue;
      if(source==Origin::Vi && !(spec.policy&ViEntry))continue;
      if(source==Origin::Shell && !(spec.policy&ShellEntry))continue;
      add(spec.name,false);
    }
  }
  void paths(const char *cwd,const char *command,uint8_t liveSidMask=0,uint16_t sshReadyMask=0xFFFF,bool redirectDst=false){
    if(!redirectDst && (!strcmp(command,"kill") || !strcmp(command,"fg"))){
      for(int i=0;i<4;++i){
        if(liveSidMask&(1u<<i)){
          char sid[2]={char('1'+i),0};
          add(sid,false);
        }
      }
      if(liveSidMask && !strcmp(command,"kill"))add("all",false);
      return;
    }
    bool scp=!redirectDst && !strcmp(command,"scp");
    if(scp && strchr(token,':'))return; // Never trigger implicit remote SFTP lookup on Tab.
    bool ssh=!redirectDst && (!strcmp(command,"ssh") || !strcmp(command,"ssh-copy-id"));
    bool sdOnly=!redirectDst && (!strcmp(command,"source") || !strcmp(command,"view") || scp || !strcmp(command,"df"));
    bool readAll=!redirectDst && (!strcmp(command,"cat") || !strcmp(command,"cd") || !strcmp(command,"ls") ||
                                  !strcmp(command,"ll") || !strcmp(command,"tree") || !strcmp(command,"less") ||
                                  !strcmp(command,"head") || !strcmp(command,"tail") || !strcmp(command,"sha256sum"));
    dirs=!redirectDst && (!strcmp(command,"cd") || !strcmp(command,"mkdir") || !strcmp(command,"tree") || !strcmp(command,"df"));
    char *slash=strrchr(token,'/');
    prefix=slash?slash+1:token;
    if(ssh && !slash){
      if(!strcmp(command,"ssh") && token[0]=='-'){
        add("-k",false);add("-p",false);
        return;
      }
      for(int i=0;i<Tree::Limit;++i){
        if(!(sshReadyMask&(1u<<i)))continue;
        const char *name=Tree::name(Tree::leaf(i));
        if(name && *name)add(name,false);
      }
      return;
    }
    if(scp && !slash){
      for(int i=0;i<Tree::Limit;++i){
        if(!(sshReadyMask&(1u<<i)))continue;
        const char *name=Tree::name(Tree::leaf(i));
        if(name && *name && strlen(name)+1<Storage::MaxName){
          char aliasColon[Storage::MaxName];
          snprintf(aliasColon,sizeof aliasColon,"%s:",name);
          add(aliasColon,false,true);
        }
      }
    }
    Vfs::Target parent;
    char dir[Vfs::Capacity]=".";
    if(slash){
      size_t size=slash-token+1;
      memcpy(dir,token,size);dir[size]=0;
    }
    if(!parent.resolve(cwd,dir))return;
    const char *relative=parent.relative();
    if(parent.kind==K::Root){
      if(ssh)add("connections",true);
      else if(sdOnly){add("home",true);add("mnt",true);}
      else if(readAll)
        Vfs::fixed(K::Root,[&](auto n,bool d){add(n,d);});
      else{
        add("connections",true);add("home",true);add("mnt",true);
#ifdef CT_EXTERNAL_ENDPOINTS
        if(!redirectDst && !strcmp(command,"cp"))add("dev",true);
#endif
      }
    }else if(parent.kind==K::Connections && !sdOnly){
      int id=*relative?Tree::resolve(0,relative):0;
      if(id && !Tree::group(id))return;
      uint8_t ids[Tree::Up];
      int n=Tree::list(id,ids);
      for(int i=0;i<n;++i){
        if(ids[i]==Tree::Up)continue;
        bool isGrp=Tree::group(ids[i]);
        if(ssh && !isGrp && !(sshReadyMask&(1u<<(ids[i]-17))))continue;
        add(Tree::name(ids[i]),isGrp);
      }
    }else if(parent.kind==K::Sd && !ssh){
      size_t n=0;
      if(Storage::listDir(relative,entries,Storage::MaxEntries,n,incomplete,true)!=Storage::Error::Ok ||
         generation!=Storage::generation)return;
      for(size_t i=0;i<n;++i)add(entries[i].name,entries[i].isDir);
    }else if(parent.kind==K::Usb && !ssh && !redirectDst){
      size_t n=0;
      if(UsbExchange::listDir(relative,entries,Storage::MaxEntries,n,incomplete,false)!=Storage::Error::Ok)return;
      for(size_t i=0;i<n;++i)add(entries[i].name,entries[i].isDir);
#ifdef CT_EXTERNAL_ENDPOINTS
    }else if(parent.kind==K::Dev && !*relative && !redirectDst && !strcmp(command,"cp")){
      for(auto &e:Devices::catalog)
        if(e.direction!=Board::Port::Input && e.direction!=Board::Port::Snapshot)add(e.name,false);
#endif
    }else if(!*relative && !ssh && (parent.kind==K::Mnt || readAll)){
      Vfs::fixed(parent.kind,[&](auto n,bool d){add(n,d);});
    }
  }
  void apply(Field &field,const char *cwd,Origin source=Origin::Vi,uint8_t liveSidMask=0,uint16_t sshReadyMask=0xFFFF){
    if(field.pos>strlen(field.text) || (field.text[field.pos]&0xc0)==0x80)return;
    auto line=field.text;
    size_t end=field.pos,len=strlen(line),start=0;
    while(start<end && line[start]==' ')++start;
    if(source==Origin::Vi){
      if(start<end && line[start]==':')++start;
      while(start<end && line[start]==' ')++start;
    }else if(start<end && line[start]==':')return;
    size_t verb=start;
    while(start<end && line[start]!=' ' && !(source==Origin::Shell && line[start]=='>'))++start;
    bool first=start==end,quoted=false,closed=false,redirectDst=false;
    const char *cmd="";
    if(first)start=verb;
    else{
      if(start-verb>15)return;
      char word[16]{};
      memcpy(word,line+verb,start-verb);
      const CommandSpec *spec=nullptr;
      if(!commands.resolve({word,"",source},spec).ok() || (spec->policy&(NotBuilt|LegacyBlocked)))return;
      cmd=spec->name;
      // Check for trailing redirection target position in Local Shell.
      if(source==Origin::Shell && (spec->policy&Redirectable)){
        bool inQ=false;
        for(size_t i=start;i<end;++i){
          if(line[i]=='"' && (i==0 || line[i-1]!='\\'))inQ=!inQ;
          else if(!inQ && line[i]=='>'){
            if(redirectDst)return; // multiple >
            redirectDst=true;
            if(i+1<end && line[i+1]=='>')++i;
            start=i+1;
            while(start<end && line[start]==' ')++start;
            quoted=closed=false;
          }
        }
      }
      if(!redirectDst){
        bool pair=!strcmp(cmd,"cp") || !strcmp(cmd,"mv") || !strcmp(cmd,"scp");
        bool multi=!strcmp(cmd,"cat") || !strcmp(cmd,"ls") || !strcmp(cmd,"ll") || !strcmp(cmd,"mkdir") ||
                   !strcmp(cmd,"tree") || !strcmp(cmd,"head") || !strcmp(cmd,"tail") ||
                   !strcmp(cmd,"ssh");
        if(!pair && !multi && strcmp(cmd,"man") && strcmp(cmd,"ssh-copy-id") &&
           strcmp(cmd,"cd") && strcmp(cmd,"rm") && strcmp(cmd,"ed") && strcmp(cmd,"touch") &&
           strcmp(cmd,"source") && strcmp(cmd,"view") && strcmp(cmd,"less") &&
           strcmp(cmd,"df") && strcmp(cmd,"sha256sum") && strcmp(cmd,"kill") && strcmp(cmd,"fg"))return;
        unsigned index=0;
        while(start<end && line[start]==' ')++start;
        for(size_t i=start;i<end;++i){
          if(line[i]=='"'){
            if(i==start)quoted=true;
            else if(quoted && !closed)closed=true;
            else return;
          }else if(line[i]==' ' && (!quoted || closed) && (pair || multi || !strcmp(cmd,"man"))){
            if(!multi && (!pair || ++index>1))return;
            while(i+1<end && line[i+1]==' ')++i;
            start=i+1;quoted=closed=false;
          }else if(closed || line[i]=='\\')return;
        }
      }else{
        for(size_t i=start;i<end;++i){
          if(line[i]=='"'){
            if(i==start)quoted=true;
            else if(quoted && !closed)closed=true;
            else return;
          }else if(line[i]==' ' && (!quoted || closed))return;
          else if(closed || line[i]=='\\')return;
        }
      }
    }
    size_t from=start+quoted,to=end-closed;
    if(to<from || to-from>=sizeof token)return;
    memcpy(token,line+from,to-from);
    prefix=token;
    if(first || (!redirectDst && !strcmp(cmd,"man")))commandsOnly(source);
    else if(source!=Origin::Vi || *token!='~')paths(cwd,cmd,liveSidMask,sshReadyMask,redirectDst);
    if(!count || incomplete || (count>1 && strlen(common)<=strlen(prefix)))return;
    if(size_t(prefix-token)+strlen(common)>=Vfs::Capacity)return;
    // Insert only the missing bytes at the cursor. Existing suffixes and
    // subsequent arguments stay exactly where the user put them.
    size_t head=prefix-token;
    bool dir=Objects::trailing(common);
    bool tail=end<len && line[end]!=' ' && line[end]!='"';
    bool quote=quoted || strchr(common,' ') || strchr(token,' ');
    if((quote && tail && !quoted) || (closed && tail))return;
    if(tail){
      // Keep an existing suffix once, e.g. ver|sion and /con|nections/.
      size_t suffix=strcspn(line+end,quoted?"\"":" \""),n=strlen(common);
      for(size_t overlap=suffix<n?suffix:n;overlap;--overlap){
        if(n-overlap<strlen(prefix))continue;
        if(!memcmp(common+n-overlap,line+end,overlap)){common[n-overlap]=0;break;}
      }
    }
    size_t clen=strlen(common);
    bool colonPrefix=clen && common[clen-1]==':';
    bool finish=count==1 && !dir && !tail && !colonPrefix;
    bool closing=end<len && line[end]=='"';
    int n=snprintf(replacement,sizeof replacement,"%s%.*s%s%s%s",quote?"\"":"",
       int(head),token,common,quote && !closing && (closed || finish)?"\"":"",
       finish && end==len?" ":"");
    if(n<0 || size_t(n)>=sizeof replacement || start+n+len-end>=sizeof field.text)return;
    memmove(line+start+n,line+end,len-end+1);
    memcpy(line+start,replacement,n);field.pos=start+n;
    if(finish && closing)++field.pos;
    if(dir && closed && field.pos)--field.pos;
  }
};
}
