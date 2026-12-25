#include <Arduino.h>
#include <WiFi.h>
#include <libssh_esp32.h>
#include <libssh/libssh.h>
#include <freertos/stream_buffer.h>
#include <atomic>
#ifdef ARDUINO_ARCH_ESP32
#include <lwip/sockets.h>
#endif
#include "Remote.h"
#include "Terminal.h"

namespace Remote {
static std::atomic<Phase> state{Idle};
static std::atomic<unsigned> spare{0};
static std::atomic<bool> stop{false},submitted{false},useKey{false};
static std::atomic<uint32_t> keepaliveMs{25000};
static char host[97],user[49],password[97],keyPem[512],finger[56];
static unsigned port;
static StreamBufferHandle_t rx,tx;
// Tag one outgoing byte by stream offset, never by its value. The worker
// publishes one sample before enqueuing the first subsequent channel data.
static uint32_t queued;
static std::atomic<uint32_t> marker,completed,writeStart,writeEnd,firstRx;
static unsigned ptyTime;
unsigned ptyMs(){return ptyTime;}
void markKey(){marker=queued;completed=queued-1;}
bool sample(Sample &out){
  if(completed!=marker.load())return false;
  out={writeStart.load(),writeEnd.load(),firstRx.load()};
  return true;
}
static const char *result;
static void wipe(void *p,size_t size){
  volatile uint8_t *b=(volatile uint8_t*)p;
  while(size--)*b++=0;
}
Phase phase(){return state.load();}
unsigned stackSpare(){return spare.load();}
static void sampleStack(){
#ifdef ARDUINO_ARCH_ESP32
  // ESP-IDF reports bytes. Only inspect our own live task.
  spare=uxTaskGetStackHighWaterMark(nullptr);
#endif
}
const char *fingerprint(){return finger;}
void cancel(){stop=true;}
void setKeepaliveMs(uint32_t ms){keepaliveMs=ms;}
void authenticate(const char *secret){
  if(state!=CheckKey || submitted || stop)return;
  useKey=false;
  strlcpy(password,secret,sizeof password);
  submitted=true;
}
void authenticateKey(const char *pem){
  if(state!=CheckKey || submitted || stop)return;
  useKey=true;
  strlcpy(keyPem,pem,sizeof keyPem);
  submitted=true;
}
bool generateKey(char *pem,size_t pemLen,char *pub,size_t pubLen,char *fingerOut,size_t fingerLen){
  bool active=state.load()!=Idle;
  if(!active && ssh_init()!=SSH_OK)return false;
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
  if(!active)ssh_finalize();
  return ok;
}
size_t receive(void *data,size_t len){return xStreamBufferReceive(rx,data,len,0);}
size_t writable(){return xStreamBufferSpacesAvailable(tx);}
size_t send(const void *data,size_t len){
  size_t n=xStreamBufferSend(tx,data,len,0);
  queued+=n;
  return n;
}

static bool identify(ssh_session s){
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
  if(valid)strlcpy(finger,text,sizeof finger);
  ssh_string_free_char(text);
  return valid;
}

static const char *pump(ssh_session s,ssh_channel ch){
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
  uint8_t out[128]={},in[512];
  size_t offset=0,count=0;
  uint32_t sampled=millis(),lastIo=sampled,lastPing=sampled;
  uint32_t written=0,tag=0,started=0,accepted=0;
  bool pending=false;
  sampleStack();
  while(!stop && WiFi.isConnected() && ssh_is_connected(s)){
    uint32_t now=millis();
    if(now-sampled>=3000){sampleStack();sampled=now;}
    uint32_t ka=keepaliveMs.load();
    if(ka && now-lastIo>=ka && now-lastPing>=ka){
      lastPing=now;
      if(ssh_send_ignore(s,"")!=SSH_OK || !ssh_is_connected(s))
        return "SSH keepalive failed";
    }
    bool progress=false;
    if(!count){
      offset=0;
      count=xStreamBufferReceive(tx,out,sizeof out,0);
    }
    if(count){
      uint32_t begin=micros();
      int n=ssh_channel_write(ch,out+offset,count);
      if(n>0){
        uint32_t current=marker.load();
        if(uint32_t(current-written)<uint32_t(n)){
          tag=current;started=begin;accepted=micros();pending=true;
        }
        written+=n;
        wipe(out+offset,n);
        offset+=n;count-=n;progress=true;lastIo=millis();
      }else if(n!=SSH_AGAIN && n!=0)return "SSH write failed";
    }
    for(int stream=0;stream<2;stream++){
      size_t room=xStreamBufferSpacesAvailable(rx);
      if(!room)break;
      int n=ssh_channel_read_nonblocking(ch,in,room<sizeof in?room:sizeof in,stream);
      if(n==SSH_ERROR)return "SSH read failed";
      if(n>0){
        if(pending){
          firstRx=micros();writeStart=started;writeEnd=accepted;
          completed=tag;pending=false;
        }
        if(xStreamBufferSend(rx,in,n,0)!=size_t(n))return "SSH buffer error";
        progress=true;lastIo=millis();
      }
    }
    if(ssh_channel_is_eof(ch)||ssh_channel_is_closed(ch))return "SSH session ended";
    // During an interactive round trip let the socket wake us directly.
    // Bound the wait so more keystrokes can still be sent before the reply.
    if(pending && uint32_t(micros()-accepted)>2000000)pending=false;
    if(pending && !count && xStreamBufferSpacesAvailable(rx)){
      auto fd=ssh_get_fd(s);
      if(fd==SSH_INVALID_SOCKET)return "SSH socket closed";
      fd_set fds;
      FD_ZERO(&fds);FD_SET(fd,&fds);
      timeval timeout{0,2000};
      if(select(int(fd)+1,&fds,nullptr,nullptr,&timeout)<0)return "SSH socket failed";
    }else if(!progress && !count){
      offset=0;
      count=xStreamBufferReceive(tx,out,sizeof out,pdMS_TO_TICKS(10));
    }else vTaskDelay(1);
  }
  return stop?"SSH closed":"Connection lost";
}

static const char *connectShell(ssh_session s,ssh_channel &ch){
  long timeout=12;
  int noDelay=1;
  bool config=false;
  if(ssh_options_set(s,SSH_OPTIONS_PROCESS_CONFIG,&config)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_HOST,host)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_PORT,&port)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_USER,user)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_NODELAY,&noDelay)!=SSH_OK ||
     ssh_options_set(s,SSH_OPTIONS_TIMEOUT,&timeout)!=SSH_OK)
    return "Invalid SSH settings";
  if(ssh_connect(s)!=SSH_OK || stop)return "SSH connect failed";
  if(!identify(s))return "Host key unavailable";
  state=CheckKey;
  uint32_t start=millis();
  while(!submitted && !stop){
    if(!WiFi.isConnected())return "Wi-Fi disconnected";
    if(millis()-start>=120000)return "SSH login timed out";
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  if(stop)return "SSH cancelled";
  state=SigningIn;
  int auth=SSH_AUTH_ERROR;
  if(useKey){
    ssh_key priv=nullptr;
    int rc=ssh_pki_import_privkey_base64(keyPem,nullptr,nullptr,nullptr,&priv);
    wipe(keyPem,sizeof keyPem);
    if(rc==SSH_OK && priv)auth=ssh_userauth_publickey(s,nullptr,priv);
    if(priv)ssh_key_free(priv);
    if(auth!=SSH_AUTH_SUCCESS)return "SSH key authentication failed";
  }else{
    auth=ssh_userauth_password(s,nullptr,password);
    wipe(password,sizeof password);
    if(auth!=SSH_AUTH_SUCCESS)return "SSH authentication failed";
  }
  if(stop)return "SSH cancelled";
  ch=ssh_channel_new(s);
  if(!ch || ssh_channel_open_session(ch)!=SSH_OK)return "SSH shell unavailable";
  uint32_t before=micros();
  if(ssh_channel_request_pty_size(ch,"xterm",Terminal::cols,Terminal::rows)!=SSH_OK)
    return "SSH PTY unavailable";
  ptyTime=uint32_t(micros()-before)/1000;
  if(ssh_channel_request_shell(ch)!=SSH_OK)return "SSH shell unavailable";
  if(stop)return "SSH cancelled";
  state=Online;
  return pump(s,ch);
}

static void worker(void*){
  result="SSH initialization failed";
  if(ssh_init()==SSH_OK){
    ssh_session s=ssh_new();
    if(s){
      ssh_channel ch=nullptr;
      result=connectShell(s,ch);
      ssh_set_blocking(s,0);
      if(ch)ssh_channel_free(ch);
      ssh_disconnect(s);
      ssh_free(s);
    }
    ssh_finalize();
  }
  state=Finished;
  vTaskDelete(nullptr);
}
static void releaseBuffers(){
  if(tx)vStreamBufferDelete(tx);
  if(rx)vStreamBufferDelete(rx);
  tx=rx=nullptr;
}
bool start(const char *name,unsigned number,const char *login){
  if(state!=Idle)return false;
  strlcpy(host,name,sizeof host);strlcpy(user,login,sizeof user);port=number;
  stop=false;submitted=false;useKey=false;spare=0;
  queued=0;marker=UINT32_MAX;completed=0;
  rx=xStreamBufferCreate(4096,1);
  tx=xStreamBufferCreate(256,1);
  state=Connecting;
  if(rx && tx && xTaskCreate(worker,"ssh",24*1024,nullptr,1,nullptr)==pdPASS)return true;
  releaseBuffers();state=Idle;
  return false;
}
const char *finish(){
  if(state!=Finished)return "SSH busy";
  wipe(password,sizeof password);
  wipe(keyPem,sizeof keyPem);
  releaseBuffers();
  state=Idle;
  return result;
}
}
