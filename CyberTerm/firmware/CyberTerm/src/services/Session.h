#pragma once
#include "Operation.h"
#include "../../Remote.h"
#include "../../Profiles.h"

namespace CT {
// Per-session state owned by the main task. The Remote workers own libssh objects.
struct Session {
  enum class Source { Form, Saved, Temporary };
  Source source=Source::Form;
  bool temporary() const {return source==Source::Temporary;}
  enum class Step { Idle, Connecting, Verify, Password, Login, Live, Closing };
  Step step=Step::Idle;
  int remoteId=-1;
  Operation login,closing;
  Status stopReason=Status::Cancelled;
  Profiles::Login pending{};
  int parent=0,target=Tree::Missing;
  int accountIndex()const{
    if(temporary())return -1;
    if(target!=Tree::Missing)return Tree::accountIndex(target);
    return Profiles::selected(pending.alias,pending.host,pending.port,pending.user);
  }
  bool allowUpdate=true;
  bool key=false,canSave=false;

  bool isIdle() const {return step==Step::Idle && remoteId<0;}
  bool isLive() const {return step==Step::Live && remoteId>=0;}

  Result start(const Profiles::Login &endpoint,Source origin,uint32_t now){
    if(step!=Step::Idle || remoteId>=0)return {Status::Busy,CT_TEXT(SshBusy)};
    int id=Remote::start(endpoint.host,endpoint.port,endpoint.user);
    if(id<0)return {Status::Failed,CT_TEXT(NotEnoughSshMemory)};
    remoteId=id;
    target=Tree::Missing;
    source=origin;
    strlcpy(pending.host,endpoint.host,sizeof pending.host);
    strlcpy(pending.user,endpoint.user,sizeof pending.user);
    strlcpy(pending.alias,endpoint.alias,sizeof pending.alias);
    pending.port=endpoint.port;
    key=endpoint.usesKey();canSave=false;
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
    if(!temporary())strlcpy(pending.password,text,sizeof pending.password);
    Remote::authenticate(remoteId,text);
    authenticating(now);
    return login.result;
  }
  Result acceptHost(uint32_t now){
    if(step!=Step::Verify || remoteId<0)return {Status::Denied};
    if(key){
      Profiles::DeviceKey dk{};
      if(!Profiles::readKey(dk))return {Status::Failed,CT_TEXT(DeviceKeyUnavailable)};
      if(!temporary())strlcpy(pending.password,Profiles::Login::KeyMarker,sizeof pending.password);
      Remote::authenticateKey(remoteId,dk.pem);
      authenticating(now);
    }else if(source==Source::Saved && *pending.password){
      Remote::authenticate(remoteId,pending.password);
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
    if(temporary()){
      // Only the host pin is shared. Never select a saved credential by endpoint.
      prompt(Step::Verify);
      return pinned<0?login.result:acceptHost(now);
    }
    strlcpy(pending.finger,finger,sizeof pending.finger);
    int i=accountIndex();
    canSave=allowUpdate && !Tree::damaged && Profiles::ready && !Profiles::damaged && (i>=0 || Profiles::ssh.count<Profiles::ssh.capacity);
    if(source==Source::Saved && i>=0){
      if(!Profiles::ssh.read(i,known) || strcasecmp(known.host,pending.host) ||
         known.port!=pending.port || strcmp(known.user,pending.user) ||
         (*known.finger && strcmp(known.finger,finger)))
        return {Status::Denied,CT_TEXT(HostKeyChangedConnectionBlocked)};
      key=known.usesKey();
      if(!*known.finger){
        if(!key)strlcpy(pending.password,known.password,sizeof pending.password);
        prompt(Step::Verify);
        return login.result;
      }
      if(!key){
        prompt(Step::Password);
        return password(known.password,now);
      }
    }
    prompt(Step::Verify);
    return pinned<0?login.result:acceptHost(now);
  }
  bool saveLogin(){
    int i=accountIndex();
    Profiles::Login old{};
    bool unchanged=i>=0 && (i==0 || !allowUpdate) && Profiles::ssh.read(i,old) && !strcmp(old.password,pending.password)
                   && !strcmp(old.alias,pending.alias) && !strcmp(old.finger,pending.finger)
                   && !strcasecmp(old.host,pending.host) && old.port==pending.port && !strcmp(old.user,pending.user);
    return unchanged || (canSave && Profiles::ssh.put(i,pending,i<0?parent:-1));
  }
  bool connected(){
    bool saveFailed=!temporary() && !saveLogin();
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
    source=Source::Form;
    key=canSave=false;
    target=Tree::Missing;parent=0;
    step=Step::Idle;
    return message;
  }
};
}
