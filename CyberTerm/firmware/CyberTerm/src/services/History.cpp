#include <Arduino.h>
#include "History.h"
#include "Storage.h"
#include <cstring>
#include <cstdlib>
#include <new>

namespace CT::History {
namespace S=Storage;
using Error=S::Error;
static constexpr char File[]="cyberterm/.history";
static constexpr char Temp[]="cyberterm/.history.tmp";
static constexpr char Old[]="cyberterm/.history.old";

// Entries are newest first in one shared ring, tagged by Vi/Shell mode.
// Uncommitted lines survive a remount. Never copy another card's snapshot.
struct Entry {
  uint32_t owner;
  uint8_t mode;
  bool pending;
  bool persistable;
  char text[MaxLine+1];
};
static Entry *ring;
static int capacity,head,used;
static uint32_t attached,epoch,nextProbe,saveAt;
static bool loaded,dirty;
static uint8_t clearedOfflineMask;

static inline char modeTag(Mode m){return m==Mode::Shell?'S':'V';}
static inline bool parseTag(char c,Mode &out){
  if(c=='V'){out=Mode::Vi;return true;}
  if(c=='S'){out=Mode::Shell;return true;}
  return false;
}
static inline uint8_t modeBit(Mode m){return uint8_t(1u<<uint8_t(m));}
static void wipe(void *p,size_t n){
  volatile uint8_t *b=static_cast<volatile uint8_t*>(p);
  while(n--)*b++=0;
}
static void *allocate(size_t bytes){
#ifdef ARDUINO_ARCH_ESP32
  return ESP.getFreePsram()>=256*1024+bytes?ps_malloc(bytes):nullptr;
#else
  return malloc(bytes);
#endif
}
#ifndef ARDUINO_ARCH_ESP32
size_t bufferBytes(){return capacity*sizeof(Entry);}
#endif
static void reset(){
  if(ring)wipe(ring,capacity*sizeof(Entry));
  head=used=0;attached=epoch=0;
  loaded=dirty=false;
}
void begin(uint32_t now){
  if(!ring){
    capacity=Capacity;
    ring=static_cast<Entry*>(allocate(capacity*sizeof(Entry)));
    if(!ring){
      // Keep a small recall list under memory pressure. Never replace a
      // full-size card snapshot with this reduced list.
      capacity=8;
      ring=static_cast<Entry*>(calloc(capacity,sizeof(Entry)));
      if(!ring)capacity=0;
    }
  }
  reset();clearedOfflineMask=0;
  nextProbe=saveAt=now;
}
static Entry &entry(int i){return ring[(head+i)%capacity];}
int count(){return used;}
int count(Mode mode){
  int n=0;
  for(int i=0;i<used;++i)if(entry(i).mode==uint8_t(mode))++n;
  return n;
}
const char *at(int i){return i>=0 && i<used?entry(i).text:"";}
const char *at(Mode mode,int i){
  if(i<0)return "";
  int seen=0;
  for(int k=0;k<used;++k){
    if(entry(k).mode!=uint8_t(mode))continue;
    if(seen++==i)return entry(k).text;
  }
  return "";
}

static bool sensitiveVerb(const char *word){
  static const char *const deny[]={
    "history","reboot","pin","passwd","password","key","ssh-keygen",
    "save","load","add","secret","token"
  };
  for(auto v:deny)if(!strcasecmp(word,v))return true;
  return false;
}
static bool safeLineChars(Mode mode,const char *line){
  if(!*line || *line==' ' || strchr(line,'@') || strstr(line,"-----"))return false;
  if(mode==Mode::Shell && *line==':')return false;
  for(auto p=line;*p;++p){
    unsigned char c=static_cast<unsigned char>(*p);
    if(c<' ' || c==0x7f)return false;
  }
  return true;
}
// Resolve aliases and mode rules with the same registry as the caller.
// Only local command submissions reach this filter, never key input or output.
static bool eligible(Mode mode,const char *line){
  if(!safeLineChars(mode,line))return false;
  for(auto p=line;*p;++p)if(*p<' ' || *p>'~')return false;
  size_t n=strcspn(line," >");
  char word[16]{};
  if(!n || n>=sizeof word)return false;
  memcpy(word,line,n);
  if(sensitiveVerb(word))return false;
  const CommandSpec *spec=nullptr;
  Origin origin=mode==Mode::Shell?Origin::Shell:Origin::Vi;
  if(!commands.resolve({word,"",origin},spec).ok() || (spec->policy&(NotBuilt|LegacyBlocked)))return false;
  const char *name=spec->name;
  if(sensitiveVerb(name))return false;
  if(!line[n])return true;
  const char *args=line+n;
  while(*args==' ')++args;
  if(strchr(args,'>') && (mode!=Mode::Shell || !(spec->policy&Redirectable)))return false;
  if(mode==Mode::Shell && (spec->policy&Redirectable) && (*args=='>'))return true;
  if(spec->policy&NoArgs)return false;
  if(!strcmp(name,"set") && !strncasecmp(args,"pin",3))return false;
  // Opt in argument-bearing commands. Credential forms, unknown extensions
  // and free-form input do not become persisted by default.
  static const char *const allowed[]={
    "ls","ll","cd","rm","view","source","mkdir","touch","cat","cp","ed","mv",
    "alias","ssh","del","ssh-copy-id","fg","kill","b","ping","scp",
    "hostname","language","sound","set","bt","wifi","uname","man",
    "tree","less","head","tail","df","sha256sum"
  };
  for(auto verb:allowed)if(!strcmp(name,verb))return true;
  return false;
}
// Session-only RAM recall for unknown/typo commands that pass safety filters.
// Never persisted to SD CTH2 and cleared on PIN lock.
static bool volatileEligible(Mode mode,const char *line){
  if(!safeLineChars(mode,line))return false;
  size_t n=strcspn(line," >\t");
  if(!n || n>=24)return false;
  char word[24]{};
  memcpy(word,line,n);
  if(sensitiveVerb(word))return false;
  const char *args=line+n;
  while(*args==' ' || *args=='\t')++args;
  if(!strcasecmp(word,"set") && !strncasecmp(args,"pin",3))return false;
  // If it resolves to a known command that failed eligible() (e.g. sensitive
  // verb or NoArgs with args or disallowed arg form), do not bypass eligible().
  if(n<16){
    const CommandSpec *spec=nullptr;
    Origin origin=mode==Mode::Shell?Origin::Shell:Origin::Vi;
    if(commands.resolve({word,"",origin},spec).ok() && !(spec->policy&(NotBuilt|LegacyBlocked)))
      return false;
  }
  return true;
}
void clearVolatile(){
  if(!ring || !used)return;
  int keep=0;
  for(int i=0;i<used;++i){
    auto &e=entry(i);
    if(!e.persistable)continue;
    if(i!=keep)entry(keep)=e;
    ++keep;
  }
  for(int i=keep;i<used;++i)wipe(&entry(i),sizeof(Entry));
  used=keep;
}
void record(Mode mode,const char *line,Result result,uint32_t now){
  (void)result;
  if(!capacity || !line)return;
  while(*line==' ')++line;
  size_t n=strlen(line);
  while(n && line[n-1]==' ')--n;
  if(!n || n>MaxLine)return;
  char text[MaxLine+1]{};
  memcpy(text,line,n);
  if(!strcmp(at(mode,0),text))return;
  bool persist=eligible(mode,text);
  if(!persist && !volatileEligible(mode,text))return;
  head=(head+capacity-1)%capacity;
  auto &e=entry(0);
  e.owner=persist && loaded && S::isMounted() && epoch==S::generation?attached:0;
  e.mode=uint8_t(mode);
  e.pending=persist;
  e.persistable=persist;
  memcpy(e.text,text,sizeof text);
  if(used<capacity)++used;
  if(persist){dirty=true;saveAt=now+SaveDelay;}
}

static bool same(Target t){
  return S::isMounted() && S::generation==t.generation && S::cardSerial()==t.serial;
}
Target target(){
  uint32_t id=S::ensureMounted()==Error::Ok?S::cardSerial():0;
  return {id,S::generation};
}
static bool removeFile(const char *path,Target t){
  if(!same(t))return false;
  bool dir=false;size_t size=0;
  Error st=S::statPath(path,dir,size);
  if(st==Error::NotFound)return same(t);
  return st==Error::Ok && !dir && same(t) && S::removePath(path,t.generation)==Error::Ok;
}

// CTH2, little-endian checksum, then up to 100 [modeTag 'V'|'S'][line NUL]
// records, newest first. Legacy CTH1 snapshots are reset rather than guessed.
struct Image {
  char data[MaxFile];
  size_t size=8;
  int lines=0;
  bool legacy=false;
  uint32_t checksum()const{
    uint32_t h=2166136261u;
    for(size_t i=8;i<size;i++)h=(h^uint8_t(data[i]))*16777619u;
    return h;
  }
  bool decode(){
    legacy=false;lines=0;
    if(size<8)return false;
    bool isV1=!memcmp(data,"CTH1",4);
    bool isV2=!memcmp(data,"CTH2",4);
    if(!isV1 && !isV2)return false;
    uint32_t h=checksum();
    for(int i=0;i<4;i++)if(uint8_t(data[4+i])!=uint8_t(h>>(8*i)))return false;
    if(isV1){
      // Untracked legacy format: never guess Vi vs Shell ownership.
      legacy=true;size=8;lines=0;
      return true;
    }
    for(size_t pos=8;pos<size;){
      Mode m=Mode::Vi;
      if(!parseTag(data[pos],m) || pos+1>=size)return false;
      const char *line=data+pos+1;
      const char *end=static_cast<const char*>(memchr(line,0,size-pos-1));
      if(!end || end==line || size_t(end-line)>MaxLine || ++lines>int(Capacity))return false;
      for(auto p=line;p<end;p++)if(*p<' ' || *p>'~')return false;
      pos=size_t(end-data)+1;
    }
    return true;
  }
  void restore(uint32_t card){
    int keep=0;
    dirty=false;
    for(int i=0;i<used;++i){
      auto &e=entry(i);
      if(!e.pending && e.persistable)continue;
      if(e.persistable){
        if(!e.owner)e.owner=card;
        if(e.owner==card)dirty=true;
      }
      if(i!=keep)entry(keep)=e;
      ++keep;
    }
    for(int i=keep;i<used;++i)wipe(&entry(i),sizeof(Entry));
    used=keep;
    const char *lastByMode[2]{nullptr,nullptr};
    for(int i=0;i<used;++i)lastByMode[entry(i).mode]=entry(i).text;
    for(size_t pos=8;pos<size && used<capacity;){
      Mode m=Mode::Vi;
      parseTag(data[pos],m);
      const char *line=data+pos+1;
      size_t n=strlen(line)+1;pos+=1+n;
      if(clearedOfflineMask&modeBit(m))continue;
      if(!eligible(m,line))continue;
      if(lastByMode[uint8_t(m)] && !strcmp(lastByMode[uint8_t(m)],line))continue;
      auto &e=entry(used++);
      e.owner=card;e.mode=uint8_t(m);e.pending=false;e.persistable=true;
      memcpy(e.text,line,n);
      lastByMode[uint8_t(m)]=e.text;
    }
  }
  void merge(uint32_t card,uint8_t dropMask=0){
    int added=0;
    size_t prefix=0;
    const char *last[2]{nullptr,nullptr};
    for(int i=0;i<used;++i){
      auto &e=entry(i);
      if(!e.persistable || !e.pending || (e.owner && e.owner!=card))continue;
      if(last[e.mode] && !strcmp(last[e.mode],e.text))continue;
      last[e.mode]=e.text;
      prefix+=1+strlen(e.text)+1;++added;
    }
    size_t end=8,tail=8;
    for(int i=added;i<int(Capacity) && end<size;){
      Mode m=Mode::Vi;
      parseTag(data[end],m);
      const char *line=data+end+1;
      size_t recLen=1+strlen(line)+1;
      uint8_t mi=uint8_t(m);
      if(!(dropMask&(1u<<mi)) && !(clearedOfflineMask&(1u<<mi)) &&
         eligible(m,line) && (!last[mi] || strcmp(last[mi],line))){
        if(end!=tail)memmove(data+tail,data+end,recLen);
        last[mi]=data+tail+1;tail+=recLen;++i;
      }
      end+=recLen;
    }
    memmove(data+8+prefix,data+8,tail-8);
    size=tail+prefix;
    size_t pos=8;
    const char *written[2]{nullptr,nullptr};
    for(int i=0;i<used;++i){
      auto &e=entry(i);
      if(!e.persistable || !e.pending || (e.owner && e.owner!=card))continue;
      if(written[e.mode] && !strcmp(written[e.mode],e.text))continue;
      written[e.mode]=e.text;
      size_t n=strlen(e.text)+1;
      data[pos++]=modeTag(Mode(e.mode));
      memcpy(data+pos,e.text,n);pos+=n;
    }
    memcpy(data,"CTH2",4);
    uint32_t h=checksum();
    for(int i=0;i<4;i++)data[4+i]=char(h>>(8*i));
  }
};

// A reserved .old can exist after power loss between the two FAT renames.
// Never treat a short read, a directory, or a corrupt snapshot as an empty card.
static bool readImage(Image &image,Target t,bool &exists){
  size_t n=0;
  auto read=[&](const char *path){
    return S::readBytes(path,reinterpret_cast<uint8_t*>(image.data),MaxFile,n);
  };
  auto err=read(File);
  bool recover=err==Error::NotFound;
  if(recover)err=read(Old);
  exists=err!=Error::NotFound;
  if(!same(t))return false;
  if(exists){
    image.size=n;
    if(err!=Error::Ok || !image.decode())return false;
    if(recover && S::renamePath(Old,File)!=Error::Ok)return false;
  }
  return same(t);
}
static bool commit(Image &image,Target t,bool exists){
  if(!removeFile(Temp,t) || !removeFile(Old,t))return false;
  S::WriteStream writer{};
  if(!same(t) || S::openWrite(Temp,writer)!=Error::Ok)return false;
  bool ok=same(t) && S::writeChunk(writer,reinterpret_cast<uint8_t*>(image.data),image.size)==Error::Ok;
  if(S::closeWrite(writer,ok)!=Error::Ok || !ok || !same(t))return false;
  if(exists && S::renamePath(File,Old)!=Error::Ok)return false;
  if(!same(t) || S::renamePath(Temp,File)!=Error::Ok){
    if(exists && same(t))S::renamePath(Old,File);
    removeFile(Temp,t);
    return false;
  }
  if(exists)removeFile(Old,t);
  return true;
}

Result clear(Mode mode,Target confirmed){
  Target current=target();
  if(current.serial && (current.serial!=confirmed.serial || current.generation!=confirmed.generation))
    return {Status::Denied,CT_TEXT(TargetChangedRefreshAndRetry)};
  // Remove only the target mode's entries from RAM and wipe vacated slots.
  int keep=0;
  for(int i=0;i<used;++i){
    auto &e=entry(i);
    if(e.mode==uint8_t(mode))continue;
    if(i!=keep)entry(keep)=e;
    ++keep;
  }
  for(int i=keep;i<used;++i)wipe(&entry(i),sizeof(Entry));
  used=keep;
  // An unremoved pre-clear snapshot must not silently reappear on the next poll.
  clearedOfflineMask|=modeBit(mode);
  if(!current.serial)return {Status::Unsaved,CT_TEXT(HistoryRamOnly)};
  bool ok=true;
  bool exists=false;
  void *p=allocate(sizeof(Image));
  if(!p)return {Status::Unsaved,CT_TEXT(HistoryRamOnly)};
  auto *image=new(p) Image;
  if(readImage(*image,current,exists)){
    if(exists){
      image->merge(current.serial,modeBit(mode));
      if(image->size>8)ok=commit(*image,current,true);
      else{
        ok=removeFile(Temp,current);
        ok=removeFile(Old,current) && ok;
        ok=removeFile(File,current) && ok;
      }
    }else{
      ok=removeFile(Temp,current);
      ok=removeFile(Old,current) && ok;
      ok=removeFile(File,current) && ok;
    }
  }else{
    ok=removeFile(Temp,current);
    ok=removeFile(Old,current) && ok;
    ok=removeFile(File,current) && ok;
  }
  wipe(image,sizeof(Image));
  free(image);
  if(!ok)return {Status::Unsaved,CT_TEXT(HistoryRamOnly)};
  clearedOfflineMask&=uint8_t(~modeBit(mode));
  loaded=true;attached=current.serial;epoch=current.generation;
  dirty=false;
  for(int i=0;i<used;++i)if(entry(i).pending && (!entry(i).owner || entry(i).owner==current.serial))dirty=true;
  nextProbe=millis()+ProbeDelay;
  return {};
}

static bool sync(Image &image,Target t,bool due){
  bool exists=false;
  if(!readImage(image,t,exists))return false;
  if(clearedOfflineMask==0x3 && exists)return false;
  image.restore(t.serial);
  loaded=true;attached=t.serial;epoch=t.generation;
  if((dirty || image.legacy) && due){
    image.merge(t.serial,clearedOfflineMask);
    if(image.size>8){
      if(!commit(image,t,exists))return false;
    }else if(exists){
      bool ok=removeFile(Temp,t);
      ok=removeFile(Old,t) && ok;
      ok=removeFile(File,t) && ok;
      if(!ok)return false;
    }
    clearedOfflineMask=0;
    for(int i=0;i<used;++i)if(entry(i).owner==t.serial)entry(i).pending=false;
    dirty=false;
  }
  return true;
}
void poll(uint32_t now){
  if(capacity!=int(Capacity) || int32_t(now-nextProbe)<0)return;
  nextProbe=now+RetryDelay;
  Target t=target();
  if(!t.serial){loaded=false;return;}
  bool due=dirty && int32_t(now-saveAt)>=0;
  if(!loaded || attached!=t.serial || epoch!=t.generation || due){
    void *p=allocate(sizeof(Image));
    if(!p)return;
    auto *image=new(p) Image;
    bool ok=sync(*image,t,due);
    wipe(image,sizeof(Image));
    free(image);
    if(!ok){loaded=false;return;}
  }
  nextProbe=now+ProbeDelay;
}
} // namespace CT::History
