#pragma once
#include <Arduino.h>
#include "src/config/Board.h"
#include <cstdint>
#ifdef ARDUINO_ARCH_ESP32
#include <cmath>
#include "src/services/SharedWire.h"
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

// Optional UI feedback tones via ES8311 speaker output (Waveshare S3-RLCD-4.2).
// Output-only, lazy-initialized on first enable, never blocks UI/keyboard/SSH,
// coalesces rapid move tones, and powers down the amplifier when idle.
namespace Sound {
enum Tone : uint8_t { None=0, Move=1, Confirm=2, Back=3, Error=4 };

#ifdef ARDUINO_ARCH_ESP32
static constexpr int pinMclk=16,pinBclk=9,pinWs=45,pinDout=8,pinPa=46;
static constexpr uint8_t es8311Addr=0x18;
static constexpr uint32_t sampleRate=16000;

inline volatile bool enabled=false;
inline volatile uint32_t generation=0;
inline volatile uint8_t pendingTone=None;
inline bool initialized=false,failed=false,paActive=false;
inline i2s_chan_handle_t txChan=nullptr;
inline TaskHandle_t worker=nullptr;

inline bool writeReg(uint8_t reg,uint8_t val){
  for(int attempt=0;attempt<2;attempt++){
    {
      CT::SharedWire::Guard bus(24);
      if(!bus || !bus.begin())continue;
      Wire.beginTransmission(es8311Addr);
      Wire.write(reg);
      Wire.write(val);
      if(Wire.endTransmission()==0)return true;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return false;
}
inline void writeSilence(unsigned ms){
  if(!txChan)return;
  int16_t zeros[128]{};
  unsigned frames=sampleRate*ms/1000;
  while(frames){
    unsigned n=frames>64?64:frames;
    size_t written=0;
    i2s_channel_write(txChan,zeros,n*2*sizeof(int16_t),&written,pdMS_TO_TICKS(40));
    frames-=n;
  }
}
inline void setPa(bool on){
  if(paActive==on)return;
  if(on){
    writeReg(0x31,0x00); // unmute DAC
    digitalWrite(pinPa,HIGH);
    // DMA holds 4x128 frames (~32 ms) before blocking, and the Class-D amp
    // (NS4150B) + ES8311 unmute ramp need ~100 ms to exit power-up mute.
    // Feed 140 ms of silence so short 35 ms Move tones are never swallowed.
    writeSilence(140);
  }else{
    writeSilence(40);
    digitalWrite(pinPa,LOW);
    writeReg(0x31,0x60); // mute DAC
  }
  paActive=on;
}
inline bool initHardware(){
  if(initialized)return true;
  if(failed)return false;
  pinMode(pinPa,OUTPUT);
  digitalWrite(pinPa,LOW);
  // writeReg initializes Wire under the same guard as environmental reads.
  // Configure I2S0 TX master with MCLK = 256 * 16000 = 4,096,000 Hz.
  i2s_chan_config_t chanCfg=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
  chanCfg.dma_desc_num=4;
  chanCfg.dma_frame_num=128;
  chanCfg.auto_clear=true;
  if(i2s_new_channel(&chanCfg,&txChan,nullptr)!=ESP_OK){failed=true;return false;}
  i2s_std_config_t stdCfg={
    .clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(sampleRate),
    .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO),
    .gpio_cfg={
      .mclk=gpio_num_t(pinMclk),
      .bclk=gpio_num_t(pinBclk),
      .ws=gpio_num_t(pinWs),
      .dout=gpio_num_t(pinDout),
      .din=I2S_GPIO_UNUSED,
      .invert_flags={false,false,false},
    },
  };
  if(i2s_channel_init_std_mode(txChan,&stdCfg)!=ESP_OK ||
     i2s_channel_enable(txChan)!=ESP_OK){
    i2s_del_channel(txChan);txChan=nullptr;failed=true;return false;
  }
  // ES8311 DAC-only slave init (matching Waveshare 07_Audio_Test / 16 kHz, MCLK 4.096 MHz).
  static const uint8_t seq[][2]={
    {0x44,0x08},{0x44,0x08}, // I2C noise immunity
    {0x00,0x1F},             // soft reset
    {0x01,0x30},{0x02,0x00},{0x03,0x10},{0x16,0x24},{0x04,0x20},{0x05,0x00},
    {0x06,0x03},{0x07,0x00},{0x08,0xFF},
    {0x0B,0x00},{0x0C,0x00},{0x10,0x1F},{0x11,0x7F},
    {0x00,0x80},{0x01,0x3F}, // power up CSM, slave mode, MCLK from pin
    {0x09,0x0C},{0x0A,0x4C}, // 16-bit I2S normal, DAC on, ADC tri-state
    {0x13,0x10},{0x1B,0x0A},{0x1C,0x6A},{0x44,0x58},
    {0x0E,0x02},{0x12,0x00},{0x14,0x1A},{0x0D,0x01},
    {0x37,0x08},{0x45,0x00},
    {0x31,0x60}, // start muted
    {0x32,0xC0}, // 0 dB DAC volume
  };
  for(const auto &kv:seq){
    if(!writeReg(kv[0],kv[1])){
      i2s_channel_disable(txChan);i2s_del_channel(txChan);txChan=nullptr;
      failed=true;return false;
    }
  }
  // Allow ES8311 internal VREF / analog bias to settle on first power-up.
  vTaskDelay(pdMS_TO_TICKS(60));
  initialized=true;
  return true;
}
inline bool playSegment(unsigned freqHz,unsigned ms,int16_t amp,uint32_t gen){
  int16_t buf[128]; // 64 stereo frames
  unsigned total=sampleRate*ms/1000;
  unsigned fade=sampleRate*5/1000; // 5 ms envelope to avoid clicks
  if(fade*2>total)fade=total/2;
  float step=2.0f*3.14159265f*float(freqHz)/float(sampleRate);
  float phase=0.0f;
  for(unsigned i=0;i<total;){
    if(!enabled || generation!=gen)return false;
    unsigned chunk=total-i;
    if(chunk>64)chunk=64;
    for(unsigned j=0;j<chunk;j++,i++){
      float env=1.0f;
      if(i<fade)env=float(i)/float(fade);
      else if(i+fade>total)env=float(total-i)/float(fade);
      int16_t s=int16_t(sinf(phase)*float(amp)*env);
      buf[2*j]=s;buf[2*j+1]=s;
      phase+=step;
      if(phase>6.2831853f)phase-=6.2831853f;
    }
    size_t written=0;
    i2s_channel_write(txChan,buf,chunk*2*sizeof(int16_t),&written,pdMS_TO_TICKS(60));
  }
  return enabled && generation==gen;
}
inline void audioTask(void*){
  for(;;){
    uint32_t waitMs=paActive?5000:portMAX_DELAY;
    ulTaskNotifyTake(pdTRUE,paActive?pdMS_TO_TICKS(waitMs):portMAX_DELAY);
    if(!enabled){
      pendingTone=None;
      if(paActive)setPa(false);
      continue;
    }
    Tone t=Tone(pendingTone);
    pendingTone=None;
    if(t==None){
      if(paActive)setPa(false);
      continue;
    }
    if(!initHardware())continue;
    uint32_t gen=generation;
    setPa(true);
    bool ok=true;
    switch(t){
      case Move:
        ok=playSegment(1200,35,14000,gen);
        break;
      case Confirm:
        ok=playSegment(1319,45,16000,gen) && playSegment(1760,65,16000,gen);
        break;
      case Back:
        ok=playSegment(988,45,15000,gen) && playSegment(740,65,15000,gen);
        break;
      case Error:
        ok=playSegment(440,80,18000,gen) && playSegment(330,110,18000,gen);
        break;
      default:break;
    }
    if(!enabled){
      setPa(false);
    }else if(ok){
      // Drain DMA (>32 ms) with silence so the tail of the tone finishes cleanly.
      writeSilence(40);
    }
  }
}
inline bool isEnabled(){return enabled;}
inline bool hardwareFailed(){return failed;}
inline void begin(bool on){
  enabled=on;
  // Never initialize hardware while muted on startup.
}
inline void setEnabled(bool on){
  if(enabled==on)return;
  enabled=on;
  ++generation;
  if(!on){
    pendingTone=None;
    if(worker)xTaskNotifyGive(worker);
    return;
  }
  if(!failed && !worker){
    if(xTaskCreate(audioTask,"ct_sound",3072,nullptr,1,&worker)!=pdPASS){
      worker=nullptr;failed=true;
    }
  }
}
inline void play(Tone t){
  if(!enabled || failed || t==None)return;
  if(!worker){
    if(xTaskCreate(audioTask,"ct_sound",3072,nullptr,1,&worker)!=pdPASS){
      worker=nullptr;failed=true;return;
    }
  }
  // Rapid move tones coalesce into one pending slot; other tones preempt cleanly.
  pendingTone=t;
  if(t!=Move)++generation;
  xTaskNotifyGive(worker);
}
#else
// Host simulation for offline regression tests.
inline bool enabled=false,inited=false,failed=false;
inline unsigned playCount=0,stopCount=0;
inline Tone lastTone=None,pendingTone=None;
inline void simReset(){
  enabled=inited=failed=false;
  playCount=stopCount=0;
  lastTone=pendingTone=None;
}
inline bool isEnabled(){return enabled;}
inline bool hardwareFailed(){return failed;}
inline void begin(bool on){enabled=on;}
inline void setEnabled(bool on){
  if(enabled==on)return;
  enabled=on;
  if(!on){pendingTone=None;++stopCount;}
  else if(!failed)inited=true;
}
inline void play(Tone t){
  if(!enabled || failed || t==None)return;
  inited=true;
  pendingTone=t;
  lastTone=t;
  ++playCount;
}
#endif
}
