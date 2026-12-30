#include "../../Profiles.h"
#include "ConnectionTree.h"

namespace CT::Tree {
static Layout layout;
static Catalog catalog;
bool damaged;
uint32_t revision;

static bool directory(const Layout &l,int id){
  return !id || (group(id) && l.groups[id-1].name[0]);
}
static bool present(int id){
  return id<17?directory(layout,id):id<Up && catalog.orders[id-17];
}
const char *name(int id){
  if(!id || !present(id))return "";
  return group(id)?layout.groups[id-1].name:catalog.aliases[id-17];
}
int parent(int id){
  if(!id || !present(id))return Root;
  return group(id)?layout.groups[id-1].parent:layout.parents[id-17];
}
int accountIndex(int id){
  for(int i=0;i<Profiles::ssh.count;i++)if(leaf(Profiles::ssh.slot(i))==id)return i;
  return -1;
}
int groups(){
  int n=0;
  for(auto &g:layout.groups)if(*g.name)++n;
  return n;
}
static bool conflict(const Layout &l,int parent,const char *s,int skip=-1){
  if(!*s)return false;
  for(int i=0;i<Limit;i++){
    const auto &g=l.groups[i];
    if(i!=skip && g.parent==parent && !strcmp(s,g.name))return true;
  }
  return false;
}
static bool allowed(const Layout &l,const Catalog &c,int slot,int dir,const char *s){
  if(!directory(l,dir) || !Profiles::validAlias(s) || conflict(l,dir,s))return false;
  if(*s)for(int j=0;j<Limit;j++)
    if(j!=slot && c.orders[j] && !strcmp(s,c.aliases[j]))return false;
  return true;
}
bool valid(const Layout &l,const Catalog &c){
  for(int i=0;i<Limit;i++){
    const auto &g=l.groups[i];
    if(g.name[24] || !Profiles::validNameChars(g.name) || (!*g.name && g.parent))return false;
    if(conflict(l,g.parent,g.name,i))return false;
    // Four 24-byte components plus one leaf always fit in 125 bytes.
    int depth=1;
    for(int p=g.parent;p;p=l.groups[p-1].parent)
      if(!directory(l,p) || ++depth>4)return false;
  }
  for(int i=0;i<Limit;i++){
    if(!c.orders[i]){if(l.parents[i])return false;continue;}
    if(c.aliases[i][24] || !allowed(l,c,i,l.parents[i],c.aliases[i]))return false;
  }
  return true;
}

void encode(const Layout &l,uint8_t *out){
  out[0]=1;out[1]=Limit;out[2]=uint8_t(Encoded);out[3]=Encoded>>8;
  out+=4;
  for(auto &g:l.groups){
    *out++=!!*g.name;*out++=g.parent;
    memcpy(out,g.name,25);out+=25;
  }
  memcpy(out,l.parents,Limit);
}
bool decode(const uint8_t *in,Layout &out){
  if(in[0]!=1 || in[1]!=Limit || (in[2]+256*in[3])!=Encoded)return false;
  in+=4;
  for(auto &g:out.groups){
    uint8_t active=*in++;
    g.parent=*in++;memcpy(g.name,in,25);in+=25;
    if(active!=!!*g.name || g.name[24])return false;
  }
  memcpy(out.parents,in,Limit);
  return true;
}

// A single authenticated intent holds both bindings. The atomic s2x write
// commits a login change. Never reuse an empty slot with a stale intent.
struct Record {uint8_t data[Encoded+Limit*4+6];};
// Only the foreground task loads or commits the tree. Share the two
// transaction buffers across reads and writes, off the loopTask stack.
static Record pending;
static Profiles::Sealed<Record> sealed;
static constexpr char Key[]="tree1";
static void write32(uint8_t *p,uint32_t n){
  for(int i=0;i<4;i++)p[i]=uint8_t(n>>(8*i));
}
static uint32_t read32(const uint8_t *p){
  uint32_t n=0;
  for(int i=3;i>=0;i--)n=n*256+p[i];
  return n;
}
static bool store(const Layout &l,int slot=-1,uint32_t next=0,int dest=0){
  if(!Profiles::ready || Profiles::damaged || damaged)return false;
  auto &r=pending;
  encode(l,r.data);
  auto p=r.data+Encoded;
  for(auto order:catalog.orders){write32(p,order);p+=4;}
  p[0]=uint8_t(slot+1);p[1]=dest;write32(p+2,next);
  auto &blob=sealed;
  return blob.crypt(Key,r,true) && Profiles::db.putBytes(Key,&blob,sizeof blob)==sizeof blob;
}
static bool recover(){
  if(!Profiles::db.isKey(Key))return valid(layout,catalog);
  auto &blob=sealed;
  auto &r=pending;
  if(Profiles::db.getBytes(Key,&blob,sizeof blob)!=sizeof blob ||
     !blob.crypt(Key,r,false) || !decode(r.data,layout))return false;
  auto orders=r.data+Encoded;
  auto intent=orders+4*Limit;
  if(intent[0]>Limit || !directory(layout,intent[1]))return false;
  for(int i=0;i<Limit;i++){
    const uint32_t order=catalog.orders[i];
    if(!order)layout.parents[i]=0; // committed deletion
    else if(intent[0]==i+1 && order==read32(intent+2))layout.parents[i]=intent[1];
    else if(order!=read32(orders+4*i))return false;
  }
  return valid(layout,catalog);
}
void load(){
  ++revision;
  catalog={};layout={};damaged=false;
  for(int i=0;i<Profiles::ssh.count;i++){
    Profiles::Login t{};
    if(!Profiles::ssh.read(i,t)){damaged=true;continue;}
    int s=Profiles::ssh.slot(i);
    catalog.orders[s]=t.order;
    strlcpy(catalog.aliases[s],t.alias,25);
  }
  if(!Profiles::ready || damaged || !recover()){layout={};damaged=true;}
}
bool prepare(int slot,uint32_t order,const char *alias,int destination){
  int dir=destination<0?layout.parents[slot]:destination;
  if(damaged || !allowed(layout,catalog,slot,dir,alias))return false;
  return (!dir && !Profiles::db.isKey(Key)) || store(layout,slot,order,dir);
}
void committed(int slot,uint32_t order,const char *alias,int destination){
  catalog.orders[slot]=order;
  strlcpy(catalog.aliases[slot],alias,25);
  if(destination>=0)layout.parents[slot]=destination;
  ++revision;
}
static Error publish(const Layout &candidate){
  if(!valid(candidate,catalog))return Error::Invalid;
  if(!store(candidate))return Error::Storage;
  layout=candidate;++revision;
  return Error::Ok;
}
Layout snapshot(){
  Layout ordered=layout;
  memset(ordered.parents,0,Limit);
  for(int i=0;i<Profiles::ssh.count;i++)ordered.parents[i]=layout.parents[Profiles::ssh.slot(i)];
  return ordered;
}
bool restore(const Layout &ordered){
  Layout next=ordered;
  memset(next.parents,0,Limit);
  for(int i=0;i<Profiles::ssh.count;i++)next.parents[Profiles::ssh.slot(i)]=ordered.parents[i];
  return publish(next)==Error::Ok;
}

static int child(int dir,const char *s){
  for(int id=1;id<Up;id++)
    if(present(id) && parent(id)==dir && *s && !strcmp(name(id),s))return id;
  return Missing;
}
int resolve(int cwd,const char *s){
  if(!s || !*s || strlen(s)>=Path)return Missing;
  int id=*s=='/'?Root:cwd;
  if(!directory(layout,id))return Missing;
  while(*s){
    if(!directory(layout,id))return Missing; // including trailing slash on leaf
    if(*s=='/'){++s;continue;}
    size_t n=strcspn(s,"/");
    if(n>24)return Missing;
    char component[25]{};
    memcpy(component,s,n);s+=n;
    if(!strcmp(component,".."))id=parent(id);
    else if(strcmp(component,"."))id=child(id,component);
    if(id==Missing)return Missing;
  }
  return id;
}
bool path(int id,char (&out)[Path]){
  if(!present(id))return false;
  int chain[5],n=0;
  for(;id;id=parent(id)){
    if(n==5)return false;
    chain[n++]=id;
  }
  char *p=out;
  if(!n)*p++='/';
  while(n){
    int node=chain[--n];
    *p++='/';
    if(!*name(node))p+=sprintf(p,"#%d",node-16); // display only, never a parsed alias
    else{strcpy(p,name(node));p+=strlen(p);}
  }
  *p=0;
  return true;
}
int list(int cwd,uint8_t (&ids)[Up]){
  int n=0;
  if(cwd)ids[n++]=Up;
  for(int id=1;id<Up;id++){
    if(!present(id) || parent(id)!=cwd)continue;
    int j=n++;
    while(j>int(cwd!=0) && group(ids[j-1])==group(id)){
      int cmp=strcasecmp(name(ids[j-1]),name(id));
      if(cmp<0 || (cmp==0 && strcmp(name(ids[j-1]),name(id))<=0))break;
      ids[j]=ids[j-1];--j;
    }
    ids[j]=id;
  }
  return n;
}
static bool validComponent(const char *name,bool dir){
  return dir?Profiles::validNameChars(name):Profiles::validAlias(name);
}
static int split(int cwd,const char *s,bool dir,char (&base)[25]){
  size_t n=strlen(s);
  if(!n || n>=Path || (!dir && s[n-1]=='/'))return Missing;
  while(n && s[n-1]=='/')--n;
  size_t start=n;
  while(start && s[start-1]!='/')--start;
  if(n==start || n-start>24)return Missing;
  memcpy(base,s+start,n-start);base[n-start]=0;
  if(!validComponent(base,dir))return Missing;
  if(!start)return cwd;
  char prefix[Path]{};
  memcpy(prefix,s,start);
  return resolve(cwd,prefix);
}
Error create(int cwd,const char *s,int source){
  int existing=resolve(cwd,s);
  if(existing!=Missing){
    if(source==Missing && existing>=leaf(0))return Error::Ok;
    // A directory destination keeps the original alias, which is globally unique.
    return Error::Exists;
  }
  char base[25];
  int dir=split(cwd,s,false,base);
  if(!directory(layout,dir) || !*base)return Error::Invalid;
  if(Profiles::accountByAlias(base)>=0)return Error::Exists;
  if(Profiles::ssh.count==Limit)return Error::Full;
  Profiles::Login record{};
  record.port=22;
  if(source!=Missing){
    int i=accountIndex(source);
    if(i<0)return Error::Invalid;
    if(!Profiles::ssh.read(i,record))return Error::Storage;
  }
  strlcpy(record.alias,base,sizeof record.alias);
  // put allocates a distinct slot, prepares its parent and seals for the new key.
  return Profiles::ssh.put(-1,record,dir)?Error::Ok:Error::Storage;
}
Error importRecord(int cwd,const char *s,const Profiles::Login &parsed,bool overwrite){
  int existing=resolve(cwd,s);
  if(existing!=Missing){
    if(!overwrite || group(existing))return Error::Exists;
    int idx=accountIndex(existing);
    if(idx<0)return Error::Invalid;
    Profiles::Login record=parsed;
    strlcpy(record.alias,name(existing),sizeof record.alias);
    record.finger[0]=0;
    return Profiles::ssh.put(idx,record,parent(existing))?Error::Ok:Error::Storage;
  }
  char base[25];
  int dir=split(cwd,s,false,base);
  if(!directory(layout,dir) || !*base)return Error::Invalid;
  if(Profiles::accountByAlias(base)>=0)return Error::Exists;
  if(Profiles::ssh.count==Limit)return Error::Full;
  Profiles::Login record=parsed;
  strlcpy(record.alias,base,sizeof record.alias);
  record.finger[0]=0;
  return Profiles::ssh.put(-1,record,dir)?Error::Ok:Error::Storage;
}
Error mkdir(int cwd,const char *s){
  char base[25];
  int dir=split(cwd,s,true,base);
  if(!directory(layout,dir))return Error::Invalid;
  if(child(dir,base)!=Missing)return Error::Exists;
  Layout next=layout;
  for(auto &g:next.groups)if(!*g.name){
    g.parent=dir;strlcpy(g.name,base,25);
    return publish(next);
  }
  return Error::Full;
}
Error mkdirP(int cwd,const char *s){
  if(!s || !*s || strlen(s)>=Path)return Error::Invalid;
  int dir=*s=='/'?Root:cwd;
  if(!directory(layout,dir))return Error::Invalid;
  Layout next=layout;
  bool changed=false;
  auto findChild=[&](int parentId,const char *comp)->int{
    for(int i=0;i<Limit;i++){
      if(next.groups[i].name[0] && next.groups[i].parent==parentId && !strcmp(next.groups[i].name,comp))
        return i+1;
    }
    for(int i=0;i<Limit;i++){
      if(catalog.orders[i] && next.parents[i]==parentId && !strcmp(catalog.aliases[i],comp))
        return leaf(i);
    }
    return Missing;
  };
  const char *p=s;
  while(*p){
    while(*p=='/')++p;
    if(!*p)break;
    size_t n=strcspn(p,"/");
    if(n>24)return Error::Invalid;
    char comp[25]{};
    memcpy(comp,p,n);p+=n;
    if(!strcmp(comp,"."))continue;
    if(!strcmp(comp,"..")){
      dir=dir?next.groups[dir-1].parent:Root;
      continue;
    }
    if(!Profiles::validNameChars(comp))return Error::Invalid;
    int existing=findChild(dir,comp);
    if(existing!=Missing){
      if(!group(existing))return Error::Exists;
      dir=existing;
      continue;
    }
    int slot=-1;
    for(int i=0;i<Limit;i++)if(!next.groups[i].name[0]){slot=i;break;}
    if(slot<0)return Error::Full;
    next.groups[slot].parent=dir;
    strlcpy(next.groups[slot].name,comp,25);
    dir=slot+1;
    changed=true;
    // Check max depth (4) early.
    int depth=0;
    for(int cur=dir;cur;cur=next.groups[cur-1].parent)if(++depth>4)return Error::Invalid;
  }
  if(!changed)return Error::Ok;
  return publish(next);
}
static Error relocate(int id,int dir,const char *base){
  if(!id || !present(id) || !directory(layout,dir))return Error::Invalid;
  if(!validComponent(base,group(id)))return Error::Invalid;
  if(parent(id)==dir && !strcmp(name(id),base))return Error::Unchanged;
  int other=child(dir,base);
  if(other!=Missing && other!=id)return Error::Exists;
  Layout next=layout;
  if(group(id)){
    if(!*base)return Error::Invalid;
    auto &g=next.groups[id-1];
    g.parent=dir;strlcpy(g.name,base,25);
  }else{
    if(!allowed(layout,catalog,id-17,dir,base))return Error::Exists;
    if(strcmp(name(id),base)){
      int idx=accountIndex(id);
      Profiles::Login t{};
      if(!Profiles::ssh.read(idx,t))return Error::Storage;
      strlcpy(t.alias,base,25);
      return Profiles::ssh.put(idx,t,dir)?Error::Ok:Error::Storage;
    }
    next.parents[id-17]=dir;
  }
  return publish(next);
}
Error rename(int id,const char *s){return relocate(id,parent(id),s);}
Error move(int id,int cwd,const char *dest){
  if(!id || !present(id))return Error::Missing;
  int target=resolve(cwd,dest);
  if(target==id)return group(id)?Error::Invalid:Error::Unchanged;
  if(target!=Missing){
    if(!directory(layout,target))return Error::Exists;
    return relocate(id,target,name(id));
  }
  char base[25];
  int dir=split(cwd,dest,group(id),base);
  if(!directory(layout,dir))return Error::Invalid;
  return relocate(id,dir,base);
}
Error removable(int id){
  if(!id || !present(id))return Error::Invalid;
  if(damaged || Profiles::damaged)return Error::Storage;
  if(group(id))for(int j=1;j<Up;j++)if(present(j) && parent(j)==id)return Error::NotEmpty;
  return Error::Ok;
}
Error remove(int id){
  Error e=removable(id);
  if(e!=Error::Ok)return e;
  if(!group(id))return Profiles::ssh.erase(accountIndex(id))?Error::Ok:Error::Storage;
  Layout next=layout;
  next.groups[id-1]={};
  return publish(next);
}
} // namespace CT::Tree
