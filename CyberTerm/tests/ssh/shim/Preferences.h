#pragma once
#include <map>
struct Preferences {
  std::map<std::string,std::string> bytes;
  unsigned recordReads=0;
  int writesLeft=-1;
  bool failWrite=false,failRemove=false;
  std::map<std::string,std::string> other;
  bool bankB=false;
  void end(){}
  bool begin(const char *name,bool){
    bool b=!strcmp(name,"ctprofilesB");
    if(bankB!=b){bytes.swap(other);bankB=b;}
    return true;
  }
  bool isKey(const char *k){return bytes.count(k)!=0;}
  size_t getBytes(const char *k,void *v,size_t n){
    if(!isKey(k) || bytes.at(k).size()!=n)return 0;
    if(k[0]=='w' || k[0]=='s')++recordReads;
    memcpy(v,bytes.at(k).data(),n);return n;
  }
  size_t putBytes(const char *k,const void *v,size_t n){
    if(failWrite || writesLeft==0)return 0;
    if(writesLeft>0)--writesLeft;
    bytes[k]=std::string((const char*)v,n);return n;
  }
  bool remove(const char *k){if(failRemove || writesLeft==0)return false;
    if(writesLeft>0)--writesLeft;
    return bytes.erase(k)==1;}
  bool clear(){
    if(failRemove || writesLeft==0)return false;
    if(writesLeft>0)--writesLeft;
    bytes.clear();return true;
  }
};
