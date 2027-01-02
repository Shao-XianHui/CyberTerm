#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "src/services/ConnectionTree.h"
#include "src/services/I18n.h"
#include <esp_random.h>
#include <mbedtls/gcm.h>
#include <cstring>

// The local key provides automatic sign-in, not protection against a flash dump.
// No plaintext profile, password, PIN, or key enters the firmware image or logs.
namespace CT::RemoteAuth { bool clearAll(); }
namespace CT::TunnelAuth { bool clearAll(); }
namespace Profiles {
inline void wipe(void *p,size_t n){
  volatile uint8_t *b=(volatile uint8_t*)p;
  while(n--)*b++=0;
}
inline bool validNameChars(const char *s,bool allowDot=false){
  if(!s)return false;
  size_t len=0;
  for(;s[len];++len){
    if(len>=24)return false;
    char c=s[len];
    bool ok=(c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_';
    if(!ok && !(allowDot && c=='.'))return false;
  }
  return true;
}
inline bool validAlias(const char *s){
  // Empty clears an alias. Exact dot components are reserved by the CT tree.
  return validNameChars(s,true) && strcmp(s,".") && strcmp(s,"..");
}
// Compact streaming FIPS 180-4 SHA-256 (works on ESP32 & host tests).
struct Sha256 {
  uint32_t h[8];
  uint8_t buf[64];
  size_t fill=0;
  uint64_t total=0;
  void init(){
    h[0]=0x6a09e667;h[1]=0xbb67ae85;h[2]=0x3c6ef372;h[3]=0xa54ff53a;
    h[4]=0x510e527f;h[5]=0x9b05688c;h[6]=0x1f83d9ab;h[7]=0x5be0cd19;
    fill=0;total=0;
  }
  static inline uint32_t rotr(uint32_t x,unsigned n){return (x>>n)|(x<<(32-n));}
  void compress(const uint8_t blk[64]){
    static constexpr uint32_t K[64]={
      0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
      0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
      0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
      0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
      0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
      0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
      0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
      0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    uint32_t w[64];
    for(int i=0;i<16;i++)
      w[i]=(uint32_t(blk[i*4])<<24)|(uint32_t(blk[i*4+1])<<16)|(uint32_t(blk[i*4+2])<<8)|blk[i*4+3];
    for(int i=16;i<64;i++){
      uint32_t s0=rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3);
      uint32_t s1=rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10);
      w[i]=w[i-16]+s0+w[i-7]+s1;
    }
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
    for(int i=0;i<64;i++){
      uint32_t S1=rotr(e,6)^rotr(e,11)^rotr(e,25);
      uint32_t ch=(e&f)^((~e)&g);
      uint32_t t1=hh+S1+ch+K[i]+w[i];
      uint32_t S0=rotr(a,2)^rotr(a,13)^rotr(a,22);
      uint32_t maj=(a&b)^(a&c)^(b&c);
      uint32_t t2=S0+maj;
      hh=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
    }
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
  }
  void update(const uint8_t *msg,size_t len){
    total+=len;
    size_t off=0;
    if(fill){
      size_t take=64-fill;
      if(len<take){memcpy(buf+fill,msg,len);fill+=len;return;}
      memcpy(buf+fill,msg,take);
      compress(buf);
      fill=0;off=take;
    }
    while(len-off>=64){compress(msg+off);off+=64;}
    if(off<len){fill=len-off;memcpy(buf,msg+off,fill);}
  }
  void finish(uint8_t out[32]){
    uint8_t tail[128]{};
    if(fill)memcpy(tail,buf,fill);
    tail[fill]=0x80;
    size_t blocks=(fill+9<=64)?64:128;
    uint64_t bits=total*8;
    for(int i=0;i<8;i++)tail[blocks-1-i]=uint8_t(bits>>(i*8));
    compress(tail);
    if(blocks==128)compress(tail+64);
    for(int i=0;i<8;i++){
      out[i*4]=uint8_t(h[i]>>24);out[i*4+1]=uint8_t(h[i]>>16);
      out[i*4+2]=uint8_t(h[i]>>8);out[i*4+3]=uint8_t(h[i]);
    }
  }
};
inline void sha256(const uint8_t *msg,size_t len,uint8_t out[32]){
  Sha256 ctx;
  ctx.init();
  ctx.update(msg,len);
  ctx.finish(out);
}
inline void hashPin(const uint8_t salt[16],const char *pin,uint8_t out[32]){
  uint8_t buf[48]{};
  size_t plen=strlen(pin);
  if(plen>16)plen=16;
  memcpy(buf,salt,16);
  memcpy(buf+16,pin,plen);
  sha256(buf,16+plen,out);
  for(int round=0;round<256;round++){
    memcpy(buf,out,32);
    memcpy(buf+32,salt,16);
    sha256(buf,48,out);
  }
  wipe(buf,sizeof buf);
}

struct Wifi {
  uint32_t order=0;
  char name[33]{},password[64]{};
  bool valid()const{return *name && !name[32] && !password[63];}
  ~Wifi(){wipe(password,sizeof password);}
};
// V1.0-V1.2 Login layout kept solely for lossless one-time NVS migration.
struct LoginV1 {
  uint32_t order=0;
  char host[97]{},user[49]{},finger[56]{},password[97]{};
  uint16_t port=0;
  bool valid()const{
    return *host && !host[96] && *user && !user[48] && port &&
           !finger[55] && strlen(finger)==50 && !strncmp(finger,"SHA256:",7) &&
           *password && !password[96];
  }
  ~LoginV1(){wipe(password,sizeof password);}
};
struct Login {
  uint32_t order=0;
  char host[97]{},user[49]{},finger[56]{},password[97]{};
  uint16_t port=0;
  char alias[25]{};
  static constexpr char KeyMarker[]="\x01key";
  bool usesKey()const{return !strcmp(password,KeyMarker);}
  bool configured()const{return *host && *user && port && *password;}
  bool valid()const{
    // Occupancy is the authenticated slot and order. Only named records
    // may be incomplete. Keep the original checks for anonymous logins.
    return !host[96] && !user[48] && port && !password[96] &&
           !alias[24] && validAlias(alias) && (*alias || (configured() && *finger)) &&
           !finger[55] && (!*finger || (*host && strlen(finger)==50 && !strncmp(finger,"SHA256:",7)));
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
struct PinRecord {
  uint8_t salt[16]{};
  uint8_t hash[32]{};
  uint8_t active=0;
  bool valid()const{return active==1;}
  ~PinRecord(){wipe(salt,sizeof salt);wipe(hash,sizeof hash);}
};

inline Preferences db;
inline bool ready,damaged,pinCached;
// Device-local preferences survive importing another terminal's snapshot.
inline Preferences nameDb;
inline bool nameReady;
inline constexpr char defaultName[]="CyberTerm";
inline char deviceName[25]="CyberTerm";
inline bool validDeviceName(const char *value){
  return value && *value && validNameChars(value);
}
inline void loadDeviceName(){
  strlcpy(deviceName,defaultName,sizeof deviceName);
  if(!nameReady || !nameDb.isKey("name"))return;
  char saved[sizeof deviceName]{};
  if(nameDb.getBytes("name",saved,sizeof saved)==sizeof saved &&
     !saved[sizeof saved-1] && validDeviceName(saved))
    strlcpy(deviceName,saved,sizeof deviceName);
}
inline bool saveDeviceName(const char *value){
  if(!nameReady || !validDeviceName(value))return false;
  if(!strcmp(deviceName,value))return true;
  char next[sizeof deviceName]{},check[sizeof deviceName]{};
  strlcpy(next,value,sizeof next);
  if(nameDb.putBytes("name",next,sizeof next)!=sizeof next ||
     nameDb.getBytes("name",check,sizeof check)!=sizeof check ||
     memcmp(next,check,sizeof next))return false;
  memcpy(deviceName,next,sizeof next);
  return true;
}

template<class T> struct Sealed {
  uint8_t iv[12],tag[16],data[sizeof(T)];
  bool crypt(const char *id,T &record,bool save){
    uint8_t key[32]{};
    bool ok=false;
    const char *keyName="key1";
    if(save && !db.isKey(keyName)){
      // Only provision while the Wi-Fi radio is running or during local setup.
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
template<class T,int N,char kind,char ver='1'> class List {
  uint8_t slots[N]{};
  uint32_t latest=0;
  static char hexChar(uint8_t s){return s<10?char('0'+s):char('a'+(s-10));}
  void id(int index,char (&name)[4])const{
    name[0]=kind;name[1]=ver;name[2]=hexChar(slots[index]);name[3]=0;
  }
public:
  static constexpr int capacity=N;
  int count=0;
  int slot(int i)const{return i>=0 && i<count?slots[i]:-1;}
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
  bool put(int index,T &t,int destination=-1){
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
    if constexpr(kind=='s'){
      if(!CT::Tree::prepare(slots[index],t.order,t.alias,destination))return false;
    }
    Sealed<T> blob{};
    if(!blob.crypt(name,t,true) || db.putBytes(name,&blob,sizeof blob)!=sizeof blob)return false;
    // Verify the written slot before changing the in-memory order. The UI
    // is the sole writer. Other entries are still verified on every read.
    T verified{};
    if(!read(index,verified) || verified.order!=t.order){
      load();
      if constexpr(kind=='s')CT::Tree::load();
      return false;
    }
    uint8_t slot=slots[index];
    memmove(slots+1,slots,index);
    slots[0]=slot;
    if(index==count)++count;
    latest=t.order;
    if constexpr(kind=='s')CT::Tree::committed(slot,t.order,t.alias,destination);
    return true;
  }
  bool erase(int index){
    if(index<0 || index>=count)return false;
    char name[4];id(index,name);
    if constexpr(kind=='s')if(CT::Tree::damaged || damaged)return false;
    if(!db.remove(name))return false;
    if constexpr(kind=='s')CT::Tree::committed(slots[index],0,"",0);
    load();return true;
  }
};
inline List<Wifi,6,'w','1'> wifi;
inline List<Login,16,'s','2'> ssh;

inline void migrateSshV1(){
  if(!ready)return;
  for(int i=0;i<5;i++){
    char oldKey[4]={'s','1',char('0'+i),0};
    if(!db.isKey(oldKey))continue;
    Sealed<LoginV1> oldBlob{};
    LoginV1 oldRec{};
    if(db.getBytes(oldKey,&oldBlob,sizeof oldBlob)!=sizeof oldBlob ||
       !oldBlob.crypt(oldKey,oldRec,false) || !oldRec.valid() || !oldRec.order){
      continue;
    }
    // Find first free s2x slot
    char newKey[4]{};
    bool foundSlot=false;
    for(int s=0;s<16;s++){
      newKey[0]='s';newKey[1]='2';newKey[2]=s<10?char('0'+s):char('a'+(s-10));newKey[3]=0;
      if(!db.isKey(newKey)){foundSlot=true;break;}
    }
    if(!foundSlot)break;
    Login rec{};
    rec.order=oldRec.order;
    strlcpy(rec.host,oldRec.host,sizeof rec.host);
    strlcpy(rec.user,oldRec.user,sizeof rec.user);
    strlcpy(rec.finger,oldRec.finger,sizeof rec.finger);
    strlcpy(rec.password,oldRec.password,sizeof rec.password);
    rec.port=oldRec.port;
    rec.alias[0]=0;
    Sealed<Login> newBlob{};
    if(!newBlob.crypt(newKey,rec,true) || db.putBytes(newKey,&newBlob,sizeof newBlob)!=sizeof newBlob)
      continue;
    // Verify migrated record before removing V1 slot.
    Sealed<Login> chkBlob{};
    Login chkRec{};
    if(db.getBytes(newKey,&chkBlob,sizeof chkBlob)==sizeof chkBlob &&
       chkBlob.crypt(newKey,chkRec,false) && chkRec.valid() && chkRec.order==rec.order){
      db.remove(oldKey);
    }
  }
}

inline bool loadPinState(){
  if(!ready || !db.isKey("pin1"))return false;
  Sealed<PinRecord> blob{};
  PinRecord rec{};
  return db.getBytes("pin1",&blob,sizeof blob)==sizeof blob &&
         blob.crypt("pin1",rec,false) && rec.valid();
}
// Only the foreground task accesses preferences. A restore is synchronous:
// build the other namespace first, then commit one bank byte in ctidentity.
inline uint8_t bank;
inline bool openBank(uint8_t index){
  if(ready)db.end();
  ready=db.begin(index?"ctprofilesB":"ctprofiles",false);
  if(ready)bank=index;
  return ready;
}
inline void begin(){
  if(!nameReady)nameReady=nameDb.begin("ctidentity",false);
  uint8_t selected=0;
  bool valid=nameReady && (!nameDb.isKey("bank1") ||
             (nameDb.getBytes("bank1",&selected,1)==1 && selected<=1));
  if(!valid){
    if(ready)db.end();
    ready=false;
  }else if(!ready || selected!=bank)openBank(selected);
  loadDeviceName();
  CT::I18n::init();
  damaged=!ready;
  migrateSshV1();
  wifi.load();ssh.load();CT::Tree::load();
  pinCached=loadPinState();
  if(ready && !pinCached && db.isKey("pin1")){pinCached=true;damaged=true;}
}
inline bool clearProfiles(){
  if(!ready)return false;
  if(!db.clear())return false;
  CT::I18n::init();
  damaged=false;pinCached=false;
  wifi.load();ssh.load();CT::Tree::load();
  return true;
}
inline bool factoryReset(){
  if(!ready || !nameReady)return false;
  uint8_t active=bank;
  bool cleared=openBank(1-active) && db.clear();
  if(!openBank(active) || !cleared || !clearProfiles())return false;
  if(!nameDb.clear())return false;
  CT::RemoteAuth::clearAll();
  CT::TunnelAuth::clearAll();
  begin();
  return ready;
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
inline uint8_t idleMinutes(){
  if(!ready || !db.isKey("pwr1"))return 5;
  uint8_t v=5;
  if(db.getBytes("pwr1",&v,1)!=1)return 5;
  if(v==0 || v==3 || v==5 || v==10 || v==15)return v;
  return 5;
}
inline bool saveIdleMinutes(uint8_t m){
  if(!ready)return false;
  if(m!=0 && m!=3 && m!=5 && m!=10 && m!=15)return false;
  if(db.putBytes("pwr1",&m,1)!=1)return false;
  uint8_t verify=255;
  return db.getBytes("pwr1",&verify,1)==1 && verify==m;
}
inline uint8_t standbyStyle(){
  if(!ready || !db.isKey("stb1"))return 0; // 0 = Desk Clock, 1 = Blank Standby
  uint8_t v=0;
  return db.getBytes("stb1",&v,1)==1 && v<=1?v:0;
}
inline bool saveStandbyStyle(uint8_t style){
  if(!ready || style>1)return false;
  if(db.putBytes("stb1",&style,1)!=1)return false;
  uint8_t verify=255;
  return db.getBytes("stb1",&verify,1)==1 && verify==style;
}
inline bool tutorSeen(){
  if(!ready)return true;
  uint8_t v=0;
  return db.isKey("tut1") && db.getBytes("tut1",&v,1)==1 && v==1;
}
inline bool saveTutorSeen(bool seen){
  if(!ready)return false;
  uint8_t v=seen?1:0;
  if(db.putBytes("tut1",&v,1)!=1)return false;
  uint8_t verify=2;
  return db.getBytes("tut1",&verify,1)==1 && verify==v;
}
inline bool hasPin(){
  return !ready || pinCached; // Unreadable selector must never bypass the lock.
}
inline bool verifyPin(const char *pin){
  if(!ready || !pin || !*pin || !db.isKey("pin1"))return false;
  Sealed<PinRecord> blob{};
  PinRecord rec{};
  if(db.getBytes("pin1",&blob,sizeof blob)!=sizeof blob ||
     !blob.crypt("pin1",rec,false) || !rec.valid())return false;
  uint8_t calc[32]{};
  hashPin(rec.salt,pin,calc);
  uint8_t diff=0;
  for(int i=0;i<32;i++)diff|=uint8_t(calc[i]^rec.hash[i]);
  wipe(calc,sizeof calc);
  return diff==0;
}
inline bool savePin(const char *pin){
  if(!ready || !pin)return false;
  size_t len=strlen(pin);
  if(len<4 || len>6)return false;
  for(size_t i=0;i<len;i++)if(pin[i]<'0' || pin[i]>'9')return false;
  PinRecord rec{};
  esp_fill_random(rec.salt,sizeof rec.salt);
  hashPin(rec.salt,pin,rec.hash);
  rec.active=1;
  Sealed<PinRecord> blob{};
  if(!blob.crypt("pin1",rec,true) || db.putBytes("pin1",&blob,sizeof blob)!=sizeof blob)return false;
  bool ok=verifyPin(pin);
  if(ok)pinCached=true;
  return ok;
}
inline bool readPinRecord(PinRecord &rec){
  if(!ready || !db.isKey("pin1"))return false;
  Sealed<PinRecord> blob{};
  return db.getBytes("pin1",&blob,sizeof blob)==sizeof blob &&
         blob.crypt("pin1",rec,false) && rec.valid();
}
inline bool savePinRecord(PinRecord &rec){
  if(!ready || !rec.valid())return false;
  Sealed<PinRecord> blob{};
  if(!blob.crypt("pin1",rec,true) || db.putBytes("pin1",&blob,sizeof blob)!=sizeof blob)return false;
  PinRecord verify{};
  bool ok=readPinRecord(verify);
  if(ok)pinCached=true;
  return ok;
}
inline bool clearPin(){
  if(!ready)return false;
  bool ok=!db.isKey("pin1") || db.remove("pin1");
  if(ok)pinCached=false;
  return ok;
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
       (user ? !strcmp(user,t.user) : *t.finger!=0))return i;
  }
  return -1;
}
inline int accountByAlias(const char *alias){
  if(!alias || !*alias)return -1;
  for(int i=0;i<ssh.count;i++){
    Login t{};
    if(ssh.read(i,t) && t.alias[0] && !strcmp(alias,t.alias))return i;
  }
  return -1;
}
// A copied login may share its endpoint and user with the original.
inline int selected(const char *alias,const char *host,unsigned port,const char *user){
  int i=accountByAlias(alias);
  return i>=0?i:account(host,port,user);
}
}
