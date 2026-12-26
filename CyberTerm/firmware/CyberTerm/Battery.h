#pragma once
#include <stdint.h>
#include <stdio.h>
#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#endif

// Waveshare ESP32-S3-RLCD-4.2 battery ADC (ADC1_CH3, 1:3 voltage divider, 3.0V-4.12V).
namespace Battery {
static constexpr int LowThreshold = 15;
inline bool inited,present,changed,lowAlert,lowAlerted;
inline int pct=-1,lastReportedPct=-1;
inline unsigned millivolts;
inline uint32_t lastSample;
inline char labelText[8]="";
inline unsigned samples[8];
inline uint8_t sampleCount,sampleIdx;

#ifdef ARDUINO_ARCH_ESP32
inline adc_oneshot_unit_handle_t unitHandle;
inline adc_cali_handle_t caliHandle;
inline bool caliOk;
#endif

inline void updateState(unsigned mv){
  millivolts=mv;
  // Below 2.5V indicates USB-only power without a connected LiPo battery.
  bool hasBat=(mv>=2500 && mv<=4600);
  int nextPct=-1;
  if(hasBat){
    if(mv<=3000)nextPct=0;
    else if(mv>=4120)nextPct=100;
    else nextPct=int(((mv-3000)*100u)/1120u);
  }
  bool wasLow=(present && pct>=0 && pct<=LowThreshold);
  bool isLow=(hasBat && nextPct>=0 && nextPct<=LowThreshold);
  if(isLow && !wasLow && !lowAlerted){lowAlert=true;lowAlerted=true;}
  if(!isLow && nextPct>LowThreshold+3)lowAlerted=false;
  bool pctMoved=(hasBat!=present) ||
    (hasBat && (lastReportedPct<0 || (nextPct-lastReportedPct>=2) || (lastReportedPct-nextPct>=2) ||
                (nextPct<=LowThreshold)!=(lastReportedPct<=LowThreshold)));
  present=hasBat;
  pct=nextPct;
  if(pctMoved){
    lastReportedPct=nextPct;
    if(present)snprintf(labelText,sizeof labelText,"%d%%",pct);
    else labelText[0]=0;
    changed=true;
  }
}

inline unsigned readRawMv(){
#ifdef ARDUINO_ARCH_ESP32
  if(!unitHandle)return 0;
  int raw=0,mv=0;
  if(adc_oneshot_read(unitHandle,ADC_CHANNEL_3,&raw)!=ESP_OK)return 0;
  if(caliOk && adc_cali_raw_to_voltage(caliHandle,raw,&mv)==ESP_OK)
    return unsigned(mv)*3u;
  return unsigned((uint64_t(raw)*3300u*3u)/4095u);
#else
  return millivolts;
#endif
}

inline void begin(){
  if(inited)return;
  inited=true;
  sampleCount=sampleIdx=0;
  lastSample=0;
#ifdef ARDUINO_ARCH_ESP32
  adc_oneshot_unit_init_cfg_t initCfg{};
  initCfg.unit_id=ADC_UNIT_1;
  if(adc_oneshot_new_unit(&initCfg,&unitHandle)==ESP_OK){
    adc_oneshot_chan_cfg_t chanCfg{};
    chanCfg.bitwidth=ADC_BITWIDTH_12;
    chanCfg.atten=ADC_ATTEN_DB_12;
    if(adc_oneshot_config_channel(unitHandle,ADC_CHANNEL_3,&chanCfg)!=ESP_OK){
      adc_oneshot_del_unit(unitHandle);unitHandle=nullptr;
    }else{
      adc_cali_curve_fitting_config_t caliCfg{};
      caliCfg.unit_id=ADC_UNIT_1;
      caliCfg.atten=ADC_ATTEN_DB_12;
      caliCfg.bitwidth=ADC_BITWIDTH_12;
      caliOk=(adc_cali_create_scheme_curve_fitting(&caliCfg,&caliHandle)==ESP_OK);
    }
  }
  unsigned mv=readRawMv();
  if(mv){
    samples[0]=mv;sampleCount=1;sampleIdx=1;
    updateState(mv);
  }
#endif
}

inline void poll(){
#ifdef ARDUINO_ARCH_ESP32
  if(!inited || !unitHandle)return;
  uint32_t now=millis();
  if(lastSample && now-lastSample<10000)return;
  lastSample=now?now:1;
  unsigned mv=readRawMv();
  if(!mv)return;
  samples[sampleIdx]=mv;
  sampleIdx=(sampleIdx+1)&7;
  if(sampleCount<8)++sampleCount;
  unsigned sum=0;
  for(uint8_t i=0;i<sampleCount;i++)sum+=samples[i];
  updateState(sum/sampleCount);
#endif
}

inline bool available(){return present;}
inline int percent(){return pct;}
inline unsigned voltageMv(){return millivolts;}
inline bool isLow(){return present && pct>=0 && pct<=LowThreshold;}
inline const char *text(){return labelText;}
inline bool consumeChanged(){bool v=changed;changed=false;return v;}
inline bool consumeLowAlert(){bool v=lowAlert;lowAlert=false;return v;}

#ifndef ARDUINO_ARCH_ESP32
inline void simReset(){
  inited=present=changed=lowAlert=lowAlerted=false;
  pct=lastReportedPct=-1;millivolts=0;lastSample=0;
  labelText[0]=0;sampleCount=sampleIdx=0;
}
inline void simSetMv(unsigned mv){updateState(mv);}
#endif
}
