#pragma once
#include <deque>
// Controlled by one process per test. The real libssh backend runs in SshTest.
const char *keyboardStatus(){return "ready";}
const char *keyboardName(){return "fixture";}
uint32_t keyboardReportAt(){return micros();}
bool keyboardReady(){return true;}
bool keyboardReconnect(){return true;}
bool keyboardForget(){return true;}
void keyboardShareRadio(bool){}
unsigned keyboardIntervalUs(){return 7500;}
namespace Remote {
struct FakeSlot {
  Phase state=Idle;
  std::deque<char> rx,tx;
  std::string finger="SHA256:0123456789012345678901234567890123456789012";
  const char *finishMsg="Disconnected";
};
FakeSlot fakeSlots[MaxSessions];
Phase current=Idle; // mirrors slot 0 for existing single-session tests
int lastId=0;
int starts=0,cancels=0,finishes=0;

inline void syncMirror(){
  if(fakeSlots[0].state!=current && current!=Idle)fakeSlots[0].state=current;
  else if(current==Idle && fakeSlots[0].state==Finished)current=Finished;
}
Phase phase(int id){
  if(id<0 || id>=MaxSessions)return Idle;
  if(id==0 && current!=Idle && fakeSlots[0].state!=current)fakeSlots[0].state=current;
  return fakeSlots[id].state;
}
bool anyActive(){
  for(int i=0;i<MaxSessions;++i)if(phase(i)!=Idle)return true;
  return false;
}
unsigned stackSpare(){return 0;}
unsigned ptyMs(int){return 0;}
void markKey(int){}
bool sample(int,Sample&){return false;}
int start(const char*,unsigned,const char*){
  for(int i=0;i<MaxSessions;++i){
    if(fakeSlots[i].state==Idle){
      fakeSlots[i]=FakeSlot{};
      fakeSlots[i].state=Connecting;
      if(i==0)current=Connecting;
      lastId=i;
      ++starts;
      return i;
    }
  }
  return -1;
}
const char *fingerprint(int id){
  if(id<0 || id>=MaxSessions)return "";
  return fakeSlots[id].finger.c_str();
}
const char *fingerprint(){return fakeSlots[0].finger.c_str();}
void authenticate(int id,const char*){
  if(id>=0 && id<MaxSessions){
    fakeSlots[id].state=SigningIn;
    if(id==0)current=SigningIn;
  }
}
void authenticateKey(int id,const char*){
  if(id>=0 && id<MaxSessions){
    fakeSlots[id].state=SigningIn;
    if(id==0)current=SigningIn;
  }
}
bool fakeKeyGenOk=true;
unsigned fakeKeyGenCount=0;
bool generateKey(char *pem,size_t pemLen,char *pub,size_t pubLen,char *fingerOut,size_t fingerLen){
  if(!fakeKeyGenOk)return false;
  ++fakeKeyGenCount;
  snprintf(pem,pemLen,"FAKE-PEM-%u",fakeKeyGenCount);
  snprintf(pub,pubLen,"ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIFakeKey%04u cyberterm",fakeKeyGenCount);
  snprintf(fingerOut,fingerLen,"SHA256:FakeFingerprint0000000000000000000000000%03u",fakeKeyGenCount);
  return true;
}
void cancel(int id){
  if(id>=0 && id<MaxSessions)++cancels;
}
void setKeepaliveMs(uint32_t){}
size_t receive(int id,void *buf,size_t len){
  if(id<0 || id>=MaxSessions)return 0;
  auto &q=fakeSlots[id].rx;
  size_t n=0;
  char *out=static_cast<char*>(buf);
  while(n<len && !q.empty()){out[n++]=q.front();q.pop_front();}
  return n;
}
size_t writable(int){return 256;}
size_t send(int id,const void *buf,size_t n){
  if(id>=0 && id<MaxSessions){
    const char *p=static_cast<const char*>(buf);
    fakeSlots[id].tx.insert(fakeSlots[id].tx.end(),p,p+n);
  }
  return n;
}
const char *finish(int id){
  assert(id>=0 && id<MaxSessions && phase(id)==Finished);
  ++finishes;
  const char *msg=fakeSlots[id].finishMsg;
  fakeSlots[id]=FakeSlot{};
  if(id==0)current=Idle;
  return msg;
}
inline void pushRx(int id,const char *s){
  if(id<0 || id>=MaxSessions || !s)return;
  while(*s)fakeSlots[id].rx.push_back(*s++);
}
}
