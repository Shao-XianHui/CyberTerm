#pragma once
#include <Arduino.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#ifdef ARDUINO_ARCH_ESP32
#include <esp_sntp.h>
#endif

// Asynchronous SNTP clock (UTC+8, 24-hour HH:mm). Never writes NVS and never
// blocks UI, keyboard, Wi-Fi, or SSH. Shows "--:--" until the first valid sync.
namespace Clock {
inline bool synced=false,started=false,changed=false;
inline int lastMinute=-1;
inline char label[6]="--:--";
inline uint32_t lastRetryAt=0;

inline const char *text(){return label;}
inline bool isSynced(){return synced;}
inline bool consumeChanged(){bool v=changed;changed=false;return v;}

#ifdef ARDUINO_ARCH_ESP32
inline volatile bool syncNotified=false;
inline void onTimeSync(struct timeval *){syncNotified=true;}

inline void configure(){
  if(started)return;
  started=true;
  sntp_set_time_sync_notification_cb(onTimeSync);
  configTzTime("CST-8","ntp.aliyun.com","pool.ntp.org","time.cloudflare.com");
  lastRetryAt=millis();
}
inline void onOnline(){
  if(!started){configure();return;}
  if(!synced && millis()-lastRetryAt>=60000){
    esp_sntp_restart();
    lastRetryAt=millis();
  }
}
inline bool currentLocal(struct tm &out){
  if(syncNotified){synced=true;syncNotified=false;}
  if(!synced)return false;
  time_t now=time(nullptr);
  if(now<1700000000)return false;
  localtime_r(&now,&out);
  return true;
}
#else
// Host simulation hooks for offline verification (no wall-clock dependency).
inline bool simSynced=false;
inline time_t simEpoch=0;
inline uint32_t simBaseMs=0;
inline unsigned startCalls=0,restartCalls=0;
inline void simReset(){
  synced=started=changed=simSynced=false;
  lastMinute=-1;strcpy(label,"--:--");
  lastRetryAt=simBaseMs=0;simEpoch=0;startCalls=restartCalls=0;
}
inline void simSync(time_t utcEpoch){
  simEpoch=utcEpoch;simBaseMs=millis();simSynced=true;synced=true;
}
inline void simAdvanceSeconds(time_t delta){simEpoch+=delta;}
inline void onOnline(){
  if(!started){started=true;++startCalls;lastRetryAt=millis();return;}
  if(!synced && millis()-lastRetryAt>=60000){++restartCalls;lastRetryAt=millis();}
}
inline bool currentLocal(struct tm &out){
  if(!simSynced)return false;
  time_t local=simEpoch+8*3600+time_t((millis()-simBaseMs)/1000);
#ifdef _WIN32
  gmtime_s(&out,&local);
#else
  gmtime_r(&local,&out);
#endif
  return true;
}
#endif

inline void poll(bool online){
  if(online)onOnline();
  struct tm t{};
  if(!currentLocal(t)){
    if(strcmp(label,"--:--")){
      strcpy(label,"--:--");lastMinute=-1;changed=true;
    }
    return;
  }
  int minute=t.tm_hour*60+t.tm_min;
  if(minute!=lastMinute){
    lastMinute=minute;
    snprintf(label,sizeof label,"%02d:%02d",t.tm_hour,t.tm_min);
    changed=true;
  }
}
}
