#pragma once
#include <stdint.h>
#include <string.h>
#define ESP_OK 0
inline uint8_t testBaseMac[6]={0x02,0x11,0x22,0x33,0x44,0x55};
inline int testMacStatus=ESP_OK;
inline int esp_efuse_mac_get_default(uint8_t *mac){
  memcpy(mac,testBaseMac,sizeof testBaseMac);
  return testMacStatus;
}
