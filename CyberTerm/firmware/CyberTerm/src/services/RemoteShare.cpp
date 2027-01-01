#include "RemoteShare.h"
#include <Arduino.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace CT::RemoteShare {

static State sState{};

const State &state() { return sState; }
bool isEnabled() { return sState.enabled; }

bool isAvailable() {
  if (!sState.enabled) return false;
  if (!Storage::isMounted() || !Storage::sameMedium(sState.mountGen, sState.cardSerial)) {
    // Card removed or swapped: revoke share authorization immediately.
    sState.enabled = false;
    sState.mountGen = 0;
    sState.cardSerial = 0;
    return false;
  }
  return true;
}

Storage::Error enable() {
  sState.enabled = false;
  sState.mountGen = 0;
  sState.cardSerial = 0;
  auto err = Storage::ensureMounted();
  if (err != Storage::Error::Ok) return err;
  bool isDir = false;
  size_t sz = 0;
  err = Storage::statPath(SdShareRoot, isDir, sz);
  if (err != Storage::Error::Ok) return err;
  if (!isDir) return Storage::Error::NotDir;
  if (Storage::isProtectedPath(SdShareRoot)) return Storage::Error::InvalidPath;
  sState.enabled = true;
  sState.mountGen = Storage::generation;
  sState.cardSerial = Storage::cardSerial();
  return Storage::Error::Ok;
}

void disable() {
  sState.enabled = false;
  sState.mountGen = 0;
  sState.cardSerial = 0;
}

static bool isReservedFatName(const char *seg, size_t len) {
  // Check base name before first dot (case-insensitive).
  size_t baseLen = 0;
  while (baseLen < len && seg[baseLen] != '.') ++baseLen;
  if (baseLen < 3 || baseLen > 4) return false;
  char up[5]{};
  for (size_t i = 0; i < baseLen; ++i) up[i] = char(toupper(static_cast<unsigned char>(seg[i])));
  if (!strcmp(up, "CON") || !strcmp(up, "PRN") || !strcmp(up, "AUX") || !strcmp(up, "NUL"))
    return true;
  if (baseLen == 4 && (!strncmp(up, "COM", 3) || !strncmp(up, "LPT", 3)) &&
      up[3] >= '1' && up[3] <= '9') {
    return true;
  }
  return false;
}

bool isValidSegment(const char *seg, size_t len) {
  if (!seg || !len || len >= Storage::MaxName) return false;
  // Reject hidden files/dirs (leading '.') and FAT trailing dot or space.
  if (seg[0] == '.' || seg[len - 1] == '.' || seg[len - 1] == ' ') return false;
  for (size_t i = 0; i < len; ++i) {
    unsigned char c = static_cast<unsigned char>(seg[i]);
    if (c < 0x20 || c == 0x7f) return false;
    // Reject path separators, Windows/FAT wildcards, colon, quotes, 8.3 short-name '~'.
    if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
        c == '"' || c == '<' || c == '>' || c == '|' || c == '~') {
      return false;
    }
  }
  if (isReservedFatName(seg, len)) return false;
  return true;
}

static bool parseVirtualSegments(const char *cwd, const char *input,
                                 char segs[MaxDepth][Storage::MaxName], size_t &depth) {
  depth = 0;
  if (!input || !*input) return false;
  const char *p = input;
  bool fromRoot = false;
  if (p[0] == '~') {
    if (p[1] && p[1] != '/') return false;
    fromRoot = true;
    ++p;
  } else if (p[0] == '/') {
    fromRoot = true;
    ++p;
  }

  // Seed with cwd if relative
  if (!fromRoot && cwd && cwd[0] == '/') {
    const char *c = cwd + 1;
    while (*c) {
      while (*c == '/') ++c;
      if (!*c) break;
      size_t n = strcspn(c, "/");
      if (!isValidSegment(c, n) || depth >= MaxDepth) return false;
      memcpy(segs[depth], c, n);
      segs[depth][n] = 0;
      ++depth;
      c += n;
    }
  }

  while (*p) {
    while (*p == '/') ++p;
    if (!*p) break;
    // Scan raw segment; reject backslash or colon anywhere.
    size_t n = 0;
    while (p[n] && p[n] != '/') {
      if (p[n] == '\\' || p[n] == ':') return false;
      ++n;
    }
    if (n == 1 && p[0] == '.') {
      p += n;
      continue;
    }
    if (n == 2 && p[0] == '.' && p[1] == '.') {
      // Strictly forbid escaping above virtual root '/'.
      if (depth == 0) return false;
      --depth;
      p += n;
      continue;
    }
    if (!isValidSegment(p, n) || depth >= MaxDepth) return false;
    memcpy(segs[depth], p, n);
    segs[depth][n] = 0;
    ++depth;
    p += n;
  }
  return true;
}

Storage::Error resolve(const char *cwd, const char *input,
                       char *outVirtual, size_t virtCap,
                       char *outSdRel, size_t sdCap,
                       bool &outIsDir) {
  outIsDir = false;
  if (!isAvailable()) return Storage::Error::NoCard;
  if (!outVirtual || virtCap < 2 || !outSdRel || sdCap < sizeof("cyberterm/share"))
    return Storage::Error::InvalidPath;

  char segs[MaxDepth][Storage::MaxName]{};
  size_t depth = 0;
  if (!parseVirtualSegments(cwd, input, segs, depth)) {
    return Storage::Error::InvalidPath;
  }

  const uint32_t expectedGen = sState.mountGen;
  const uint32_t expectedSerial = sState.cardSerial;

  char curSd[Storage::MaxPath];
  strlcpy(curSd, SdShareRoot, sizeof curSd);
  char curVirt[Storage::MaxPath];
  strlcpy(curVirt, "/", sizeof curVirt);

  bool curIsDir = true;
  if (depth == 0) {
    bool isDir = false;
    size_t sz = 0;
    auto err = Storage::statPath(curSd, isDir, sz);
    if (err != Storage::Error::Ok) return err;
    if (!isDir) return Storage::Error::NotDir;
  } else {
    Storage::Entry dirBuf[Storage::MaxEntries];
    for (size_t i = 0; i < depth; ++i) {
      if (!Storage::sameMedium(expectedGen, expectedSerial)) {
        disable();
        return Storage::Error::NoCard;
      }
      size_t count = 0;
      bool trunc = false;
      auto err = Storage::listDir(curSd, dirBuf, Storage::MaxEntries, count, trunc, false, false);
      if (err != Storage::Error::Ok) return err;

      // Exact case-sensitive match against real enumerated directory entries.
      bool found = false;
      bool entryDir = false;
      for (size_t e = 0; e < count; ++e) {
        if (!strcmp(dirBuf[e].name, segs[i]) &&
            isValidSegment(dirBuf[e].name, strlen(dirBuf[e].name))) {
          found = true;
          entryDir = dirBuf[e].isDir;
          break;
        }
      }
      if (!found) return Storage::Error::NotFound;

      char nextSd[Storage::MaxPath];
      if (!Storage::joinPath(curSd, segs[i], nextSd, sizeof nextSd))
        return Storage::Error::InvalidPath;
      if (Storage::isProtectedPath(nextSd))
        return Storage::Error::InvalidPath;
      if (i + 1 < depth && !entryDir)
        return Storage::Error::NotDir;

      strlcpy(curSd, nextSd, sizeof curSd);
      size_t vlen = strlen(curVirt);
      int wrote = snprintf(curVirt + vlen, sizeof curVirt - vlen,
                           vlen > 1 ? "/%s" : "%s", segs[i]);
      if (wrote <= 0 || vlen + size_t(wrote) >= sizeof curVirt)
        return Storage::Error::InvalidPath;
      curIsDir = entryDir;
    }
  }

  if (!Storage::sameMedium(expectedGen, expectedSerial)) {
    disable();
    return Storage::Error::NoCard;
  }
  if (strlen(curVirt) >= virtCap || strlen(curSd) >= sdCap)
    return Storage::Error::InvalidPath;

  strcpy(outVirtual, curVirt);
  strcpy(outSdRel, curSd);
  outIsDir = curIsDir;
  return Storage::Error::Ok;
}

Storage::Error listDir(const char *sdRelDir, Storage::Entry *entries, size_t maxEntries,
                       size_t &outCount, bool &truncated) {
  outCount = 0;
  truncated = false;
  if (!isAvailable()) return Storage::Error::NoCard;
  if (!sdRelDir || strncmp(sdRelDir, SdShareRoot, strlen(SdShareRoot)) != 0)
    return Storage::Error::InvalidPath;

  Storage::Entry raw[Storage::MaxEntries];
  size_t rawCount = 0;
  auto err = Storage::listDir(sdRelDir, raw, Storage::MaxEntries, rawCount, truncated, false, false);
  if (err != Storage::Error::Ok) return err;

  for (size_t i = 0; i < rawCount && outCount < maxEntries; ++i) {
    if (!isValidSegment(raw[i].name, strlen(raw[i].name))) continue;
    char child[Storage::MaxPath];
    if (!Storage::joinPath(sdRelDir, raw[i].name, child, sizeof child)) continue;
    if (Storage::isProtectedPath(child)) continue;
    entries[outCount++] = raw[i];
  }
  return Storage::Error::Ok;
}

} // namespace CT::RemoteShare
