#include "src/services/I18n.h"
#include <Arduino.h>
#include <WiFi.h>
#include <libssh_esp32.h>
#include <libssh/libssh.h>
#include <freertos/stream_buffer.h>
#include <atomic>
#include <mutex>
#ifdef ARDUINO_ARCH_ESP32
#include <lwip/sockets.h>
#endif
#include "Remote.h"
#include "Terminal.h"

namespace Remote {
struct Slot {
  std::atomic<Phase> state{Idle};
  std::atomic<bool> stop{false},submitted{false},useKey{false};
  char host[97]{},user[49]{},finger[56]{};
  unsigned port=22;
  StreamBufferHandle_t rx=nullptr,tx=nullptr;
  ssh_session sess=nullptr;
  ssh_channel ch=nullptr;
  uint32_t queued=0;
  std::atomic<uint32_t> marker{UINT32_MAX},completed{0},writeStart{0},writeEnd{0},firstRx{0};
  unsigned ptyTime=0;
  CT::I18n::TextId result=CT::I18n::TextId::SshClosed;
  uint32_t waitStart=0,lastIo=0,lastPing=0,written=0,tag=0,started=0,accepted=0;
  uint8_t out[128]{};
  size_t outOff=0,outLen=0;
  bool pending=false;
  bool hasLibRef=false;
};

static Slot slots[MaxSessions];
// Only one handshake runs at a time, so credentials need not be duplicated 4x.
static char authPass[97]{},authKeyPem[512]{};
// Main task only. A background session can finish during another slot's handshake.
static int authOwner=-1;
static std::atomic<unsigned> spare{0};
static std::atomic<uint32_t> keepaliveMs{25000};
static std::mutex sLibMutex,sWorkerMutex;
static int sLibRefs=0;
static bool sWorkerRunning=false;

static void wipe(void *p,size_t size){
  volatile uint8_t *b=(volatile uint8_t*)p;
  while(size--)*b++=0;
}
static bool validId(int id){return id>=0 && id<MaxSessions;}

static bool acquireLibssh(){
  std::lock_guard<std::mutex> lk(sLibMutex);
  if(sLibRefs==0 && ssh_init()!=SSH_OK)return false;
  ++sLibRefs;
  return true;
}
static void releaseLibssh(){
  std::lock_guard<std::mutex> lk(sLibMutex);
  if(sLibRefs>0 && --sLibRefs==0)ssh_finalize();
}

static void sampleStack(){
#ifdef ARDUINO_ARCH_ESP32
  unsigned cur=unsigned(uxTaskGetStackHighWaterMark(nullptr));
  unsigned prev=spare.load();
  if(!prev || cur<prev)spare.store(cur);
#endif
}

Phase phase(int id){return validId(id)?slots[id].state.load():Idle;}
bool anyActive(){
  for(int i=0;i<MaxSessions;++i)if(slots[i].state.load()!=Idle)return true;
  return false;
}
unsigned stackSpare(){return spare.load();}
unsigned ptyMs(int id){return validId(id)?slots[id].ptyTime:0;}
void markKey(int id){
  if(!validId(id))return;
  slots[id].marker=slots[id].queued;
  slots[id].completed=slots[id].queued-1;
}
bool sample(int id,Sample &out){
  if(!validId(id))return false;
  auto &sl=slots[id];
  if(sl.completed!=sl.marker.load())return false;
  out={sl.writeStart.load(),sl.writeEnd.load(),sl.firstRx.load()};
  return true;
}
const char *fingerprint(int id){return validId(id)?slots[id].finger:"";}
void cancel(int id){if(validId(id))slots[id].stop=true;}
void setKeepaliveMs(uint32_t ms){keepaliveMs=ms;}

void authenticate(int id,const char *secret){
  if(!validId(id))return;
  auto &sl=slots[id];
  if(sl.state!=CheckKey || sl.submitted || sl.stop)return;
  sl.useKey=false;
  authOwner=id;
  strlcpy(authPass,secret,sizeof authPass);
  sl.submitted=true;
}
void authenticateKey(int id,const char *pem){
  if(!validId(id))return;
  auto &sl=slots[id];
  if(sl.state!=CheckKey || sl.submitted || sl.stop)return;
  sl.useKey=true;
  authOwner=id;
  strlcpy(authKeyPem,pem,sizeof authKeyPem);
  sl.submitted=true;
}

bool generateKey(char *pem,size_t pemLen,char *pub,size_t pubLen,char *fingerOut,size_t fingerLen){
  if(!acquireLibssh())return false;
  bool ok=false;
  ssh_key priv=nullptr,pubkey=nullptr;
  char *privB64=nullptr,*pubB64=nullptr,*fpText=nullptr;
  unsigned char *hash=nullptr;
  size_t hlen=0;
  if(ssh_pki_generate(SSH_KEYTYPE_ED25519,0,&priv)==SSH_OK &&
     ssh_pki_export_privkey_base64(priv,nullptr,nullptr,nullptr,&privB64)==SSH_OK &&
     ssh_pki_export_privkey_to_pubkey(priv,&pubkey)==SSH_OK &&
     ssh_pki_export_pubkey_base64(pubkey,&pubB64)==SSH_OK &&
     ssh_get_publickey_hash(pubkey,SSH_PUBLICKEY_HASH_SHA256,&hash,&hlen)==SSH_OK){
    fpText=ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256,hash,hlen);
    if(privB64 && pubB64 && fpText && strlen(privB64)<pemLen &&
       strlen(fpText)==50 && !strncmp(fpText,"SHA256:",7) && strlen(fpText)<fingerLen){
      int n=snprintf(pub,pubLen,"ssh-ed25519 %s cyberterm",pubB64);
      if(n>12 && size_t(n)<pubLen){
        strlcpy(pem,privB64,pemLen);
        strlcpy(fingerOut,fpText,fingerLen);
        ok=true;
      }
    }
  }
  if(privB64){wipe(privB64,strlen(privB64));ssh_string_free_char(privB64);}
  if(pubB64)ssh_string_free_char(pubB64);
  if(fpText)ssh_string_free_char(fpText);
  if(hash)ssh_clean_pubkey_hash(&hash);
  if(pubkey)ssh_key_free(pubkey);
  if(priv)ssh_key_free(priv);
  releaseLibssh();
  return ok;
}

size_t receive(int id,void *data,size_t len){
  if(!validId(id) || !slots[id].rx)return 0;
  return xStreamBufferReceive(slots[id].rx,data,len,0);
}
size_t writable(int id){
  if(!validId(id) || !slots[id].tx)return 0;
  return xStreamBufferSpacesAvailable(slots[id].tx);
}
size_t send(int id,const void *data,size_t len){
  if(!validId(id) || !slots[id].tx)return 0;
  size_t n=xStreamBufferSend(slots[id].tx,data,len,0);
  slots[id].queued+=n;
  return n;
}

static bool identify(Slot &sl,ssh_session s){
  ssh_key key=nullptr;
  unsigned char *hash=nullptr;
  size_t len=0;
  if(ssh_get_server_publickey(s,&key)!=SSH_OK)return false;
  int rc=ssh_get_publickey_hash(key,SSH_PUBLICKEY_HASH_SHA256,&hash,&len);
  ssh_key_free(key);
  if(rc!=SSH_OK)return false;
  char *text=ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256,hash,len);
  ssh_clean_pubkey_hash(&hash);
  if(!text)return false;
  bool valid=strlen(text)==50 && !strncmp(text,"SHA256:",7);
  if(valid)strlcpy(sl.finger,text,sizeof sl.finger);
  ssh_string_free_char(text);
  return valid;
}

static void closeSlotSession(Slot &sl,CT::I18n::TextId reason){
  if(sl.sess)ssh_set_blocking(sl.sess,0);
  if(sl.ch){ssh_channel_free(sl.ch);sl.ch=nullptr;}
  if(sl.sess){ssh_disconnect(sl.sess);ssh_free(sl.sess);sl.sess=nullptr;}
  wipe(sl.out,sizeof sl.out);
  sl.outOff=sl.outLen=0;
  sl.result=reason;
  if(sl.hasLibRef){sl.hasLibRef=false;releaseLibssh();}
  sl.state=Finished;
}

static CT::I18n::TextId classifyConnectError(ssh_session s){
  const char *err=s?ssh_get_error(s):nullptr;
  const char *banner=s?ssh_get_serverbanner(s):nullptr;
  if(err && (strstr(err,"Failed to resolve") || strstr(err,"resolve hostname") ||
             strstr(err,"Name or service not known") || strstr(err,"getaddrinfo")))
    return CT::I18n::TextId::SshDnsFailed;
  if(err && (strstr(err,"Failed to connect") || strstr(err,"Error from connect") ||
             strstr(err,"Timeout connecting") || strstr(err,"Socket create") ||
             strstr(err,"refused") || strstr(err,"unreachable")))
    return CT::I18n::TextId::SshTcpFailed;
  if((banner && *banner) ||
     (err && (strstr(err,"kex") || strstr(err,"Kex") || strstr(err,"banner") ||
              strstr(err,"Banner") || strstr(err,"handshake") || strstr(err,"Handshake") ||
              strstr(err,"Key exchange") || strstr(err,"protocol") || strstr(err,"Protocol") ||
              strstr(err,"algorithm") || strstr(err,"Crypt") || strstr(err,"Host key") ||
              strstr(err,"unsupported") || strstr(err,"version") || strstr(err,"Socket error") ||
              strstr(err,"disconnected") || strstr(err,"closed") || strstr(err,"EOF"))))
    return CT::I18n::TextId::SshHandshakeFailed;
  if(err && (strstr(err,"connect") || strstr(err,"Connect") || strstr(err,"Socket") ||
             strstr(err,"socket") || strstr(err,"Timeout") || strstr(err,"timeout") ||
             strstr(err,"reset")))
    return CT::I18n::TextId::SshTcpFailed;
  return CT::I18n::TextId::SshConnectFailed;
}

static void beginConnect(Slot &sl){
  if(sl.stop){closeSlotSession(sl,CT::I18n::TextId::SshCancelled);return;}
  if(!acquireLibssh()){closeSlotSession(sl,CT::I18n::TextId::SshInitializationFailed);return;}
  sl.hasLibRef=true;
  ssh_session s=ssh_new();
  if(!s){closeSlotSession(sl,CT::I18n::TextId::SshInitializationFailed);return;}
  sl.sess=s;
  long timeout=12;
  int noDelay=1;
  bool config=false;
  if(ssh_options_set(s,SSH_OPTIONS_PROCESS_CONFIG,&config)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_HOST,sl.host)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_PORT,&sl.port)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_USER,sl.user)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_NODELAY,&noDelay)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_TIMEOUT,&timeout)!=SSH_OK){
    closeSlotSession(sl,CT::I18n::TextId::InvalidSshSettings);
    return;
  }
  if(ssh_connect(s)!=SSH_OK || sl.stop){
    closeSlotSession(sl,sl.stop?CT::I18n::TextId::SshCancelled:classifyConnectError(s));
    return;
  }
  if(!identify(sl,s)){
    closeSlotSession(sl,CT::I18n::TextId::HostKeyUnavailable);
    return;
  }
  sl.waitStart=millis();
  sl.state=CheckKey;
}

static void finishAuth(Slot &sl){
  if(sl.stop){wipe(authPass,sizeof authPass);wipe(authKeyPem,sizeof authKeyPem);closeSlotSession(sl,CT::I18n::TextId::SshCancelled);return;}
  sl.state=SigningIn;
  ssh_session s=sl.sess;
  int auth=SSH_AUTH_ERROR;
  if(sl.useKey){
    ssh_key priv=nullptr;
    int rc=ssh_pki_import_privkey_base64(authKeyPem,nullptr,nullptr,nullptr,&priv);
    wipe(authKeyPem,sizeof authKeyPem);
    if(rc==SSH_OK && priv)auth=ssh_userauth_publickey(s,nullptr,priv);
    if(priv)ssh_key_free(priv);
    if(auth!=SSH_AUTH_SUCCESS){closeSlotSession(sl,CT::I18n::TextId::SshKeyAuthenticationFailed);return;}
  }else{
    auth=ssh_userauth_password(s,nullptr,authPass);
    wipe(authPass,sizeof authPass);
    if(auth!=SSH_AUTH_SUCCESS){closeSlotSession(sl,CT::I18n::TextId::SshAuthenticationFailed);return;}
  }
  if(sl.stop){closeSlotSession(sl,CT::I18n::TextId::SshCancelled);return;}
  ssh_channel ch=ssh_channel_new(s);
  if(!ch || ssh_channel_open_session(ch)!=SSH_OK){
    if(ch)ssh_channel_free(ch);
    closeSlotSession(sl,CT::I18n::TextId::SshShellUnavailable);
    return;
  }
  sl.ch=ch;
  uint32_t before=micros();
  if(ssh_channel_request_pty_size(ch,"xterm",Terminal::cols,Terminal::rows)!=SSH_OK){
    closeSlotSession(sl,CT::I18n::TextId::SshPtyUnavailable);
    return;
  }
  sl.ptyTime=uint32_t(micros()-before)/1000;
  if(ssh_channel_request_shell(ch)!=SSH_OK){
    closeSlotSession(sl,CT::I18n::TextId::SshShellUnavailable);
    return;
  }
  if(sl.stop){closeSlotSession(sl,CT::I18n::TextId::SshCancelled);return;}

  ssh_set_blocking(s,0);
#ifdef SOL_SOCKET
  {
    auto fd=ssh_get_fd(s);
    if(fd!=SSH_INVALID_SOCKET){
      int yes=1;
      setsockopt(fd,SOL_SOCKET,SO_KEEPALIVE,(const char*)&yes,sizeof yes);
#if defined(IPPROTO_TCP) && defined(TCP_KEEPIDLE)
      int idle=25,intvl=5,cnt=3;
      setsockopt(fd,IPPROTO_TCP,TCP_KEEPIDLE,(const char*)&idle,sizeof idle);
      setsockopt(fd,IPPROTO_TCP,TCP_KEEPINTVL,(const char*)&intvl,sizeof intvl);
      setsockopt(fd,IPPROTO_TCP,TCP_KEEPCNT,(const char*)&cnt,sizeof cnt);
#endif
    }
  }
#endif
  sl.outOff=sl.outLen=0;
  sl.lastIo=sl.lastPing=millis();
  sl.written=0;sl.pending=false;
  sl.state=Online;
}

// Single shared worker task (one 24 KiB stack total for 1..4 sessions).
static void sshWorker(void*){
  uint8_t in[512];
  uint32_t sampled=millis();
  sampleStack();
  while(true){
    uint32_t now=millis();
    if(now-sampled>=3000){sampleStack();sampled=now;}
    uint32_t ka=keepaliveMs.load();
    bool anyWork=false;
    bool progress=false;
    fd_set rfds;
    FD_ZERO(&rfds);
    int maxFd=-1;
    bool anyWaitSelect=false;

    for(int i=0;i<MaxSessions;++i){
      Slot &sl=slots[i];
      Phase st=sl.state.load();
      if(st==Idle || st==Finished)continue;
      anyWork=true;

      if(st==Connecting){
        beginConnect(sl);
        progress=true;
        continue;
      }
      if(st==CheckKey){
        if(sl.stop){closeSlotSession(sl,CT::I18n::TextId::SshCancelled);progress=true;}
        else if(!WiFi.isConnected()){closeSlotSession(sl,CT::I18n::TextId::WiFiDisconnected);progress=true;}
        else if(now-sl.waitStart>=120000){closeSlotSession(sl,CT::I18n::TextId::SshLoginTimedOut);progress=true;}
        else if(sl.submitted){finishAuth(sl);progress=true;}
        continue;
      }
      if(st!=Online)continue;

      if(sl.stop || !WiFi.isConnected() || !sl.sess || !sl.ch || !ssh_is_connected(sl.sess)){
        closeSlotSession(sl,sl.stop?CT::I18n::TextId::SshClosed:CT::I18n::TextId::ConnectionLost);
        progress=true;
        continue;
      }
      if(ka && now-sl.lastIo>=ka && now-sl.lastPing>=ka){
        sl.lastPing=now;
        if(ssh_send_ignore(sl.sess,"")!=SSH_OK || !ssh_is_connected(sl.sess)){
          closeSlotSession(sl,CT::I18n::TextId::SshKeepaliveFailed);
          progress=true;
          continue;
        }
      }
      if(!sl.outLen && sl.tx){
        sl.outOff=0;
        sl.outLen=xStreamBufferReceive(sl.tx,sl.out,sizeof sl.out,0);
      }
      if(sl.outLen){
        uint32_t begin=micros();
        int n=ssh_channel_write(sl.ch,sl.out+sl.outOff,sl.outLen);
        if(n>0){
          uint32_t current=sl.marker.load();
          if(uint32_t(current-sl.written)<uint32_t(n)){
            sl.tag=current;sl.started=begin;sl.accepted=micros();sl.pending=true;
          }
          sl.written+=n;
          wipe(sl.out+sl.outOff,n);
          sl.outOff+=n;sl.outLen-=n;
          progress=true;sl.lastIo=millis();
        }else if(n!=SSH_AGAIN && n!=0){
          closeSlotSession(sl,CT::I18n::TextId::SshWriteFailed);
          progress=true;
          continue;
        }
      }
      bool slotFailed=false;
      for(int stream=0;stream<2;++stream){
        size_t room=sl.rx?xStreamBufferSpacesAvailable(sl.rx):0;
        if(!room)break;
        int n=ssh_channel_read_nonblocking(sl.ch,in,room<sizeof in?room:sizeof in,stream);
        if(n==SSH_ERROR){
          closeSlotSession(sl,CT::I18n::TextId::SshReadFailed);
          slotFailed=true;progress=true;
          break;
        }
        if(n>0){
          if(sl.pending){
            sl.firstRx=micros();sl.writeStart=sl.started;sl.writeEnd=sl.accepted;
            sl.completed=sl.tag;sl.pending=false;
          }
          if(xStreamBufferSend(sl.rx,in,n,0)!=size_t(n)){
            closeSlotSession(sl,CT::I18n::TextId::SshBufferError);
            slotFailed=true;progress=true;
            break;
          }
          progress=true;sl.lastIo=millis();
        }
      }
      if(slotFailed)continue;
      if(ssh_channel_is_eof(sl.ch) || ssh_channel_is_closed(sl.ch)){
        closeSlotSession(sl,CT::I18n::TextId::SshSessionEnded);
        progress=true;
        continue;
      }
      if(sl.pending && uint32_t(micros()-sl.accepted)>2000000)sl.pending=false;
      if(!sl.outLen && sl.rx && xStreamBufferSpacesAvailable(sl.rx)){
        auto fd=ssh_get_fd(sl.sess);
        if(fd!=SSH_INVALID_SOCKET){
          FD_SET(fd,&rfds);
          if(int(fd)>maxFd)maxFd=int(fd);
          anyWaitSelect=true;
        }
      }
    }

    if(!anyWork){
      std::lock_guard<std::mutex> lk(sWorkerMutex);
      bool recheck=false;
      for(int i=0;i<MaxSessions;++i){
        Phase st=slots[i].state.load();
        if(st!=Idle && st!=Finished){recheck=true;break;}
      }
      if(!recheck){
        sWorkerRunning=false;
        break;
      }
      continue;
    }

    if(!progress && anyWaitSelect && maxFd>=0){
      timeval tv{0,4000};
      select(maxFd+1,&rfds,nullptr,nullptr,&tv);
    }else if(!progress){
      vTaskDelay(pdMS_TO_TICKS(5));
    }else{
      vTaskDelay(1);
    }
  }
  vTaskDelete(nullptr);
}

static bool ensureWorker(){
  std::lock_guard<std::mutex> lk(sWorkerMutex);
  if(sWorkerRunning)return true;
  if(xTaskCreate(sshWorker,"ssh",24*1024,nullptr,1,nullptr)==pdPASS){
    sWorkerRunning=true;
    return true;
  }
  return false;
}

static void releaseBuffers(Slot &sl){
  if(sl.tx)vStreamBufferDelete(sl.tx);
  if(sl.rx)vStreamBufferDelete(sl.rx);
  sl.tx=sl.rx=nullptr;
  wipe(sl.host,sizeof sl.host);
  wipe(sl.user,sizeof sl.user);
  wipe(sl.finger,sizeof sl.finger);
  sl.port=0;
  sl.useKey=false;sl.submitted=false;
}

int start(const char *name,unsigned number,const char *login){
  int id=-1;
  for(int i=0;i<MaxSessions;++i){
    if(slots[i].state.load()==Idle){id=i;break;}
  }
  if(id<0)return -1;
  Slot &sl=slots[id];
  strlcpy(sl.host,name,sizeof sl.host);
  strlcpy(sl.user,login,sizeof sl.user);
  sl.port=number;
  sl.stop=false;sl.submitted=false;sl.useKey=false;
  sl.queued=0;sl.marker=UINT32_MAX;sl.completed=0;sl.ptyTime=0;
  sl.sess=nullptr;sl.ch=nullptr;sl.hasLibRef=false;
  sl.rx=xStreamBufferCreate(2048,1);
  sl.tx=xStreamBufferCreate(256,1);
  sl.state=Connecting;
  if(sl.rx && sl.tx && ensureWorker())return id;
  releaseBuffers(sl);
  sl.state=Idle;
  return -1;
}

const char *finish(int id){
  if(!validId(id))return CT_TEXT(SshClosed);
  Slot &sl=slots[id];
  if(sl.state.load()!=Finished)return CT_TEXT(SshBusy);
  if(authOwner==id){
    wipe(authPass,sizeof authPass);
    wipe(authKeyPem,sizeof authKeyPem);
    authOwner=-1;
  }
  releaseBuffers(sl);
  const char *r=CT::I18n::tr(sl.result);
  sl.state=Idle;
  return r;
}
}
