#pragma once
#include <stddef.h>
#include <stdint.h>
#include "Storage.h"

namespace CT::Backup {
static constexpr uint16_t FormatVersion = 2;
static constexpr size_t MaxBackupBytes = 12288;
static constexpr uint16_t FlagHasKey = 1;
static constexpr uint16_t FlagHasPin = 2;

struct __attribute__((packed)) Header {
  char magic[4];        // "CTBK"
  uint16_t formatVer;   // 1 or 2
  uint16_t flags;       // FlagHasKey | FlagHasPin
  char fwVersion[16];   // e.g. "V1.9.1"
  uint32_t createdUtc;  // Unix seconds, 0 if unsynced
  uint8_t wifiCount;    // 0..6
  uint8_t sshCount;     // 0..16
  uint8_t reserved[2]; // [0] = saved UI language since V1.9.2, zero in older backups
  uint8_t salt[16];
  uint8_t nonce[12];
  uint32_t payloadLen;
};
static_assert(sizeof(Header) == 64, "Backup::Header must be 64 bytes");

struct Summary {
  char path[Storage::MaxPath]{};
  char fwVersion[16]{};
  uint16_t formatVer = 0;
  uint32_t createdUtc = 0;
  uint8_t wifiCount = 0;
  uint8_t sshCount = 0;
  bool hasKey = false;
  bool hasPin = false;
  bool valid = false;
};

enum class Status : uint8_t {
  Ok, StorageErr, InvalidName, InvalidFile, UnsupportedVersion, AuthFailed,
  WeakPassphrase, OutOfMemory, NvsError
};

const char *statusMessage(Status s);

// Resolve target save path in cyberterm/backups/. If name is empty, generates a
// versioned timestamp or incrementing sequence filename (never overwrites).
Status resolveSavePath(const char *nameArg, uint32_t nowUtc, char *outPath, size_t outLen);

// Resolve a load path: accepts bare filename (checks cyberterm/backups/<file>),
// relative path, or full ~/... / /... path.
Status resolveLoadPath(const char *arg, char *outPath, size_t outLen);

// Inspect header of a .ctbak file without decrypting payload.
Status inspect(const char *relPath, Summary &out);

// Encrypt all device NVS settings/profiles/key/PIN and write to relPath.
Status save(const char *relPath, const char *fwVersion, uint32_t nowUtc,
            const char *passphrase, Summary *outSummary = nullptr);

// Decrypt, authenticate, and restore all device NVS settings/profiles/key/PIN.
Status load(const char *relPath, const char *passphrase, Summary *outSummary = nullptr);
} // namespace CT::Backup
