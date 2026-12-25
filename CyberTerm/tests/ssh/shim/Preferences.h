#pragma once
#include <map>
struct Preferences {
  std::map<std::string,std::string> bytes;
  bool begin(const char*,bool){return true;}
  bool isKey(const char *k){return bytes.count(k)!=0;}
  size_t getBytes(const char *k,void *v,size_t n){
    if(!isKey(k) || bytes.at(k).size()!=n)return 0;
    memcpy(v,bytes.at(k).data(),n);return n;
  }
  size_t putBytes(const char *k,const void *v,size_t n){
    bytes[k]=std::string((const char*)v,n);return n;
  }
  bool remove(const char *k){return bytes.erase(k)==1;}
};
