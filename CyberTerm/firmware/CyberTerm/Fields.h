#pragma once
#include <stdint.h>
#include <string.h>

template<unsigned Size> struct InputField {
  char text[Size]{};
  unsigned pos=0;
  void clear(){
    volatile char *p=text;
    for(unsigned i=0;i<sizeof text;i++)p[i]=0;
    pos=0;
  }
  void set(const char *s){
    clear();
    pos=strlen(s);
    if(pos>=sizeof text)pos=sizeof text-1;
    memcpy(text,s,pos);
  }
  unsigned previous(unsigned at) const {
    if(at)--at;
    while(at && (text[at]&0xc0)==0x80)--at;
    return at;
  }
  unsigned following(unsigned at) const {
    if(text[at])++at;
    while((text[at]&0xc0)==0x80)++at;
    return at;
  }
  void edit(uint8_t key,uint8_t mods,char c,unsigned limit=96){
    unsigned n=strlen(text);
    if(mods&0x11){
      if(key==24){clear();return;} // Ctrl+U
      if(key==4){pos=0;return;} // Ctrl+A
      if(key==8){pos=n;return;} // Ctrl+E
      if(key==14){text[pos]=0;return;} // Ctrl+K
      if(key==11 && pos){unsigned prev=previous(pos);memmove(text+prev,text+pos,n-pos+1);pos=prev;return;} // Ctrl+H
      if(key==26 && pos){ // Ctrl+W: delete previous word
        unsigned end=pos;
        while(pos && text[pos-1]==' ')--pos;
        while(pos && text[pos-1]!=' ')--pos;
        memmove(text+pos,text+end,n-end+1);
      }
      return;
    }
    if(mods&0x44)return;
    if(key==80 && pos){pos=previous(pos);return;}
    if(key==79 && pos<n){pos=following(pos);return;}
    if(key==74){pos=0;return;}
    if(key==77){pos=n;return;}
    if(key==42 && pos){pos=previous(pos);key=76;}
    if(key==76 && pos<n){unsigned next=following(pos);memmove(text+pos,text+next,n-next+1);return;}
    if(c>=32 && c<=126 && n<limit && n<sizeof text-1){
      memmove(text+pos+1,text+pos,n-pos+1);text[pos++]=c;
    }
  }
  // Produce a single visible window. Never copy secrets into a display buffer.
  unsigned window(char (&line)[45],bool hide,unsigned width=44) const{
    if(width>44)width=44;
    unsigned edge=width>2?width-2:0;
    unsigned start=pos>edge?pos-edge:0;
    while(start<pos && (text[start]&0xc0)==0x80)++start;
    unsigned n=strlen(text)-start;
    if(n>width)n=width;
    while(n && (text[start+n]&0xc0)==0x80)--n;
    if(hide)memset(line,'*',n);
    else memcpy(line,text+start,n);
    line[n]=0;
    return pos-start;
  }
};
using Field=InputField<97>;
inline unsigned parsePort(const char *p){
  unsigned port=0;
  for(;*p;p++){
    if(*p<'0'||*p>'9')return 0;
    port=port*10+*p-'0';
    if(port>65535)return 0;
  }
  return port;
}
inline bool validHost(const char *p){
  if(!*p || *p=='-' || *p=='.')return false;
  for(;*p;p++){
    if((*p>='a' && *p<='z')||(*p>='A' && *p<='Z')||
       (*p>='0' && *p<='9')||*p=='-'||*p=='.')continue;
    return false;
  }
  return true;
}
