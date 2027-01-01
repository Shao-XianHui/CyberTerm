#pragma once
#include "../modules/Applications.h"
#include "../command/Engine.h"

namespace CT::Buffers {
using Apps::Type;
struct Ref {
  Type type=Type::Count;
  uint8_t id=0;
  uint32_t generation=0;
  constexpr bool operator==(Ref other) const {
    return type==other.type && id==other.id && generation==other.generation;
  }
};
enum class Phase : uint8_t { Empty, Preparing, Ready, Releasing };

// Policy is evaluated at the point of use, including after asynchronous work.
// The caller derives it from Context and the current exclusive input owner.
struct Access {
  bool locked, busy;
  uint8_t blocked; // bit (public id - 1), e.g. a disabled USB endpoint
  Status check(unsigned id) const {
    if(locked)return Status::Denied;
    if(busy)return Status::Busy;
    if(!id || id>8)return Status::Invalid;
    return blocked&(1u<<(id-1))?Status::Denied:Status::Ok;
  }
};

// Serial owner: main loop. The application owns its heavy resources.
// Launcher owns the single live window.
class Window {
 public:
  static constexpr uint8_t Capacity=8;
  static constexpr uint8_t Desktop=Apps::find(Type::Desktop)->first;
  Window(){
    auto &root=slots[Desktop-1];
    root.phase=Phase::Ready;
    root.generation=1;
    current=lookup(Desktop);
  }
  Window(const Window&)=delete;
  Window& operator=(const Window&)=delete;

  Ref front() const {return current;}
  Ref alternate() const {return previous;}
  Ref lookup(unsigned id) const {
    auto def=owner(id);
    if(!def || slots[id-1].phase!=Phase::Ready)return {};
    return {def->type,uint8_t(id),slots[id-1].generation};
  }
  bool matches(Ref r,Phase phase) const {
    auto def=owner(r.id);
    return def && def->type==r.type && r.generation && phase!=Phase::Empty &&
           slots[r.id-1].generation==r.generation && slots[r.id-1].phase==phase;
  }

  // Reserve an exact slot. An existing singleton must be resumed via lookup.
  Status reserve(Type type,unsigned id,Access policy,Ref &ticket){
    auto def=owner(id);
    if(!def || def->type!=type)return Status::Invalid;
    auto status=policy.check(id);
    if(status!=Status::Ok)return status;
    auto &slot=slots[id-1];
    if(slot.phase!=Phase::Empty)return Status::Busy;
    if(slot.generation==UINT32_MAX)return Status::Failed; // never revive a stale ticket
    slot.phase=Phase::Preparing;
    ticket={type,uint8_t(id),++slot.generation};
    return Status::Pending;
  }

  // A rejected commit leaves the reservation private. The owner must abort
  // it after unwinding only the resources acquired by this attempt.
  Status commit(Ref ticket,Ref source,Access policy){
    if(!matches(ticket,Phase::Preparing) || !(source==current))return Status::Failed;
    auto status=policy.check(ticket.id);
    if(status!=Status::Ok)return status;
    slots[ticket.id-1].phase=Phase::Ready;
    focus(ticket);
    return Status::Ok;
  }
  bool abort(Ref ticket){
    if(!matches(ticket,Phase::Preparing))return false;
    slots[ticket.id-1].phase=Phase::Empty;
    return true;
  }
  Status select(Ref target,Access policy){
    auto status=policy.check(target.id);
    if(status!=Status::Ok)return status;
    if(!matches(target,Phase::Ready))return Status::Failed;
    focus(target);
    return Status::Ok;
  }
  Status toggle(Access policy){
    return previous.id?select(previous,policy):Status::Failed;
  }
  // Preview the next eligible target. Launcher must restore its application
  // before publishing focus, so a failed restore never consumes alternate().
  Ref neighbor(int direction,Access policy) const {
    if(direction!=1 && direction!=-1)return {};
    for(int step=1;step<=Capacity;++step){
      unsigned id=(current.id-1+Capacity+direction*step)%Capacity+1;
      auto candidate=lookup(id);
      if(candidate.id && policy.check(id)==Status::Ok)return candidate;
    }
    return {};
  }
  Status cycle(int direction,Access policy){
    if(direction!=1 && direction!=-1)return Status::Invalid;
    if(policy.locked)return Status::Denied;
    if(policy.busy)return Status::Busy;
    auto ref=neighbor(direction,policy);
    return ref.id?select(ref,policy):Status::Ok;
  }

  // The caller confirms a specific Ref (and SessionRequest for SSH) before
  // calling close. Natural disconnection must still invalidate it under lock.
  Status close(Ref target,Ref back,Access policy){
    auto status=policy.check(target.id);
    if(status!=Status::Ok)return status;
    return retire(target,back,policy);
  }
  Status disconnected(Ref target){
    if(target.type!=Type::Ssh)return Status::Invalid;
    return retire(target,{},Access{false,false,0});
  }
  bool released(Ref ticket){
    if(!matches(ticket,Phase::Releasing))return false;
    slots[ticket.id-1].phase=Phase::Empty;
    return true;
  }

 private:
  struct Slot { uint32_t generation=0; Phase phase=Phase::Empty; };
  Slot slots[Capacity]{};
  Ref current{},previous{};
  static const Apps::Definition *owner(unsigned id){
    for(auto &def:Apps::definitions)if(def.contains(id))return &def;
    return nullptr;
  }
  void focus(Ref target){
    if(current==target)return;
    previous=current;
    current=target;
  }
  Status retire(Ref target,Ref back,Access policy){
    if(target.id==Desktop)return Status::Denied;
    if(!matches(target,Phase::Ready))return Status::Failed;
    slots[target.id-1].phase=Phase::Releasing;
    if(current==target){
      bool safe=back.type==Type::Desktop || back.type==Type::Shell || back.type==Type::Settings;
      current=safe && matches(back,Phase::Ready) && policy.check(back.id)==Status::Ok
              ?back:lookup(Desktop);
    }
    if(previous==target || previous==current)previous={};
    return Status::Pending;
  }
};
}
