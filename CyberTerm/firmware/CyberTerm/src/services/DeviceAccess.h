#pragma once
#include "Vfs.h"
#include "SharedWire.h"

// The adapter is selected by the reviewed board catalog. Only the offline
// command runner currently supplies endpoints. No fallback to raw GPIO or CDC.
#ifdef CT_EXTERNAL_ENDPOINTS
namespace CT::Devices {
namespace S=Storage;
using Error=S::Error;
inline const char *label(const char *en,const char *zh){
  return I18n::language()==I18n::Language::English?en:zh;
}
inline char message[160];
inline Result denied(){return {Status::Denied,CT_TEXT(ReadOnlyNode)};}
inline Result busy(){return {Status::Busy,label("Device busy","设备正忙")};}
inline Result changed(){return {Status::Failed,CT_TEXT(TargetChangedRefreshAndRetry)};}
inline Result unknown(){
  return {Status::Failed,label("State unknown. Device disabled","状态未知，设备已停用")};
}

// Only the launcher owns leases. Audio and the environmental sensor also
// take SharedWire::Guard for the wire transaction itself.
struct Lease {const Endpoint *node=nullptr;uint32_t serial=0;};
struct Resources {
  uint8_t active=0,isolated=0;
  uint32_t next=0;
  uint32_t owners[5]{};
  bool valid(Lease ticket) const {
    return ticket.node && lookup(ticket.node->name)==ticket.node && ticket.serial && owners[unsigned(ticket.node->direction)]==ticket.serial;
  }
  bool release(Lease &t){
    if(!valid(t))return false;
    auto &e=*t.node;
    bool safe=adapter.restore(e.direction);
    if(!safe)isolated|=e.group;
    active&=~e.group;
    owners[unsigned(e.direction)]=0;t={};
    return safe;
  }
  Result acquire(const Endpoint &e,Lease &t){
    if(lookup(e.name)!=&e)return denied();
    if(t.node || (active|adapter.unavailable)&e.group)return busy();
    if(isolated&e.group || next==UINT32_MAX)return unknown();
    // Check every signal and controller before taking the group as a unit.
    active|=e.group;
    owners[unsigned(e.direction)]=++next;
    t={&e,next};
    if(!adapter.start(e.direction))
      return release(t)?Result{Status::Failed,CT_TEXT(Failed)}:unknown();
    return {};
  }
};
inline Resources resources;
inline Lease output;
inline uint32_t outputGeneration;
inline Result stopOutput(){
  if(output.node && !resources.release(output))return unknown();
  return {};
}

inline bool validValue(const uint8_t *p,size_t n){
  return n && (*p=='0' || *p=='1') &&
         (n==1 || (n==2 && p[1]=='\n') || (n==3 && p[1]=='\r' && p[2]=='\n'));
}
inline Result sample(const Endpoint &e,bool authorized){
  if(!authorized || (e.direction!=Port::Input && e.direction!=Port::Snapshot))return denied();
  if(e.direction==Port::Input){
    Lease ticket;
    auto r=resources.acquire(e,ticket);
    if(!r.ok())return r;
    int value=adapter.sampleInput();
    if(!resources.release(ticket))return unknown();
    if(value!=0 && value!=1)return {Status::Failed,CT_TEXT(Failed)};
    return {Status::Ok,value?"1":"0"};
  }
  // Only the synthetic device ID is registered. No address scanning or writes.
  if(!adapter.approved(e.limit) || !e.limit || e.limit>16)return denied();
  uint8_t bytes[16]{};
  Status status;
  {
    SharedWire::Guard bus;
    if(!bus)return busy();
    Lease ticket;
    auto r=resources.acquire(e,ticket);
    if(!r.ok())return r;
    status=adapter.snapshot(bytes,e.limit,20);
    if(adapter.uncertain)resources.isolated|=e.group;
    if(!resources.release(ticket) || adapter.uncertain)return unknown();
  }
  if(status==Status::Timeout)return {status,label("I2C timeout","I2C 超时")};
  if(status!=Status::Ok)return {status,adapter.nack?label("No response","无响应"):label("Short read","读取不全")};
  for(unsigned i=0;i<e.limit;i++)
    snprintf(message+3*i,4,i+1==e.limit?"%02X":"%02X ",unsigned(bytes[i]));
  return {Status::Ok,message};
}

struct Transfer {
  const Endpoint *node=nullptr;
  Lease port{};
  char path[S::MaxPath]{};
  S::WriteStream temp{};
  bool ownsTemp=false,waiting=true,pc=false;
  uint32_t generation=0,serial=0,device=0,start=0,last=0;
  uint64_t stamp=0;
  uint8_t data[256]{};
  size_t size=0;
  unsigned done=0;
  bool rx() const {return node->direction==Port::Receive;}
  bool sameCard() const {
    return S::ensureMounted()==Error::Ok && S::sameMedium(generation,serial);
  }
  bool current(bool allowed,bool fromPc) const {
    return allowed && pc==fromPc && device==adapter.generation && sameCard();
  }
  bool vacant() const {
    bool dir;size_t n;
    return S::statPath(path,dir,n)==Error::NotFound && Objects::checkParent(path)==Error::Ok;
  }
  Result prepare(const Endpoint &e,const char *file,bool fromPc){
    if(lookup(e.name)!=&e || (e.direction!=Port::Output && e.direction!=Port::Transmit &&
       e.direction!=Port::Receive))return denied();
    node=&e;pc=fromPc;device=adapter.generation;
    if(!*file || S::isProtectedPath(file) || !strcasecmp(file,"cyberterm"))return denied();
    if(resources.isolated&e.group)return unknown();
    if((adapter.unavailable&e.group) || ((resources.active&e.group) && output.node!=node))return busy();
    strlcpy(path,file,sizeof path);
    auto err=S::ensureMounted();
    if(err!=Error::Ok)return Objects::result(err);
    generation=S::generation;serial=S::cardSerial();
    if(rx()){
      if(!vacant())return denied();
      char name[S::MaxPath];
      if(!S::tempName(path,"tmp",name))return Objects::result(Error::InvalidPath);
      err=S::openWrite(name,temp);
      if(err!=Error::Ok)return Objects::result(err);
      ownsTemp=true;
      snprintf(message,sizeof message,label("/dev/%s RX <=256 B 115200 8N1. Consume? y/Esc",
                                            "/dev/%s 接收最多 256 B 115200 8N1，取走数据？y/Esc"),e.name);
    }else{
      bool dir=false;
      err=S::statPath(path,dir,size,&stamp);
      if(err!=Error::Ok)return Objects::result(err);
      if(dir || !size || size>e.limit)return {Status::Invalid,CT_TEXT(UsageCp)};
      size_t got=0;
      err=S::readBytes(path,data,e.limit,got);
      if(err!=Error::Ok || got!=size || !sameCard())return changed();
      if(e.direction==Port::Output){
        if(!validValue(data,size))return {Status::Invalid,label("Expected 0 or 1","只允许 0 或 1")};
        snprintf(message,sizeof message,label("/dev/%s = %c until leaving B6. Apply? y/Esc",
                                              "/dev/%s = %c，离开 B6 时释放。确认？y/Esc"),e.name,data[0]);
      }else{
        snprintf(message,sizeof message,label("/dev/%s TX %u B 115200 8N1. Send once? y/Esc",
                                              "/dev/%s 发送 %u B 115200 8N1，仅一次。确认？y/Esc"),e.name,unsigned(size));
      }
    }
    return {Status::Confirm,message};
  }
  Result confirm(bool allowed,bool fromPc,uint32_t now){
    if(!waiting)return busy();
    if(!current(allowed,fromPc))return changed();
    if(adapter.unavailable&node->group)return busy();
    if(rx()){
      if(!vacant())return changed();
    }else{
      uint8_t check[256];size_t n,got;uint64_t nowStamp;bool dir;
      if(S::statPath(path,dir,n,&nowStamp)!=Error::Ok || dir || n!=size || stamp!=nowStamp ||
         S::readBytes(path,check,node->limit,got)!=Error::Ok || got!=size ||
         memcmp(data,check,size) || !sameCard())return changed();
    }
    waiting=false;
    if(node->direction==Port::Output){
      if(!output.node){
        auto r=resources.acquire(*node,output);
        if(!r.ok())return r;
        outputGeneration=device;
      }
      if(outputGeneration!=device || !adapter.writeValue(data[0]-'0')){
        auto r=stopOutput();
        return r.ok()?changed():r;
      }
      return {};
    }
    auto r=resources.acquire(*node,port);
    if(!r.ok())return r;
    start=last=now;
    return {Status::Pending,label("UART active. Esc cancels","UART 运行中，Esc 取消")};
  }
  Result step(uint32_t now){
    if(!resources.valid(port))return changed();
    if(now-start>=5000)return {Status::Timeout};
    if(!rx()){
      if(adapter.failWrite)return {Status::Failed};
      if(done<size){
        unsigned n=unsigned(size)-done;
        done+=adapter.send(data+done,n>32?32:n);
      }
      return done==size && adapter.drained==size?Result{}:Result{Status::Pending};
    }
    if(adapter.overflow || adapter.failRead)return {Status::Failed};
    if(!done && now-start>=2000)return {Status::Timeout};
    if(done && now-last>=100)return {};
    unsigned room=unsigned(sizeof data)-done;
    unsigned count=adapter.receive(data+done,room>32?32:room);
    if(count){last=now;done+=count;}
    return done==sizeof data?Result{}:Result{Status::Pending};
  }
  Result finish(Result r){
    bool running=port.node;
    unsigned drained=running && !rx()?adapter.drained:0;
    if(running && !resources.release(port))r=unknown();
    if(ownsTemp){
      // Never unlink a path on a replacement card. An inaccessible temporary
      // remains protected under the old card's transaction namespace.
      bool same=sameCard();
      if(!same || !vacant())r=changed();
      if(r.ok() && S::writeChunk(temp,data,done)!=Error::Ok)r={Status::Failed};
      bool commit=r.ok();
      auto close=S::closeWrite(temp,commit);
      if(close!=Error::Ok)r={Status::Failed};
      if(r.ok() && (!sameCard() || !vacant() || S::renamePath(temp.path,path)!=Error::Ok))
        r=changed();
      if(commit && !r.ok() && sameCard())S::removePath(temp.path,generation);
      ownsTemp=false;
    }
    if(running){
      auto state=r.ok()?label("OK","完成"):r.status==Status::Timeout?label("Timeout","超时"):
                 r.status==Status::Cancelled?CT_TEXT(Cancelled):CT_TEXT(Failed);
      if(resources.isolated&node->group)state=unknown().message;
      if(rx())snprintf(message,sizeof message,label("%s RX consumed %u B%s","%s 已接收 %u B%s"),
                       state,done,done==256?label(" (limit)","（上限）"):"");
      else snprintf(message,sizeof message,label("%s TX submitted %u B, drained %u B","%s 已提交 %u B，已发出 %u B"),
                    state,done,drained);
      if(rx() || !r.ok())r.message=message;
    }
    return r;
  }
};
}
#endif
