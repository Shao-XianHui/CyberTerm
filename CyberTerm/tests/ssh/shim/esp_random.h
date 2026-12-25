#pragma once
#include <bcrypt.h>
inline void esp_fill_random(uint8_t *p,size_t n){
  assert(BCryptGenRandom(nullptr,p,n,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0);
}
