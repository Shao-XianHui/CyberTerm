#pragma once
#include "Storage.h"
#include <stddef.h>
#include <stdint.h>

namespace CT::RemoteShare {

static constexpr const char *SdShareRoot = "cyberterm/share";
static constexpr size_t MaxDepth = 8;

struct State {
  bool enabled = false;
  uint32_t mountGen = 0;
  uint32_t cardSerial = 0;
};

const State &state();
bool isEnabled();
bool isAvailable();

// Explicitly enable sharing of a pre-existing /mnt/sd/cyberterm/share directory.
// Never auto-creates the directory.
Storage::Error enable();
void disable();

// Validate a single path segment (no hidden, no FAT trailing dot/space, no 8.3 ~,
// no reserved device names, no wildcards/control chars).
bool isValidSegment(const char *seg, size_t len);

// Resolve a virtual path (relative to cwd or absolute / or ~) strictly inside
// /mnt/sd/cyberterm/share, verifying every segment via real directory enumeration
// and SD protection checks.
Storage::Error resolve(const char *cwd, const char *input,
                       char *outVirtual, size_t virtCap,
                       char *outSdRel, size_t sdCap,
                       bool &outIsDir);

// List a validated share directory (filters hidden & protected & invalid entries).
Storage::Error listDir(const char *sdRelDir, Storage::Entry *entries, size_t maxEntries,
                       size_t &outCount, bool &truncated);

} // namespace CT::RemoteShare
