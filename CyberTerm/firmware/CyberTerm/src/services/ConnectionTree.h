#pragma once
#include <stdint.h>

namespace Profiles { struct Login; }
namespace CT::Tree {
constexpr int Limit=16, Path=129, Root=0, Missing=-1, Up=33;
constexpr int leaf(int slot){return 17+slot;}
constexpr bool group(int id){return id>0 && id<=Limit;}
struct Group {uint8_t parent;char name[25];};
struct Layout {Group groups[Limit];uint8_t parents[Limit];};
struct Catalog {
  char aliases[Limit][25];
  uint32_t orders[Limit];
};
static_assert(sizeof(Layout)+sizeof(Catalog)<1024);
enum class Error {Ok, Invalid, Missing, Exists, Full, NotEmpty, Storage, Unchanged};
extern uint32_t revision;
extern bool damaged;
void load();
bool prepare(int slot,uint32_t order,const char *alias,int destination);
void committed(int slot,uint32_t order,const char *alias,int destination);
bool valid(const Layout &,const Catalog &);
constexpr int Encoded=4+16*27+16;
bool decode(const uint8_t *in,Layout &out);
void encode(const Layout &,uint8_t *out);
Layout snapshot(); // parent array in backup order
bool restore(const Layout &ordered);
int parent(int id);
const char *name(int id);
int accountIndex(int id);
int resolve(int cwd,const char *path);
bool path(int id,char (&out)[Path]);
int list(int cwd,uint8_t (&ids)[Up]);
int groups();
Error mkdir(int cwd,const char *path);
Error mkdirP(int cwd,const char *path);
Error create(int cwd,const char *path,int source=Missing);
Error importRecord(int cwd,const char *path,const Profiles::Login &record,bool overwrite=false);
Error move(int id,int cwd,const char *destination);
Error rename(int id,const char *name);
Error removable(int id);
Error remove(int id);
}
