#pragma once
#include <winsock2.h>
#include <windows.h>
#include <cstring>
#include <cstdio>
#include <thread>
#include <chrono>
#include <deque>
#include <mutex>
#include <cassert>
#include <string>
using std::string;
using std::mutex;
using std::deque;
using std::lock_guard;
#ifdef CT_FAKE_TIME
inline unsigned fakeTime=100;
inline unsigned millis(){return fakeTime;}
#else
inline unsigned millis(){return GetTickCount();}
#endif
inline uint32_t micros(){return millis()*1000U;}
using TickType_t=unsigned;
inline void vTaskDelay(unsigned n){Sleep(n);}
inline void delay(unsigned n){Sleep(n);}
#define pdMS_TO_TICKS(x) (x)
#define pdPASS 1
inline bool failTask=false;
inline int failBufferSize=0,liveBuffers=0,liveWorkspaces=0;
inline int xTaskCreate(void(*fn)(void*),const char*,int,void*arg,int,void*){
 if(failTask)return 0;
 std::thread(fn,arg).detach();return 1;
}
inline void vTaskDelete(void*){}
inline size_t strlcpy(char *dest,const char *src,size_t len){snprintf(dest,len,"%s",src);return strlen(src);}
struct Buffer {mutex m; deque<char> q; size_t size;};
using StreamBufferHandle_t=Buffer*;
inline Buffer* xStreamBufferCreate(int len,int){
 if(len==failBufferSize)return nullptr;
 auto b=new Buffer;b->size=len;++liveBuffers;return b;
}
inline size_t xStreamBufferSpacesAvailable(Buffer*b){lock_guard<mutex> l(b->m);return b->size-b->q.size();}
inline size_t xStreamBufferSend(Buffer*b,const void *p,size_t n,int){
 lock_guard<mutex> l(b->m);if(b->size-b->q.size()<n)return 0;
 b->q.insert(b->q.end(),(char*)p,(char*)p+n);return n;
}
inline size_t xStreamBufferReceive(Buffer*b,void*p,size_t len,int wait){
 if(wait)Sleep(2);
 lock_guard<mutex> l(b->m);
 size_t i=0;
 while(i<len && !b->q.empty()){((char*)p)[i++]=b->q.front();b->q.pop_front();}
 return i;
}
inline void vStreamBufferDelete(Buffer*b){--liveBuffers;delete b;}
enum {WIFI_OFF,WIFI_STA,WIFI_AUTH_OPEN,WIFI_AUTH_WPA2_PSK,WIFI_AUTH_WPA_WPA2_PSK,WIFI_AUTH_WPA3_PSK,WIFI_AUTH_WPA2_WPA3_PSK,WL_CONNECT_FAILED,WIFI_SCAN_FAILED=-2};
struct MockAddr{
 string value;
 string toString() const {return value;}
};
struct MockWiFi{
 string current;
 string ip="127.0.0.1",mask="255.255.255.0",gw="127.0.0.1";
 int channel(){return 6;}
 MockAddr gatewayIP() const {return {gw};}
 MockAddr subnetMask() const {return {mask};}
 string SSID(){return current;}
 bool on=false,sleep=true;
 int currentMode=WIFI_OFF;
 string defaultHostname,staHostname;
 bool setHostname(const char *name){
   if(!name || !*name)return false;
   defaultHostname=name;
   return true;
 }
 const char *getHostname() const {return defaultHostname.c_str();}
 int getMode() const {return currentMode;}
 void setSleep(bool enabled){sleep=enabled;}
 int getSleep(){return sleep?1:0;}
 int RSSI(){return -40;}
 void scanDelete(){}
 void disconnect(bool,bool){on=false;}
 void persistent(bool persistent){assert(!persistent);}
 bool mode(int m){
   if(m==WIFI_STA && currentMode!=WIFI_STA)staHostname=defaultHostname;
   if(m==WIFI_OFF)staHostname.clear();
   currentMode=m;
   return true;
 }
 void setAutoReconnect(bool){}
 void setScanTimeout(int){}
 int scanNetworks(bool,bool,bool,int){return -1;}
 int scanResult=1;
 int scanComplete(){return scanResult;}
 int encryptionType(int){return WIFI_AUTH_WPA2_PSK;}
 string SSID(int){return "loopback";}
 void setMinSecurity(int){}
 struct MockSTA{
   MockWiFi &parent;
   bool begin(){return true;}
   bool connect(const char *name,const char *pwd){return parent.connect(name,pwd);}
   bool setHostname(const char *name){
     if(parent.currentMode!=WIFI_STA || !name || !*name)return false;
     parent.staHostname=name;
     return true;
   }
   const char *getHostname() const {return parent.staHostname.c_str();}
 } STA{*this};
 bool begin(){return true;}
 bool connect(const char* name,const char *pwd){
   current=name;assert(pwd && !strcmp(pwd,"example-test"));
   on=current!="offline";return on;
 }
 bool isConnected(){return on;}
 int status(){return 0;}
 MockAddr localIP() const {return {ip};}
 string toString() const {return ip;}
 int RSSI(int){return -34;}
};
inline MockWiFi WiFi;
constexpr int WIFI_PS_NONE=0;
inline struct FakeESP{
 unsigned maxAllocHeap=32768, freeHeap=90000;
 unsigned getMaxAllocHeap(){return maxAllocHeap;} unsigned getFreeHeap(){return freeHeap;} unsigned getMinFreeHeap(){return 64000;} unsigned freePsram=8000000; unsigned getFreePsram(){return freePsram;}
 unsigned getFlashChipSize(){return 16<<20;} unsigned getCpuFreqMHz(){return 240;}
 unsigned getPsramSize(){return 8<<20;} unsigned getSketchSize(){return 1700000;}
 unsigned restarts=0; void restart(){++restarts;}
} ESP;
