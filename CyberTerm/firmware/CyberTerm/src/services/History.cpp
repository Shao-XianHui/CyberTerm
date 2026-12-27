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

// Entries are newest first. Uncommitted lines survive a remount. Never copy
// another card's snapshot or pending batch to the newly attached medium.
struct Entry {
  uint32_t owner;
  bool pending;
  char text[MaxLine+1];
};
static Entry *ring;
static int capacity,head,used;
static uint32_t attached,epoch,nextProbe,saveAt;
static bool loaded,dirty,clearedOffline;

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
  reset();clearedOffline=false;
  nextProbe=saveAt=now;
}
int count(){return used;}
static Entry &entry(int i){return ring[(head+i)%capacity];}
const char *at(int i){return i>=0 && i<used?entry(i).text:"";}

// Resolve aliases and unique prefixes with the same registry as the caller.
// Only local command submissions reach this filter, never key input or output.
static bool eligible(const char *line){
  if(!*line || *line==' ' || strchr(line,'@') || strstr(line,"-----"))return false;
  for(auto p=line;*p;++p)if(*p<' ' || *p>'~')return false;
  if(!strcmp(line,"exit") || !strcmp(line,"cls") || !strcmp(line,"clear"))return true;
  size_t n=strcspn(line," ");
  char word[16]{};
  if(!n || n>=sizeof word)return false;
  memcpy(word,line,n);
  const CommandSpec *spec=nullptr;
  if(!commands.resolve({word,"",Origin::Shell},spec).ok())return false;
  const char *name=spec->name;
  if(!strcmp(name,"history") || !strcmp(name,"reboot") || !strcmp(name,"pin") || !strcmp(name,"key") ||
     !strcmp(name,"ssh-keygen") || !strcmp(name,"save") || !strcmp(name,"load") ||
     !strcmp(name,"add"))return false;
  if(!line[n])return true;
  if(spec->policy&NoArgs)return false;
  // Opt in argument-bearing commands. Credential forms, unknown extensions
  // and free-form input do not become recallable by default.
  static const char *const allowed[]={
    "ls","cd","rm","sd","view","source","mkdir","touch","cat","cp","ed","sdrm","mv",
    "alias","ssh","del","ssh-copy-id","fg","kill","b","ping","scp",
    "hostname","language","sound","set","bt","wifi","uname"
  };
  for(auto verb:allowed)if(!strcmp(name,verb))return true;
  return false;
}
void record(const char *line,Result result,uint32_t now){
  if(!capacity || !line || (result.status!=Status::Ok && result.status!=Status::Pending &&
       result.status!=Status::Confirm && result.status!=Status::Unsaved))return;
  while(*line==' ')++line;
  size_t n=strlen(line);
  while(n && line[n-1]==' ')--n;
  if(!n || n>MaxLine)return;
  char text[MaxLine+1]{};
  memcpy(text,line,n);
  if(!strcmp(at(0),text) || !eligible(text))return;
  head=(head+capacity-1)%capacity;
  auto &e=entry(0);
  e.owner=loaded && S::isMounted() && epoch==S::generation?attached:0;
  e.pending=true;
  memcpy(e.text,text,sizeof text);
  if(used<capacity)++used;
  dirty=true;saveAt=now+SaveDelay;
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
Result clear(Target confirmed){
  Target current=target();
  if(current.serial && (current.serial!=confirmed.serial || current.generation!=confirmed.generation))
    return {Status::Denied,CT_TEXT(TargetChangedRefreshAndRetry)};
  reset();
  // An unremoved pre-clear snapshot must not silently reappear on the next poll.
  clearedOffline=true;
  if(!current.serial)return {Status::Unsaved,CT_TEXT(HistoryRamOnly)};
  bool ok=removeFile(Temp,current);
  ok=removeFile(Old,current) && ok;
  ok=removeFile(File,current) && ok;
  if(!ok)return {Status::Unsaved,CT_TEXT(HistoryRamOnly)};
  clearedOffline=false;
  loaded=true;attached=current.serial;epoch=current.generation;
  nextProbe=millis()+ProbeDelay;
  return {};
}

// CTH1, little-endian checksum, then up to 100 NUL-terminated lines, newest
// first. The checksum detects corruption only. Card contents never execute.
struct Image {
  char data[MaxFile];
  size_t size=8;
  int lines=0;
  uint32_t checksum()const{
    uint32_t h=2166136261u;
    for(size_t i=8;i<size;i++)h=(h^uint8_t(data[i]))*16777619u;
    return h;
  }
  bool decode(){
    if(size<8 || memcmp(data,"CTH1",4))return false;
    uint32_t h=checksum();
    for(int i=0;i<4;i++)if(uint8_t(data[4+i])!=uint8_t(h>>(8*i)))return false;
    for(size_t pos=8;pos<size;){
      const char *line=data+pos;
      const char *end=static_cast<const char*>(memchr(line,0,size-pos));
      if(!end || end==line || size_t(end-line)>MaxLine || ++lines>int(Capacity))return false;
      for(auto p=line;p<end;p++)if(*p<' ' || *p>'~')return false;
      pos+=size_t(end-line)+1;
    }
    return true;
  }
  void restore(uint32_t card){
    // Compact in logical order, including when the head has wrapped.
    int keep=0;
    dirty=false;
    for(int i=0;i<used;++i){
      auto &e=entry(i);
      if(!e.pending)continue;
      if(!e.owner)e.owner=card;
      if(e.owner==card)dirty=true;
      if(i!=keep)entry(keep)=e;
      ++keep;
    }
    for(int i=keep;i<used;++i)wipe(&entry(i),sizeof(Entry));
    used=keep;
    for(size_t pos=8;pos<size && used<capacity;){
      const char *line=data+pos;
      size_t n=strlen(line)+1;pos+=n;
      if(!eligible(line) || !strcmp(at(used-1),line))continue;
      auto &e=entry(used++);
      e.owner=card;e.pending=false;
      memcpy(e.text,line,n);
    }
  }
  void merge(uint32_t card){
    // Keep the complete on-card suffix even if some RAM slots belong to
    // pending changes for a different card.
    int added=0;
    size_t prefix=0;
    const char *last=nullptr;
    for(int i=0;i<used;++i){
      auto &e=entry(i);
      if(!e.pending || (e.owner && e.owner!=card))continue;
      if(last && !strcmp(last,e.text))continue;
      last=e.text;
      prefix+=strlen(last)+1;++added;
    }
    size_t end=8,tail=8;
    for(int i=added;i<int(Capacity) && end<size;){
      const char *line=data+end;
      size_t n=strlen(line)+1;
      if(eligible(line) && (!last || strcmp(last,line))){
        // Compact filtered records before reserving space for the batch.
        if(end!=tail)memmove(data+tail,line,n);
        last=data+tail;tail+=n;++i;
      }
      end+=n;
    }
    memmove(data+8+prefix,data+8,tail-8);
    size=tail+prefix;
    size_t pos=8;
    last=nullptr;
    for(int i=0;i<used;++i){
      auto &e=entry(i);
      if(!e.pending || (e.owner && e.owner!=card) || (last && !strcmp(last,e.text)))continue;
      last=e.text;size_t n=strlen(last)+1;
      memcpy(data+pos,last,n);pos+=n;
    }
    memcpy(data,"CTH1",4);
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
    if(err!=Error::Ok || !image.decode() || clearedOffline)return false;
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
  // A leftover .old is also removed on explicit clear or the next save.
  if(exists)removeFile(Old,t);
  return true;
}
static bool sync(Image &image,Target t,bool due){
  bool exists=false;
  if(!readImage(image,t,exists))return false;
  image.restore(t.serial);
  loaded=true;attached=t.serial;epoch=t.generation;
  if(dirty && due){
    image.merge(t.serial);
    if(!commit(image,t,exists))return false;
    clearedOffline=false;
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
