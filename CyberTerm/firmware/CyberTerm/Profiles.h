#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/gcm.h>

// The local key provides automatic sign-in, not protection against a flash dump.
// No plaintext profile, password, or key enters the firmware image or logs.
namespace Profiles {
inline void wipe(void *p,size_t n){
  volatile uint8_t *b=(volatile uint8_t*)p;
  while(n--)*b++=0;
}
struct Wifi {
  uint32_t order=0;
  char name[33]{},password[64]{};
  bool valid()const{return *name && !name[32] && !password[63];}
  ~Wifi(){wipe(password,sizeof password);}
};
struct Login {
  uint32_t order=0;
  char host[97]{},user[49]{},finger[56]{},password[97]{};
  uint16_t port=0;
  static constexpr char KeyMarker[]="\x01key";
  bool usesKey()const{return !strcmp(password,KeyMarker);}
  bool valid()const{
    return *host && !host[96] && *user && !user[48] && port &&
           !finger[55] && strlen(finger)==50 && !strncmp(finger,"SHA256:",7) &&
           *password && !password[96];
  }
  ~Login(){wipe(password,sizeof password);}
};
struct DeviceKey {
  char pem[512]{},pub[128]{},finger[56]{};
  bool valid()const{
    return *pem && !pem[511] && *pub && !pub[127] &&
           !strncmp(pub,"ssh-ed25519 ",12) &&
           !finger[55] && strlen(finger)==50 && !strncmp(finger,"SHA256:",7);
  }
  ~DeviceKey(){wipe(pem,sizeof pem);}
};
static Preferences db;
static bool ready,damaged;

template<class T> struct Sealed {
  uint8_t iv[12],tag[16],data[sizeof(T)];
  bool crypt(const char *id,T &record,bool save){
    uint8_t key[32]{};
    bool ok=false;
    const char *keyName="key1";
    if(save && !db.isKey(keyName)){
      // Only provision while the Wi-Fi radio is running.
      esp_fill_random(key,sizeof key);
      if(db.putBytes(keyName,key,sizeof key)!=sizeof key){wipe(key,sizeof key);return false;}
    }
    if(db.getBytes(keyName,key,sizeof key)==sizeof key){
      mbedtls_gcm_context ctx;
      mbedtls_gcm_init(&ctx);
      if(!mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256)){
        auto *aad=(const uint8_t*)id;
        auto *p=(uint8_t*)&record;
        if(save){
          esp_fill_random(iv,sizeof iv);
          ok=!mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,sizeof data,
                 iv,sizeof iv,aad,strlen(id),p,data,sizeof tag,tag);
        }else{
          ok=!mbedtls_gcm_auth_decrypt(&ctx,sizeof data,iv,sizeof iv,
                 aad,strlen(id),tag,sizeof tag,data,p);
        }
      }
      mbedtls_gcm_free(&ctx);
    }
    wipe(key,sizeof key);
    if(!save && !ok)wipe(&record,sizeof record);
    return ok;
  }
};

// One atomic NVS blob per entry. Updating a profile never rewrites other entries.
template<class T,int N,char kind> class List {
  uint8_t slots[N]{};
  uint32_t latest=0;
  void id(int index,char (&name)[4])const{
    name[0]=kind;name[1]='1';name[2]='0'+slots[index];name[3]=0;
  }
public:
  int count=0;
  void load(){
    count=0;latest=0;
    uint32_t order[N]{};
    for(int i=0;i<N;i++){
      slots[i]=i;
      char name[4];id(i,name);
      if(!ready || !db.isKey(name))continue;
      T t{};
      if(!read(i,t) || !t.order){damaged=true;continue;}
      int j=count++;
      while(j && order[j-1]<t.order){
        order[j]=order[j-1];slots[j]=slots[j-1];--j;
      }
      order[j]=t.order;slots[j]=i;
      if(t.order>latest)latest=t.order;
    }
  }
  bool read(int index,T &t)const{
    if(!ready || index<0 || index>=N)return false;
    char name[4];id(index,name);
    Sealed<T> blob{};
    return db.getBytes(name,&blob,sizeof blob)==sizeof blob &&
           blob.crypt(name,t,false) && t.valid();
  }
  bool put(int index,T &t){
    if(!ready || damaged || !t.valid() || index>=count || latest==UINT32_MAX)return false;
    if(index<0){
      if(count==N)return false;
      index=count;
      char name[4];
      for(int i=0;i<N;i++){
        slots[index]=i;id(index,name);
        if(!db.isKey(name))break;
        if(i==N-1)return false;
      }
    }
    char name[4];id(index,name);
    t.order=latest+1;
    Sealed<T> blob{};
    if(!blob.crypt(name,t,true) || db.putBytes(name,&blob,sizeof blob)!=sizeof blob)return false;
    // Verify the written slot before changing the in-memory order. The UI
    // is the sole writer. Other entries are still verified on every read.
    T verified{};
    if(!read(index,verified) || verified.order!=t.order){
      load();
      return false;
    }
    uint8_t slot=slots[index];
    memmove(slots+1,slots,index);
    slots[0]=slot;
    if(index==count)++count;
    latest=t.order;
    return true;
  }
  bool erase(int index){
    if(index<0 || index>=count)return false;
    char name[4];id(index,name);
    if(!db.remove(name))return false;
    load();return true;
  }
};
static List<Wifi,6,'w'> wifi;
static List<Login,5,'s'> ssh;
inline void begin(){
  ready=db.begin("ctprofiles",false);damaged=false;
  wifi.load();ssh.load();
}
inline bool soundEnabled(){
  if(!ready)return false;
  uint8_t value=0;
  return db.isKey("snd1") && db.getBytes("snd1",&value,1)==1 && value==1;
}
inline bool saveSound(bool on){
  if(!ready)return false;
  uint8_t value=on?1:0;
  if(db.putBytes("snd1",&value,1)!=1)return false;
  uint8_t verify=2;
  return db.getBytes("snd1",&verify,1)==1 && verify==value;
}
inline bool readKey(DeviceKey &k){
  if(!ready || !db.isKey("k10"))return false;
  Sealed<DeviceKey> blob{};
  return db.getBytes("k10",&blob,sizeof blob)==sizeof blob &&
         blob.crypt("k10",k,false) && k.valid();
}
inline bool hasKey(){
  DeviceKey k{};
  return readKey(k);
}
inline bool saveKey(DeviceKey &k){
  if(!ready || !k.valid())return false;
  Sealed<DeviceKey> blob{};
  if(!blob.crypt("k10",k,true) || db.putBytes("k10",&blob,sizeof blob)!=sizeof blob)return false;
  DeviceKey verify{};
  return readKey(verify) && !strcmp(verify.finger,k.finger);
}
inline bool eraseKey(){
  if(!ready)return false;
  return !db.isKey("k10") || db.remove("k10");
}
inline int network(const char *name){
  for(int i=0;i<wifi.count;i++){
    Wifi w{};
    if(wifi.read(i,w) && !strcmp(name,w.name))return i;
  }
  return -1;
}
inline int account(const char *host,unsigned port,const char *user){
  for(int i=0;i<ssh.count;i++){
    Login t{};
    if(ssh.read(i,t) && t.port==port && !strcasecmp(host,t.host) &&
       (!user || !strcmp(user,t.user)))return i;
  }
  return -1;
}
}
