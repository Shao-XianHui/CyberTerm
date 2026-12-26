#pragma once
#include "Operation.h"
#include "../../Remote.h"
#include "../../Profiles.h"

namespace CT {
// Per-session state owned by the main task. The Remote workers own libssh objects.
struct Session {
  enum class Step { Idle, Connecting, Verify, Password, Login, Live, Closing };
  Step step=Step::Idle;
  int remoteId=-1;
  Operation login,closing;
  Status stopReason=Status::Cancelled;
  Profiles::Login pending{};
  int parent=0;
  bool allowUpdate=true;
  bool saved=false,key=false,canSave=false;

  bool isIdle() const {return step==Step::Idle && remoteId<0;}
  bool isLive() const {return step==Step::Live && remoteId>=0;}

  Result start(const char *host,unsigned port,const char *user,const char *alias,
               bool useSaved,bool useKey,uint32_t now){
    if(step!=Step::Idle || remoteId>=0)return {Status::Busy,CT_TEXT(SshBusy)};
    int id=Remote::start(host,port,user);
    if(id<0)return {Status::Failed,CT_TEXT(NotEnoughSshMemory)};
    remoteId=id;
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
    login.update(login.serial,Status::Confirm,next==Step::Verify?CT_TEXT(VerifyHost):CT_TEXT(Password));
  }
  void authenticating(uint32_t now){
    step=Step::Login;
    login.started=now;
    login.update(login.serial,Status::Pending);
  }
  Result password(const char *text,uint32_t now){
    if(step!=Step::Password || remoteId<0 || !*text || strlen(text)>=sizeof pending.password)
      return {Status::Denied};
    strlcpy(pending.password,text,sizeof pending.password);
    Remote::authenticate(remoteId,text);
    authenticating(now);
    return login.result;
  }
  Result acceptHost(uint32_t now){
    if(step!=Step::Verify || remoteId<0)return {Status::Denied};
    if(key){
      Profiles::DeviceKey dk{};
      if(!Profiles::readKey(dk))return {Status::Failed,CT_TEXT(DeviceKeyUnavailable)};
      strlcpy(pending.password,Profiles::Login::KeyMarker,sizeof pending.password);
      Remote::authenticateKey(remoteId,dk.pem);
      authenticating(now);
    }else prompt(Step::Password);
    return login.result;
  }
  // Use the immutable request snapshot, never editable form fields or page state.
  Result checkHost(uint32_t now){
    if(step!=Step::Connecting || remoteId<0 || Remote::phase(remoteId)!=Remote::CheckKey)
      return {Status::Denied};
    const char *finger=Remote::fingerprint(remoteId);
    int pinned=Profiles::account(pending.host,pending.port,nullptr);
    Profiles::Login known{};
    if(pinned>=0 && (!Profiles::ssh.read(pinned,known) || strcmp(known.finger,finger)))
      return {Status::Denied,CT_TEXT(HostKeyChangedConnectionBlocked)};
    strlcpy(pending.finger,finger,sizeof pending.finger);
    int i=Profiles::account(pending.host,pending.port,pending.user);
    canSave=allowUpdate && !Tree::damaged && Profiles::ready && !Profiles::damaged && (i>=0 || Profiles::ssh.count<Profiles::ssh.capacity);
    if(saved && i>=0){
      if(!Profiles::ssh.read(i,known) || strcmp(known.finger,finger))
        return {Status::Denied,CT_TEXT(HostKeyChangedConnectionBlocked)};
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
    bool unchanged=i>=0 && (i==0 || !allowUpdate) && Profiles::ssh.read(i,old) && !strcmp(old.password,pending.password)
                   && !strcmp(old.alias,pending.alias);
    bool saveFailed=!unchanged && (!canSave || !Profiles::ssh.put(i,pending,i<0?parent:-1));
    step=Step::Live;
    login.update(login.serial,saveFailed?Status::Unsaved:Status::Ok,
                 saveFailed?CT_TEXT(AccountNotSaved):nullptr);
    Profiles::wipe(&pending,sizeof pending);
    return !saveFailed;
  }
  Result cancel(Status reason,uint32_t now){
    if(step==Step::Closing)return closing.result;
    if(step==Step::Idle && remoteId<0)return {Status::Cancelled};
    stopReason=reason;
    step=Step::Closing;
    Profiles::wipe(&pending,sizeof pending);
    if(remoteId>=0)Remote::cancel(remoteId);
    return closing.begin(now);
  }
  const char *finish(){
    // Never free queues or start a replacement worker until Finished.
    if(remoteId<0 || Remote::phase(remoteId)!=Remote::Finished)return CT_TEXT(SshBusy);
    const char *message=Remote::finish(remoteId);
    remoteId=-1;
    bool stopped=step==Step::Closing;
    if(stopped && stopReason==Status::Timeout)message=CT_TEXT(SshTimedOut);
    login.update(login.serial,stopped?stopReason:Status::Failed,message);
    closing.update(closing.serial,Status::Ok);
    Profiles::wipe(&pending,sizeof pending);
    step=Step::Idle;
    return message;
  }
};
}
