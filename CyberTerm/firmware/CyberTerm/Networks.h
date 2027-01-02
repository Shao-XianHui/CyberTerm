#pragma once
#include "src/services/I18n.h"
#include "src/services/Identity.h"
#include <WiFi.h>
#include "Profiles.h"

// All transitions run on the UI task. Automatic attempts never change pages.
namespace Net {
enum State { Off, Idle, Scanning, Joining, Online, Retry };
enum Event { None, Joined, Failed, Lost };
inline State state=Off;
inline bool changed=true,manual=false,enabled=true,saved=false;
inline int next=0;
inline uint32_t since;
inline char ssid[33]{},pending[64]{};
inline bool online(){return state==Online;}
inline const char *status(){
  switch(state){
    case Online:return CT_TEXT(WiFiOnline);
    case Scanning:return CT_TEXT(WiFiScan);
    case Joining:return CT_TEXT(WiFiJoining);
    case Retry:return CT_TEXT(WiFiRetry);
    case Idle:return CT_TEXT(WiFiIdle);
    default:return CT_TEXT(WiFiOff);
  }
}
inline void set(State s){state=s;since=millis();changed=true;}
inline void clear(){Profiles::wipe(pending,sizeof pending);manual=false;}
inline void off(){
  enabled=false;clear();
  if(state!=Off){WiFi.scanDelete();WiFi.disconnect(true,false);WiFi.mode(WIFI_OFF);}
  ssid[0]=0;set(Off);
}
inline void syncHostname(){
  char host[32]{};
  if(!CT::Identity::formatNetworkHostname(host,sizeof host))return;
  WiFi.setHostname(host);
  WiFi.STA.setHostname(host);
}
inline bool radio(){
  WiFi.persistent(false);
  syncHostname();
  if(!WiFi.mode(WIFI_STA))return false;
  WiFi.setAutoReconnect(false);
  syncHostname();
  return true;
}
inline void idle(){
  clear();next=0;enabled=true;set(Idle);
}
inline bool scan(){
  if(!radio())return false;
  clear();enabled=true;
  WiFi.disconnect(false,false);
  WiFi.scanDelete();WiFi.setScanTimeout(15000);
  set(Scanning);
  return WiFi.scanNetworks(true,false,false,180)!=WIFI_SCAN_FAILED;
}
inline void join(const char *name,const char *password,bool explicitJoin){
  clear();enabled=true;manual=explicitJoin;
  strlcpy(ssid,name,sizeof ssid);
  if(manual)strlcpy(pending,password,sizeof pending);
  set(Joining);
  if(!radio()){since-=21000;return;}
  WiFi.disconnect(false,false);
  WiFi.setMinSecurity(*password?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN);
  // WiFi.begin() can report the previous AP's failure while this attempt
  // has just started. Check the request itself, then poll the live link.
  if(!WiFi.STA.begin() || !WiFi.STA.connect(ssid,*password?password:nullptr))since-=21000;
}
inline Event poll(bool allowAuto){
  if(online() && !WiFi.isConnected()){
    idle();return Lost;
  }
  if(state==Joining){
    if(WiFi.isConnected() && !strcmp(WiFi.SSID().c_str(),ssid)){
      bool explicitJoin=manual;
      if(manual){
        Profiles::Wifi w{};
        strlcpy(w.name,ssid,sizeof w.name);strlcpy(w.password,pending,sizeof w.password);
        int index=Profiles::network(ssid);
        Profiles::Wifi old{};
        saved=(index==0 && Profiles::wifi.read(0,old) && !strcmp(w.password,old.password)) ||
               Profiles::wifi.put(index,w);
      }else if(next>1){
        Profiles::Wifi fallback{};
        if(Profiles::wifi.read(next-1,fallback) && !strcmp(fallback.name,ssid))
          Profiles::wifi.put(next-1,fallback);
      }
      clear();next=0;set(Online);
      return explicitJoin?Joined:None;
    }
    uint32_t elapsed=millis()-since;
    if(elapsed>(manual?20000u:9000u) || (elapsed>1200 && WiFi.status()==WL_CONNECT_FAILED)){
      bool explicitJoin=manual;
      WiFi.disconnect(false,false);clear();set(Idle);
      if(explicitJoin){next=0;return Failed;}
    }
  }
  if(!allowAuto || !enabled || !Profiles::wifi.count)return None;
  if(state==Retry && millis()-since>=30000)idle();
  if(state==Idle || state==Off){
    if(next>=Profiles::wifi.count){set(Retry);return None;}
    Profiles::Wifi w{};
    if(Profiles::wifi.read(next++,w))join(w.name,w.password,false);
  }
  return None;
}
}
