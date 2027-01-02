#pragma once
#include "ConnectionCodec.h"
#include "Nodes.h"
#include "ShellRedirect.h"
#include "Editor.h"
#include "UsbExchange.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace CT::ShellV23 {
namespace S = Storage;
namespace T = Tree;
namespace V = Vfs;
namespace O = Objects;

// PSRAM-allocated document for `less` (0 bytes static RAM, max 64 KiB text).
struct LessDoc {
  static constexpr size_t MaxBytes = 65536;
  static constexpr int MaxLines = 4096;
  char text[MaxBytes + 1]{};
  uint32_t starts[MaxLines + 1]{};
  int count = 0;
  char title[48]{};

  void indexWrapped(int cols = 48) {
    count = 0;
    size_t len = strlen(text);
    size_t pos = 0;
    while (pos < len && count < MaxLines) {
      starts[count++] = uint32_t(pos);
      int col = 0;
      while (pos < len && text[pos] != '\n') {
        int k = O::utf8(text + pos, len - pos);
        if (k <= 0) k = 1;
        int w = (k > 1) ? 2 : 1;
        if (col + w > cols && col > 0) break;
        col += w;
        pos += size_t(k);
      }
      if (pos < len && text[pos] == '\n') ++pos;
    }
    if (!count) {
      starts[0] = 0;
      count = 1;
    }
    starts[count] = uint32_t(len);
  }

  void getLine(int row, char *out, size_t cap, int cols = 48) const {
    if (!out || !cap) return;
    out[0] = 0;
    if (row < 0 || row >= count) return;
    size_t p = starts[row];
    size_t end = starts[row + 1];
    if (end > p && text[end - 1] == '\n') --end;
    size_t n = 0;
    int col = 0;
    while (p < end && n + 4 < cap) {
      int k = O::utf8(text + p, end - p);
      if (k <= 0) {
        out[n++] = '?';
        ++p;
        ++col;
        continue;
      }
      int w = (k > 1) ? 2 : 1;
      if (col + w > cols) break;
      if (text[p] == '\t') {
        out[n++] = ' ';
        ++col;
      } else if (O::control(text + p)) {
        out[n++] = '?';
        ++col;
      } else {
        memcpy(out + n, text + p, size_t(k));
        n += size_t(k);
        col += w;
      }
      p += size_t(k);
    }
    out[n] = 0;
  }
};

// PSRAM-allocated scratch for `tree` (max depth 4, max 256 nodes, 0 static RAM).
struct TreeScratch {
  static constexpr int MaxDepth = 4;
  static constexpr int MaxNodes = 256;
  S::Entry frames[MaxDepth][S::MaxEntries];
  uint8_t ctFrames[MaxDepth][T::Up];
  V::Path paths[MaxDepth]{};
  bool lastFlags[MaxDepth]{};
};

// Parse -n N / -L N non-negative integer within [minVal, maxVal] without signed overflow.
inline bool parseRangeInt(const char *s, int minVal, int maxVal, int &out) {
  if (!s || !*s || minVal < 0 || maxVal < minVal) return false;
  int v = 0;
  for (; *s; ++s) {
    if (*s < '0' || *s > '9') return false;
    int d = *s - '0';
    if (v > (maxVal - d) / 10) return false;
    v = v * 10 + d;
  }
  if (v < minVal || v > maxVal) return false;
  out = v;
  return true;
}

// Parse up to maxArgs operands (with quotes) from an argument string.
template <size_t MaxArgs>
inline int splitArgs(const char *args, V::Path (&out)[MaxArgs], bool &syntaxErr) {
  syntaxErr = false;
  int n = 0;
  const char *p = args ? args : "";
  while (*p == ' ') ++p;
  while (*p) {
    if (size_t(n) >= MaxArgs) {
      syntaxErr = true;
      return 0;
    }
    if (!O::operand(p, out[n], true)) {
      syntaxErr = true;
      return 0;
    }
    ++n;
  }
  return n;
}

// Read a virtual public node (Connections, /dev, /proc) into a caller buffer.
inline Result readPublicVirtual(const V::Target &src, bool trailingSlash,
                                char *buf, size_t cap, size_t &outLen) {
  outLen = 0;
  if (trailingSlash) return O::result(S::Error::NotFile);
  if (src.kind == V::Kind::Connections) {
    const char *rel = src.relative();
    if (!*rel) return O::result(S::Error::NotFile);
    int id = T::resolve(0, rel);
    if (id < 0) return {Status::Failed, CT_TEXT(FileOrFolderNotFound)};
    if (T::group(id)) return O::result(S::Error::NotFile);
    int idx = T::accountIndex(id);
    if (idx < 0) return O::result(T::Error::Invalid);
    Profiles::Login rec{};
    if (!Profiles::ssh.read(idx, rec)) return {Status::Failed, CT_TEXT(NvsError)};
    if (!V::ConnectionCodec::format(rec, buf, cap, &outLen))
      return {Status::Failed, CT_TEXT(Failed)};
    return {};
  }
  if (src.kind == V::Kind::Dev || src.kind == V::Kind::Proc) {
    const char *rel = src.relative();
    if (!*rel) return O::result(S::Error::NotFile);
    Result r = V::snapshot(src);
    if (!r.ok()) return r;
    const char *msg = r.message ? r.message : "";
    size_t n = strlen(msg);
    bool addLf = (n == 0 || msg[n - 1] != '\n');
    if (n + (addLf ? 1 : 0) >= cap) return {Status::Failed, CT_TEXT(FileTooLarge)};
    memcpy(buf, msg, n);
    if (addLf) buf[n++] = '\n';
    buf[n] = 0;
    outLen = n;
    return {};
  }
  return O::result(S::Error::NotFile);
}

// Atomic SD write for small payloads (cross-domain cp from USB/Connections/dev/proc -> SD).
// Refuses overwrite, supports existing SD directory target (including SD root /mnt/sd).
inline Result writeNewSdFromMem(const char *dstRelRaw, bool dstTrailing,
                                const char *srcBasename,
                                const uint8_t *data, size_t len) {
  O::Path dst{};
  if (!dstRelRaw || !*dstRelRaw) {
    dst[0] = 0; // SD root /mnt/sd
  } else if (!O::sdPath("", dstRelRaw, dst)) {
    return O::result(S::Error::InvalidPath);
  }
  if (*dst && S::isProtectedPath(dst)) return {Status::Denied, CT_TEXT(ProtectedFile)};
  auto m = S::ensureMounted();
  if (m != S::Error::Ok) return O::result(m);
  uint32_t gen = S::generation;

  bool isDir = false;
  size_t sz = 0;
  auto st = *dst ? S::statPath(dst, isDir, sz) : S::Error::Ok;
  if (!*dst) isDir = true;
  if (st == S::Error::Ok) {
    if (!isDir) return O::result(S::Error::AlreadyExists);
    if (!srcBasename || !*srcBasename) return O::result(S::Error::InvalidPath);
    O::Path joined{};
    if (!S::joinPath(dst, srcBasename, joined, sizeof joined))
      return O::result(S::Error::InvalidPath);
    strcpy(dst, joined);
    if (S::isProtectedPath(dst)) return {Status::Denied, CT_TEXT(ProtectedFile)};
    st = S::statPath(dst, isDir, sz);
    if (st == S::Error::Ok) return O::result(S::Error::AlreadyExists);
    if (st != S::Error::NotFound) return O::result(st);
  } else if (st == S::Error::NotFound) {
    if (dstTrailing) return O::result(S::Error::NotDir);
  } else {
    return O::result(st);
  }
  if (!*dst) return O::result(S::Error::InvalidPath);
  auto pe = O::checkParent(dst);
  if (pe != S::Error::Ok) return O::result(pe);

  char temp[S::MaxPath]{};
  if (!S::tempName(dst, "tmp", temp)) return O::result(S::Error::InvalidPath);
  S::WriteStream ws;
  auto oe = S::openWrite(temp, ws);
  if (oe != S::Error::Ok) return O::result(oe);
  if (len) {
    auto we = S::writeChunk(ws, data, len);
    if (we != S::Error::Ok) {
      S::closeWrite(ws, false);
      return O::result(we);
    }
  }
  auto ce = S::closeWrite(ws, true);
  if (ce != S::Error::Ok) {
    S::removePath(temp, gen);
    return O::result(ce);
  }
  auto re = S::renamePath(temp, dst);
  if (re != S::Error::Ok) {
    S::removePath(temp, gen);
    return O::result(re);
  }
  return {};
}

// Stream-copy one SD file to a new SD path (<= 1 MiB, no overwrite).
inline Result copySdFileAtomic(const char *srcRel, const char *dstRel, uint32_t gen) {
  if (!srcRel || !*srcRel || !dstRel || !*dstRel) return O::result(S::Error::InvalidPath);
  if (S::isProtectedPath(srcRel) || S::isProtectedPath(dstRel))
    return {Status::Denied, CT_TEXT(ProtectedFile)};
  if (!strcasecmp(srcRel, dstRel)) return O::result(S::Error::AlreadyExists);
  bool isDir = false;
  size_t fsz = 0;
  auto st = S::statPath(srcRel, isDir, fsz);
  if (st != S::Error::Ok) return O::result(st);
  if (isDir) return O::result(S::Error::NotFile);
  if (fsz > 1048576) return {Status::Denied, CT_TEXT(FileTooLarge)};
  bool dDir = false;
  size_t dSz = 0;
  auto dstSt = S::statPath(dstRel, dDir, dSz);
  if (dstSt == S::Error::Ok) return O::result(S::Error::AlreadyExists);
  if (dstSt != S::Error::NotFound) return O::result(dstSt);

  char temp[S::MaxPath]{};
  if (!S::tempName(dstRel, "tmp", temp)) return O::result(S::Error::InvalidPath);
  S::WriteStream ws;
  auto oe = S::openWrite(temp, ws);
  if (oe != S::Error::Ok) return O::result(oe);

  char chunk[512];
  size_t off = 0;
  while (off < fsz) {
    size_t want = fsz - off;
    if (want > sizeof chunk) want = sizeof chunk;
    size_t got = 0, curSz = 0;
    auto re = S::readChunk(srcRel, off, chunk, want, got, curSz);
    if (re != S::Error::Ok || got != want || curSz != fsz || S::generation != gen) {
      S::closeWrite(ws, false);
      S::removePath(temp, gen);
      return {Status::Failed, CT_TEXT(EdStale)};
    }
    auto we = S::writeChunk(ws, reinterpret_cast<const uint8_t *>(chunk), got);
    if (we != S::Error::Ok) {
      S::closeWrite(ws, false);
      S::removePath(temp, gen);
      return O::result(we);
    }
    off += got;
  }
  auto ce = S::closeWrite(ws, true);
  if (ce != S::Error::Ok) {
    S::removePath(temp, gen);
    return O::result(ce);
  }
  auto re = S::renamePath(temp, dstRel);
  if (re != S::Error::Ok) {
    S::removePath(temp, gen);
    return O::result(re);
  }
  return {};
}

// Linux-style recursive folder copy (cp -r): SD->SD or USB->SD.
// Bounded depth (6) and file count (64), rejects self-descendant copy and protected paths.
inline Result copyDirRecursive(bool fromUsb, const char *srcRel, const char *dstRelRaw,
                               bool dstTrailing, const char *srcBasename) {
  auto m = S::ensureMounted();
  if (m != S::Error::Ok) return O::result(m);
  uint32_t gen = S::generation;

  O::Path dstRoot{};
  if (!dstRelRaw || !*dstRelRaw) {
    dstRoot[0] = 0;
  } else if (!O::sdPath("", dstRelRaw, dstRoot)) {
    return O::result(S::Error::InvalidPath);
  }
  if (*dstRoot && S::isProtectedPath(dstRoot)) return {Status::Denied, CT_TEXT(ProtectedFile)};

  bool dDir = false;
  size_t dSz = 0;
  auto dstSt = *dstRoot ? S::statPath(dstRoot, dDir, dSz) : S::Error::Ok;
  if (!*dstRoot) dDir = true;
  if (dstSt == S::Error::Ok) {
    if (!dDir) return O::result(S::Error::NotDir);
    if (!srcBasename || !*srcBasename) return O::result(S::Error::InvalidPath);
    O::Path joined{};
    if (!S::joinPath(dstRoot, srcBasename, joined, sizeof joined))
      return O::result(S::Error::InvalidPath);
    strcpy(dstRoot, joined);
    if (S::isProtectedPath(dstRoot)) return {Status::Denied, CT_TEXT(ProtectedFile)};
    dstSt = S::statPath(dstRoot, dDir, dSz);
    if (dstSt == S::Error::Ok) return O::result(S::Error::AlreadyExists);
    if (dstSt != S::Error::NotFound) return O::result(dstSt);
  } else if (dstSt == S::Error::NotFound) {
    if (dstTrailing) return O::result(S::Error::NotDir);
    auto pe = O::checkParent(dstRoot);
    if (pe != S::Error::Ok) return O::result(pe);
  } else {
    return O::result(dstSt);
  }

  // Prevent copying an SD directory into itself or its own descendant.
  if (!fromUsb && srcRel && *srcRel) {
    size_t slen = strlen(srcRel);
    if (!strncasecmp(dstRoot, srcRel, slen) &&
        (dstRoot[slen] == 0 || dstRoot[slen] == '/')) {
      return O::result(S::Error::InvalidPath);
    }
  }

  static constexpr int MaxDepth = 6;
  static constexpr size_t MaxFiles = 64;
  size_t fileCount = 0;

  auto walk = [&](auto &&self, const char *curSrc, const char *curDst, int depth) -> Result {
    if (depth > MaxDepth) return O::result(S::Error::InvalidPath);
    if (S::generation != gen) return O::result(S::Error::NoCard);
    if (S::isProtectedPath(curDst)) return {Status::Denied, CT_TEXT(ProtectedFile)};
    auto mk = S::makeDir(curDst);
    if (mk != S::Error::Ok) return O::result(mk);

    S::Entry *ents = static_cast<S::Entry *>(malloc(sizeof(S::Entry) * S::MaxEntries));
    if (!ents) return {Status::Failed, CT_TEXT(OutOfMemory)};
    size_t cnt = 0;
    bool trunc = false;
    auto le = fromUsb
        ? UsbExchange::listDir(curSrc, ents, S::MaxEntries, cnt, trunc, false)
        : S::listDir(curSrc, ents, S::MaxEntries, cnt, trunc, false, false);
    if (le != S::Error::Ok) { free(ents); return O::result(le); }

    for (size_t i = 0; i < cnt; ++i) {
      O::Path childSrc{}, childDst{};
      if (!S::joinPath(curSrc, ents[i].name, childSrc, sizeof childSrc) ||
          !S::joinPath(curDst, ents[i].name, childDst, sizeof childDst)) {
        free(ents);
        return O::result(S::Error::InvalidPath);
      }
      if (!fromUsb && S::isProtectedPath(childSrc)) continue;
      if (S::isProtectedPath(childDst)) continue;
      if (ents[i].isDir) {
        Result r = self(self, childSrc, childDst, depth + 1);
        if (!r.ok()) { free(ents); return r; }
      } else {
        if (++fileCount > MaxFiles) { free(ents); return {Status::Failed, CT_TEXT(TreeLimit)}; }
        if (fromUsb) {
          if (ents[i].size > 65536) { free(ents); return {Status::Denied, CT_TEXT(CatLimit)}; }
          uint8_t *ubuf = static_cast<uint8_t *>(malloc(ents[i].size ? ents[i].size : 1));
          if (!ubuf) { free(ents); return {Status::Failed, CT_TEXT(OutOfMemory)}; }
          size_t got = 0;
          auto re = UsbExchange::readBytes(childSrc, ubuf, ents[i].size ? ents[i].size : 1, got);
          if (re != S::Error::Ok) { free(ubuf); free(ents); return O::result(re); }
          Result wr = writeNewSdFromMem(childDst, false, ents[i].name, ubuf, got);
          free(ubuf);
          if (!wr.ok()) { free(ents); return wr; }
        } else {
          Result cr = copySdFileAtomic(childSrc, childDst, gen);
          if (!cr.ok()) { free(ents); return cr; }
        }
      }
    }
    free(ents);
    return {};
  };

  return walk(walk, srcRel, dstRoot, 0);
}

// Validate UTF-8 text and normalize CRLF -> LF into dst (rejects NUL / invalid UTF-8).
inline bool normalizeText(const char *src, size_t srcLen, char *dst, size_t dstCap, size_t &outLen) {
  outLen = 0;
  size_t i = 0;
  while (i < srcLen) {
    int k = O::utf8(src + i, srcLen - i);
    if (k <= 0) return false;
    if (src[i] == '\r' && i + 1 < srcLen && src[i + 1] == '\n') {
      ++i;
      continue;
    }
    if (outLen + size_t(k) >= dstCap) return false;
    memcpy(dst + outLen, src + i, size_t(k));
    outLen += size_t(k);
    i += size_t(k);
  }
  dst[outLen] = 0;
  return true;
}

inline void formatBytesHuman(uint64_t bytes, char *out, size_t cap) {
  if (bytes >= 1024ULL * 1024 * 1024) {
    uint64_t tenths = (bytes * 10) / (1024ULL * 1024 * 1024);
    snprintf(out, cap, "%llu.%uGi", (unsigned long long)(tenths / 10), unsigned(tenths % 10));
  } else if (bytes >= 1024ULL * 1024) {
    uint64_t tenths = (bytes * 10) / (1024ULL * 1024);
    snprintf(out, cap, "%llu.%uMi", (unsigned long long)(tenths / 10), unsigned(tenths % 10));
  } else if (bytes >= 1024ULL) {
    uint64_t tenths = (bytes * 10) / 1024ULL;
    snprintf(out, cap, "%llu.%uKi", (unsigned long long)(tenths / 10), unsigned(tenths % 10));
  } else {
    snprintf(out, cap, "%lluB", (unsigned long long)bytes);
  }
}

} // namespace CT::ShellV23
