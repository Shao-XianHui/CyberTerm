#pragma once
#include "../command/Engine.h"
#include "Storage.h"
#include "ConnectionTree.h"
#include <string.h>
#include <stdio.h>

namespace CT::Objects {
namespace S=Storage;
using Path=char[S::MaxPath];
inline Result result(Tree::Error e){
  switch(e){
    case Tree::Error::Ok:return {};
    case Tree::Error::Unchanged:return {Status::Ok,nullptr,0,1};
    case Tree::Error::Full:return {Status::Failed,CT_TEXT(GroupLimit)};
    case Tree::Error::NotEmpty:return {Status::Denied,CT_TEXT(DirectoryNotEmpty)};
    case Tree::Error::Exists:return {Status::Failed,CT_TEXT(AlreadyExists)};
    case Tree::Error::Missing:return {Status::Failed,CT_TEXT(FileOrFolderNotFound)};
    case Tree::Error::Storage:return {Status::Failed,CT_TEXT(NvsError)};
    default:return {Status::Invalid,CT_TEXT(InvalidCtPath)};
  }
}
inline Result result(S::Error e){
  if(e==S::Error::Ok)return {};
  return {e==S::Error::InvalidPath?Status::Invalid:Status::Failed,S::errorMessage(e)};
}
// A single unquoted legacy path may contain spaces. Two operands require
// explicit quotes around spaces. Do not interpret escapes in ordinary paths.
template<size_t N> inline bool operand(const char *&s,char (&out)[N],bool pair){
  while(*s==' ')++s;
  bool quoted=*s=='"';
  if(quoted)++s;
  size_t n=0;
  while(*s && (quoted?*s!='"':(!pair || *s!=' '))){
    if(n+1>=sizeof out || *s=='"')return false;
    if(quoted && *s=='\\'){
      ++s;
      if(*s!='"' && *s!='\\')return false;
    }
    out[n++]=*s++;
  }
  if(quoted && (*s++!='"' || (*s && *s!=' ')))return false;
  out[n]=0;
  while(*s==' ')++s;
  return n>0;
}
template<size_t N> inline bool parse(const char *s,char (&a)[N],char (*b)[N]=nullptr){
  return operand(s,a,b) && (!b || operand(s,*b,true)) && !*s;
}
inline bool trailing(const char *s){return *s && s[strlen(s)-1]=='/';}
inline bool pseudo(const char *s){
  size_t n=strlen(s);
  while(n && s[n-1]=='/')--n;
  size_t start=n;
  while(start && s[start-1]!='/')--start;
  return !n || (n-start==1 && s[start]=='.') ||
         (n-start==2 && s[start]=='.' && s[start+1]=='.');
}
inline bool sdPath(const char *cwd,const char *s,Path &out){
  if(!*s || strlen(s)>=sizeof out || strchr(s,':'))return false;
  if(*s=='~' && (s[1]==0 || s[1]=='/')){cwd="cyberterm";++s;}
  else if(*s=='~')return false;
  else if(*s=='/')cwd="";
  size_t len=strlen(cwd);
  memcpy(out,cwd,len+1);
  while(*s){
    if(*s=='/'){++s;continue;}
    size_t n=strcspn(s,"/");
    if(n==1 && *s=='.'){++s;continue;}
    if(n==2 && !strncmp(s,"..",2)){
      while(len && out[len-1]!='/')--len;
      if(len)--len;
      out[len]=0;s+=n;continue;
    }
    if(n>=S::MaxName || len+!!len+n>=sizeof out)return false;
    if(len)out[len++]='/';
    memcpy(out+len,s,n);len+=n;out[len]=0;s+=n;
  }
  Path check;
  return S::normalizePath(out,check,sizeof check) && !strcmp(out,check);
}
inline S::Error checkParent(const char *p){
  Path up;
  if(!S::parentPath(p,up,sizeof up))return S::Error::InvalidPath;
  bool dir;size_t bytes;
  auto e=S::statPath(up,dir,bytes);
  return e==S::Error::Ok && !dir?S::Error::NotDir:e;
}
inline Result moveSd(const char *cwd,const char *a,const char *b){
  Path src,dst;
  if(!sdPath(cwd,a,src) || !*src || !sdPath(cwd,b,dst))return result(S::Error::InvalidPath);
  bool dir=false,folder=false;size_t size=0;
  auto e=S::statPath(src,dir,size);
  if(e!=S::Error::Ok)return result(e);
  if(!dir && trailing(a))return result(S::Error::NotDir);
  e=S::statPath(dst,folder,size);
  if(e==S::Error::Ok){
    if(!strcmp(src,dst))return dir?result(S::Error::InvalidPath):result(Tree::Error::Unchanged);
    if(!folder)return result(S::Error::AlreadyExists);
    const char *base=strrchr(src,'/');
    Path joined;
    if(!S::joinPath(dst,base?base+1:src,joined,sizeof joined))return result(S::Error::InvalidPath);
    strcpy(dst,joined);
  }else if(e!=S::Error::NotFound)return result(e);
  else if(trailing(b) && !dir)return result(S::Error::NotDir);
  if(dir && !strncasecmp(src,dst,strlen(src)) && dst[strlen(src)]=='/')return result(S::Error::InvalidPath);
  e=checkParent(dst);
  return result(e==S::Error::Ok?S::renamePath(src,dst):e);
}
}
