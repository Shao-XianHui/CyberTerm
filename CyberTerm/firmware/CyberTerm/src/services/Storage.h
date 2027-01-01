#pragma once
#include "../config/FeaturesConfig.h"
#include <stddef.h>
#include <stdint.h>
#ifndef ARDUINO_ARCH_ESP32
#include <map>
#include <set>
#include <string>
#endif

namespace CT::Storage {
enum class Error : uint8_t {
  Ok, NoCard, MissingHome, InvalidPath, NotFound, NotFile, NotDir, AlreadyExists, NotEmpty, TooLarge, IoError
};

static constexpr size_t MaxPath = 192;
static constexpr size_t MaxName = 64;
static constexpr size_t MaxEntries = 64;

struct Entry {
  char name[MaxName]{};
  bool isDir = false;
  uint32_t size = 0;
};

const char *errorMessage(Error e);
bool normalizePath(const char *input, char *out, size_t outLen);
bool joinPath(const char *dir, const char *name, char *out, size_t outLen);
bool parentPath(const char *relPath, char *out, size_t outLen);

inline uint32_t generation;
Error ensureMounted();
void unmount();
bool isMounted();
uint32_t cardSerial(); // Zero when detached. Never used as an authentication token.
inline bool sameMedium(uint32_t expectedGeneration,uint32_t expectedSerial){
  return generation==expectedGeneration && cardSerial()==expectedSerial;
}

struct SpaceInfo {
  uint64_t total = 0;
  uint64_t used = 0;
  uint64_t free = 0;
};

bool isProtectedPath(const char *relPath);
Error statFs(SpaceInfo &out);
Error listDir(const char *relDir, Entry *entries, size_t maxEntries,
              size_t &outCount, bool &truncated, bool preview=false, bool includeHidden=false);
Error statPath(const char *relPath, bool &isDir, size_t &fileSize,uint64_t *stamp=nullptr);
Error readChunk(const char *relPath, size_t offset, char *buf, size_t maxLen,
                size_t &outRead, size_t &fileSize);
Error readAll(const char *relPath, char *buf, size_t maxLen, size_t &outRead);
Error readBytes(const char *relPath, uint8_t *buf, size_t maxLen, size_t &outRead);
Error writeAll(const char *relPath, const uint8_t *data, size_t len);
struct ReadStream {
  void *impl = nullptr;
  uint32_t expectedGen = 0;
  size_t fileSize = 0;
  size_t offset = 0;
  char path[MaxPath]{};
};
Error openRead(const char *relPath, ReadStream &out);
Error readStreamChunk(ReadStream &s, uint8_t *buf, size_t maxLen, size_t &outRead);
void closeRead(ReadStream &s);
struct WriteStream {
  void *impl = nullptr;
  uint32_t expectedGen = 0;
  char path[MaxPath]{};
};
Error openWrite(const char *relPath, WriteStream &out);
Error writeChunk(WriteStream &s, const uint8_t *data, size_t len);
Error closeWrite(WriteStream &s, bool commit);
Error replaceFile(const char *temp,const char *target,uint32_t gen,char (&recovery)[MaxPath]);
bool tempName(const char *target,const char *suffix,char (&out)[MaxPath]);
Error makeDir(const char *relPath);
Error makeDirP(const char *relPath, int &createdCount, bool &partial);
Error touchFile(const char *relPath);
Error removePath(const char *relPath,uint32_t expected=generation,bool checkOnly=false);
Error renamePath(const char *oldRelPath, const char *newRelPath);
Error resolveReadPath(const char *input, char *out, size_t outLen);

#ifndef ARDUINO_ARCH_ESP32
struct SimState {
  uint32_t serial=1;
  bool inserted = false;
  bool ioError = false;
  bool shortRead=false, diskFull=false, failCommit=false, failRollback=false, failCleanup=false;
  bool failTempCleanup=false;
  bool mounted = false;
  uint64_t totalBytes = 64ULL * 1024 * 1024;
  uint64_t freeBytes = 0; // 0 = derive from totalBytes minus simulated file sizes
  std::map<std::string, std::string> files;
  std::set<std::string> dirs{"cyberterm"};
};
SimState &sim();
void simReset();
void simPut(const char *relPath, const char *content);
void simMkdir(const char *relDir);
#endif
} // namespace CT::Storage
