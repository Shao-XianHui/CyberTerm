#pragma once
#include "../config/FeaturesConfig.h"
#include "../command/Engine.h"
#include "Storage.h"
#include "ConnectionTree.h"
#include "../../Profiles.h"
#include <stddef.h>
#include <stdint.h>

#if CT_FEATURE_SCP

namespace CT::Scp {
static constexpr size_t ChunkSize = 8192;
static constexpr size_t PipelineDepth = 2;
#ifndef CT_SCP_LIMIT
#define CT_SCP_LIMIT 104857600ULL
#endif
static constexpr uint64_t Limit = CT_SCP_LIMIT; // 100 MiB (IDEA-11 streaming SFTP)
static constexpr size_t MaxRemotePath = 192;
static constexpr uint32_t IoTimeoutMs = 15000;
// Calibrated from ESP32-S3-RLCD-4.2 measurements (idle Wi-Fi+BLE+Shell: free ~66 KiB, max ~30 KiB).
// The 8 KiB streaming buffer is allocated in PSRAM; internal SRAM needs the 20 KiB worker stack + headroom.
static constexpr size_t MinFreeHeap = 40 * 1024;
static constexpr size_t MinMaxAlloc = 20 * 1024;

enum class Direction : uint8_t { Upload, Download };
enum class State : uint8_t { Idle, Running, Cancelling, Finished };
enum class Outcome : uint8_t {
  Ok, NeedOverwrite, Cancelled, Denied, Failed, Timeout, NoCard, HostKeyMismatch
};

struct Spec {
  uint32_t revision=0, generation=0;
  uint64_t localStamp=0, localSize=0;
  bool localExists=false;
  bool remoteTrailingSlash=false;
  Direction dir = Direction::Upload;
  int accountIndex = -1;
  char localPath[Storage::MaxPath]{};
  char remotePath[MaxRemotePath]{};
  char remoteLabel[Tree::Path+13]{};
};

struct Progress {
  uint64_t done = 0;
  uint64_t total = 0;
  uint32_t elapsedMs = 0;
  bool hasTotal = false;
  bool changed = false;
};

struct Summary {
  Outcome outcome = Outcome::Failed;
  uint64_t bytes = 0;
  uint32_t elapsedMs = 0;
  const char *message = nullptr;
  char resolvedRemotePath[MaxRemotePath]{};
  char cleanupNote[Storage::MaxPath*2+48]{};
};

Result parseArgs(const char *args, const char *cwd, Spec &out);
State state();
bool active();
Result start(const Spec &spec, bool overwriteConfirmed, bool wifiOnline,
             int activeSshCount, size_t freeHeap, size_t maxAlloc);
void cancel();
bool pollProgress(Progress &out);
bool finish(Summary &out);

#if !defined(ARDUINO_ARCH_ESP32) && !defined(CT_REAL_LIBSSH)
struct SimConfig {
  bool remoteExists = false;
  bool remoteIsDir = false;
  bool supportPosixRename = true;
  bool failTransfer = false;
  bool failStart=false, failClose=false, zeroData=false, unknownSize=false;
  int64_t declaredSize=-1;
  bool hostKeyMismatch = false;
  std::string remoteContent;
  std::string lastUploaded;
  std::string lastRemotePath;
  unsigned activeWorkers = 0;
  unsigned totalRuns = 0;
};
SimConfig &sim();
bool secretsCleared();
void simReset();
void simProgress(uint64_t done,uint64_t total,uint32_t &lastEmit);
void simStep();
#endif
} // namespace CT::Scp

#endif // CT_FEATURE_SCP
