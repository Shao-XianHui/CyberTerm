#pragma once
#include <U8g2lib.h>
#include <cstdio>
#include <cstring>
#include "src/services/Identity.h"
#include "TextRenderer.h"

namespace CT {
// Fit the ASCII name to the current font, keeping the status suffix intact.
inline void drawDeviceLabel(U8G2 *g,int x,int y,int right,const char *suffix=""){
  const char *name=Identity::name();
  char line[64];
  int n=int(strlen(name));
  snprintf(line,sizeof line,"%s%s",name,suffix);
  if(Text::width(g,line)>right-x){
    for(n-=3;n>=0;--n){
      snprintf(line,sizeof line,"%.*s...%s",n,name,suffix);
      if(Text::width(g,line)<=right-x)break;
    }
    if(n<0)return;
  }
  Text::draw(g,x,y,line,right-x);
}
}
