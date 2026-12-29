#pragma once
#include "Editor.h"

namespace CT::Objects {
// Advance once per launcher poll. No worker, extra terminal or persistent
// I/O buffer. A copy owns its temporary file only after exclusive open.
struct FileTask {
  Path src{},dst{},temp{};
  S::WriteStream stream;
  size_t size=0,pos=0;
  uint64_t stamp=0;
  uint32_t generation=S::generation;
  bool owned=false,newline=true;
  char buf[4097];

  Result begin(const char *path,size_t bytes,const char *cwd,const char *target){
    strcpy(src,path);size=bytes;
    if(!target)return size>65536?Result{Status::Denied,CT_TEXT(CatLimit)}:Result{};
    if(size>1048576)return {Status::Denied,CT_TEXT(FileTooLarge)};
    bool isDir;size_t current;
    if(S::statPath(src,isDir,current,&stamp)!=S::Error::Ok || isDir || current!=size)
      return {Status::Failed,CT_TEXT(EdStale)};
    if(!sdPath(cwd,target,dst))return result(S::Error::InvalidPath);
    bool dir=false;size_t len;
    auto e=S::statPath(dst,dir,len);
    if(e==S::Error::Ok){
      if(!dir)return result(S::Error::AlreadyExists);
      const char *base=strrchr(src,'/');
      Path joined;
      if(!S::joinPath(dst,base?base+1:src,joined,sizeof joined))return result(S::Error::InvalidPath);
      strcpy(dst,joined);
      e=S::statPath(dst,dir,len);
    }else if(trailing(target))return result(S::Error::NotDir);
    if(e==S::Error::Ok || !strcasecmp(src,dst))return result(S::Error::AlreadyExists);
    if(e!=S::Error::NotFound)return result(e);
    e=checkParent(dst);
    if(e!=S::Error::Ok)return result(e);
    if(!S::tempName(dst,"tmp",temp))return result(S::Error::InvalidPath);
    e=S::openWrite(temp,stream);
    owned=e==S::Error::Ok;
    return result(e);
  }
  Result step(Print write){
    if(generation!=S::generation)return result(S::Error::NoCard);
    if(pos<size){
      size_t cap=owned?4096:192,got=0,total=0;
      if(size-pos<cap)cap=size-pos;
      auto e=S::readChunk(src,pos,buf,cap,got,total);
      if(e!=S::Error::Ok)return result(e);
      if(got!=cap || total!=size || S::generation!=generation)return {Status::Failed,CT_TEXT(EdStale)};
      if(owned){
        e=S::writeChunk(stream,reinterpret_cast<uint8_t*>(buf),got);
        if(e!=S::Error::Ok)return result(e);
      }else{
        char out[385];size_t n=0,i=0;
        while(i<got){
          int k=utf8(buf+i,got-i);
          if(!k && pos+got<size)break;
          if(k<=0)return {Status::Invalid,CT_TEXT(EdText)};
          char c=buf[i];
          if(c=='\r'){
            if(i+1==got && pos+got<size)break;
            if(i+1<got && buf[i+1]=='\n'){++i;continue;}
          }
          newline=c=='\n';
          if(newline){out[n++]='\r';out[n++]='\n';}
          else if(c!='\t' && control(buf+i))out[n++]='?';
          else{memcpy(out+n,buf+i,k);n+=k;}
          i+=k;
        }
        got=i;out[n]=0;write(out);
      }
      pos+=got;
      if(pos<size)return {Status::Pending};
    }
    if(!owned)return {};
    auto e=S::closeWrite(stream,true);
    if(e!=S::Error::Ok)return result(e);
    bool dir;size_t len;
    uint64_t current=0;
    if(S::statPath(src,dir,len,&current)!=S::Error::Ok || dir || len!=size ||
       stamp!=current || generation!=S::generation)
      return {Status::Failed,CT_TEXT(EdStale)};
    e=S::renamePath(temp,dst); // refuses an intervening destination
    if(e==S::Error::Ok)owned=false;
    return result(e);
  }
  void cleanup(Print print){
    if(!newline)print("");
    if(!owned)return;
    auto e=stream.impl?S::closeWrite(stream,false):S::removePath(temp,generation);
    if(e!=S::Error::Ok){print(CT_TEXT(RecoverFile));print(temp);}
  }
};
}
