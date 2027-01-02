#include "Identity.h"
#include "../../Profiles.h"
#include <esp_mac.h>

namespace CT::Identity {
namespace {
uint8_t hardware[6];
uint64_t node;
bool available;

// Type 01 is always the six factory Base MAC bytes in eFuse API order.
bool readHardwareId(uint8_t (&id)[6]){
  if(esp_efuse_mac_get_default(id)!=ESP_OK)return false;
  uint8_t any=0,all=0xff;
  for(uint8_t b:id){any|=b;all&=b;}
  return any && all!=0xff;
}
bool format(char *out,size_t size,bool mac,unsigned bytes){
  if(!out || !size)return false;
  *out=0;
  if(!available || size<(mac?3*bytes:4+2*bytes))return false;
  constexpr char hex[]="0123456789ABCDEF";
  if(!mac){memcpy(out,"CT-",3);out+=3;}
  for(unsigned i=0;i<bytes;++i){
    if(mac && i)*out++=':';
    uint8_t b=mac?hardware[i]:uint8_t(node>>(56-8*i));
    *out++=hex[b>>4];*out++=hex[b&15];
  }
  *out=0;
  return true;
}
bool formatDefaultNetworkHostname(char *out,size_t size){
  constexpr size_t prefixLen=sizeof Profiles::defaultName-1;
  if(!available){
    if(size<=prefixLen)return false;
    memcpy(out,Profiles::defaultName,prefixLen+1);
    return true;
  }
  if(size<prefixLen+8)return false;
  constexpr char hex[]="0123456789ABCDEF";
  memcpy(out,Profiles::defaultName,prefixLen);
  char *p=out+prefixLen;
  *p++='-';
  for(unsigned i=3;i<6;++i){
    *p++=hex[hardware[i]>>4];
    *p++=hex[hardware[i]&15];
  }
  *p=0;
  return true;
}
}

bool init(){
  if(available)return true;
  if(!readHardwareId(hardware))return false;
  // Frozen v1 encoding: ASCII domain (no NUL), one type byte, raw ID.
  constexpr char prefix[]="CyberTerm:NodeID:v1\x01";
  uint8_t input[sizeof prefix-1+sizeof hardware],digest[32];
  memcpy(input,prefix,sizeof prefix-1);
  memcpy(input+sizeof prefix-1,hardware,sizeof hardware);
  Profiles::sha256(input,sizeof input,digest);
  for(unsigned i=0;i<8;++i)node=(node<<8)|digest[i];
  available=true;
  return true;
}
uint64_t nodeId(){return node;}
const char *name(){return Profiles::deviceName;}
bool setName(const char *value){return Profiles::saveDeviceName(value);}
bool formatHardwareId(char *out,size_t size){return format(out,size,true,6);}
bool formatNodeId(char *out,size_t size){return format(out,size,false,8);}
bool formatShortId(char *out,size_t size){return format(out,size,false,4);}
bool formatNetworkHostname(char *out,size_t size){
  if(!out || !size)return false;
  *out=0;
  const char *raw=Profiles::deviceName;
  if(!raw || !*raw || !strcmp(raw,Profiles::defaultName))
    return formatDefaultNetworkHostname(out,size);
  char cleaned[sizeof Profiles::deviceName]{};
  size_t n=0;
  for(const char *p=raw;*p && n+1<sizeof cleaned;++p){
    char c=(*p=='_')?'-':*p;
    if(!n && c=='-')continue;
    cleaned[n++]=c;
  }
  while(n && cleaned[n-1]=='-')--n;
  cleaned[n]=0;
  if(!n)return formatDefaultNetworkHostname(out,size);
  if(size<=n)return false;
  memcpy(out,cleaned,n+1);
  return true;
}
}
