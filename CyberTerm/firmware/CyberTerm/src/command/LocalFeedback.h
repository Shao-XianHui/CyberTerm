#pragma once
#include "Engine.h"
#include <stdio.h>

namespace CT::LocalFeedback {
// The screen may display a measurement instead of its status text.
// Protocol framing and command results must never depend on this translation.
constexpr bool errorTone(Status status){
  return status==Status::Invalid || status==Status::Failed || status==Status::Unknown ||
         status==Status::Denied || status==Status::Busy;
}
inline const char *message(const Result &r,char (&output)[48]){
  if(!r.unit)return r.message;
  snprintf(output,sizeof output,"%ld %s",long(r.value),r.unit);
  return output;
}
}
