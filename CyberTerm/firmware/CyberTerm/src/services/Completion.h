#pragma once
#include "Vfs.h"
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
  void add(const char *name,bool dir){
    if(!*name || (dirs && !dir) || strpbrk(name,"\"\\:") || strlen(name)>=Storage::MaxName)return;
    for(auto p=name;*p;++p)if((unsigned char)*p<32 || *p==127)return;
    size_t len=strlen(prefix);
    if(insensitive?strncasecmp(name,prefix,len):strncmp(name,prefix,len))return;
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
  void paths(const char *cwd,const char *command){
    bool ssh=!strcmp(command,"ssh") || !strcmp(command,"ssh-copy-id");
    bool sdOnly=!strcmp(command,"source") || !strcmp(command,"view") || !strcmp(command,"scp");
    dirs=!strcmp(command,"cd") || !strcmp(command,"mkdir");
    char *slash=strrchr(token,'/');
    prefix=slash?slash+1:token;
    if(ssh && !slash){
      insensitive=true;
      for(int i=0;i<Tree::Limit;++i){
        const char *name=Tree::name(Tree::leaf(i));
        if(name)add(name,false);
      }
      return;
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
      else if(sdOnly)add("mnt",true);
      else if(!strcmp(command,"cat") || !strcmp(command,"cd") || !strcmp(command,"ls"))
        Vfs::fixed(K::Root,[&](auto n,bool d){add(n,d);});
      else{add("connections",true);add("mnt",true);}
    }else if(parent.kind==K::Connections && !sdOnly){
      insensitive=true;
      int id=*relative?Tree::resolve(0,relative):0;
      if(id && !Tree::group(id))return;
      uint8_t ids[Tree::Up];
      int n=Tree::list(id,ids);
      for(int i=0;i<n;++i)if(ids[i]!=Tree::Up)add(Tree::name(ids[i]),Tree::group(ids[i]));
    }else if(parent.kind==K::Sd && !ssh){
      size_t n=0;
      insensitive=true;
      if(Storage::listDir(relative,entries,Storage::MaxEntries,n,incomplete,true)!=Storage::Error::Ok ||
         generation!=Storage::generation)return;
      for(size_t i=0;i<n;++i)add(entries[i].name,entries[i].isDir);
    }else if(!*relative && !ssh && (parent.kind==K::Mnt || !strcmp(command,"cat") || !strcmp(command,"ls"))){
      Vfs::fixed(parent.kind,[&](auto n,bool d){add(n,d);});
    }
  }
  void apply(Field &field,const char *cwd,Origin source=Origin::Vi){
    if(field.pos>strlen(field.text) || (field.text[field.pos]&0xc0)==0x80)return;
    auto line=field.text;
    size_t end=field.pos,len=strlen(line),start=0;
    while(start<end && line[start]==' ')++start;
    if(source==Origin::Vi){
      if(start<end && line[start]==':')++start;
      while(start<end && line[start]==' ')++start;
    }else if(start<end && line[start]==':')return;
    size_t verb=start;
    while(start<end && line[start]!=' ')++start;
    bool first=start==end,quoted=false,closed=false;
    const char *cmd="";
    if(first)start=verb;
    else{
      if(start-verb>15)return;
      char word[16]{};
      memcpy(word,line+verb,start-verb);
      const CommandSpec *spec=nullptr;
      if(!commands.resolve({word,"",source},spec).ok() || (spec->policy&(NotBuilt|LegacyBlocked)))return;
      cmd=spec->name;
      bool pair=!strcmp(cmd,"cp") || !strcmp(cmd,"mv") || !strcmp(cmd,"scp");
      if(!pair && strcmp(cmd,"man") && strcmp(cmd,"ssh") && strcmp(cmd,"ssh-copy-id") &&
         strcmp(cmd,"ls") && strcmp(cmd,"cd") && strcmp(cmd,"cat") && strcmp(cmd,"rm") &&
         strcmp(cmd,"ed") && strcmp(cmd,"touch") && strcmp(cmd,"mkdir") &&
         strcmp(cmd,"source") && strcmp(cmd,"view"))return;
      unsigned index=0;
      while(start<end && line[start]==' ')++start;
      for(size_t i=start;i<end;++i){
        if(line[i]=='"'){
          if(i==start)quoted=true;
          else if(quoted && !closed)closed=true;
          else return;
        }else if(line[i]==' ' && (!quoted || closed) && (pair || !strcmp(cmd,"man"))){
          if(!pair || ++index>1)return;
          while(i+1<end && line[i+1]==' ')++i;
          start=i+1;quoted=closed=false;
        }else if(closed || line[i]=='\\')return;
      }
    }
    size_t from=start+quoted,to=end-closed;
    if(to<from || to-from>=sizeof token)return;
    memcpy(token,line+from,to-from);
    prefix=token;
    if(first || !strcmp(cmd,"man"))commandsOnly(source);
    else paths(cwd,cmd);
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
    bool finish=count==1 && !dir && !tail;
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
