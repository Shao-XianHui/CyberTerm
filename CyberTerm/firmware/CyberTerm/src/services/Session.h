#pragma once
#include "Operation.h"
#include "../../Remote.h"
#include "../../Profiles.h"

namespace CT {
// This state belongs to the main task. The worker is the only libssh owner.
struct Session {
  enum class Step { Idle, Connecting, Verify, Password, Login, Live, Closing };
  Step step=Step::Idle;
  Operation login,closing;
  Status stopReason=Status::Cancelled;
  Profiles::Login pending{};
  bool saved=false,key=false,canSave=false;

  Result start(const char *host,unsigned port,const char *user,const char *alias,
               bool useSaved,bool useKey,uint32_t now){
    if(step!=Step::Idle || Remote::phase()!=Remote::Idle)return {Status::Busy,"SSH busy"};
    if(!Remote::start(host,port,user))return {Status::Failed,"Not enough SSH memory"};
    strlcpy(pending.host,host,sizeof pending.host);
    strlcpy(pending.user,user,sizeof pending.user);
    strlcpy(pending.alias,alias,sizeof pending.alias);
    pending.port=port;
    saved=useSaved;key=useKey;
    step=Step::Connecting;
    return login.begin(now);
  }
  void prompt(Step next){
    step=next;
    login.update(login.serial,Status::Confirm,next==Step::Verify?"Verify host":"Password");
  }
  void authenticating(uint32_t now){
    step=Step::Login;
    login.started=now;
    login.update(login.serial,Status::Pending);
  }
  Result password(const char *text,uint32_t now){
    if(step!=Step::Password || !*text || strlen(text)>=sizeof pending.password)
      return {Status::Denied};
    strlcpy(pending.password,text,sizeof pending.password);
    Remote::authenticate(text);
    authenticating(now);
    return login.result;
  }
  Result acceptHost(uint32_t now){
    if(step!=Step::Verify)return {Status::Denied};
    if(key){
      Profiles::DeviceKey dk{};
      if(!Profiles::readKey(dk))return {Status::Failed,"Device key unavailable"};
      strlcpy(pending.password,Profiles::Login::KeyMarker,sizeof pending.password);
      Remote::authenticateKey(dk.pem);
      authenticating(now);
    }else prompt(Step::Password);
    return login.result;
  }
  // Use the immutable request snapshot, never editable form fields or page state.
  Result checkHost(uint32_t now){
    if(step!=Step::Connecting || Remote::phase()!=Remote::CheckKey)return {Status::Denied};
    const char *finger=Remote::fingerprint();
    int pinned=Profiles::account(pending.host,pending.port,nullptr);
    Profiles::Login known{};
    if(pinned>=0 && (!Profiles::ssh.read(pinned,known) || strcmp(known.finger,finger)))
      return {Status::Denied,"Host key changed. Connection blocked."};
    strlcpy(pending.finger,finger,sizeof pending.finger);
    int i=Profiles::account(pending.host,pending.port,pending.user);
    canSave=Profiles::ready && !Profiles::damaged && (i>=0 || Profiles::ssh.count<Profiles::ssh.capacity);
    if(saved && i>=0){
      if(!Profiles::ssh.read(i,known) || strcmp(known.finger,finger))
        return {Status::Denied,"Host key changed. Connection blocked."};
      key=known.usesKey();
      if(!key){
        prompt(Step::Password);
        return password(known.password,now);
      }
    }
    prompt(Step::Verify);
    return pinned<0?login.result:acceptHost(now);
  }
  bool connected(){
    int i=Profiles::account(pending.host,pending.port,pending.user);
    Profiles::Login old{};
    bool unchanged=i==0 && Profiles::ssh.read(0,old) && !strcmp(old.password,pending.password)
                   && !strcmp(old.alias,pending.alias);
    bool saveFailed=!unchanged && !Profiles::ssh.put(i,pending);
    step=Step::Live;
    login.update(login.serial,saveFailed?Status::Unsaved:Status::Ok,
                 saveFailed?"Account not saved":nullptr);
    Profiles::wipe(&pending,sizeof pending);
    return !saveFailed;
  }
  Result cancel(Status reason,uint32_t now){
    if(step==Step::Closing)return closing.result;
    if(step==Step::Idle && Remote::phase()==Remote::Idle)return {Status::Cancelled};
    stopReason=reason;
    step=Step::Closing;
    Profiles::wipe(&pending,sizeof pending);
    Remote::cancel();
    return closing.begin(now);
  }
  const char *finish(){
    // Never free queues or start a replacement worker until Finished.
    if(Remote::phase()!=Remote::Finished)return "SSH busy";
    const char *message=Remote::finish();
    bool stopped=step==Step::Closing;
    if(stopped && stopReason==Status::Timeout)message="SSH timed out";
    login.update(login.serial,stopped?stopReason:Status::Failed,message);
    closing.update(closing.serial,Status::Ok);
    Profiles::wipe(&pending,sizeof pending);
    step=Step::Idle;
    return message;
  }
};
}
