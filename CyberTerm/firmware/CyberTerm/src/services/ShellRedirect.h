#pragma once
#include "ConnectionCodec.h"
#include "Vfs.h"
#include <string.h>

namespace CT::Shell {
struct RedirectSpec {
  bool active = false;
  bool append = false;
  Vfs::Path targetRaw{};
  Vfs::Target target{};
};

// Parse a Local Shell line for a single optional trailing > or >>.
// Rejects unclosed quotes, multiple redirects, <, |, ;, &, $, `, and unquoted
// wildcards (*, ?) in arguments. Keeps bare "?" as a verb so Registry can
// return the standard Vi-only Denied message.
inline Result parseRedirect(const char *raw, char *cmdOut, size_t cmdCap, RedirectSpec &redir) {
  redir = RedirectSpec{};
  if (!raw || !cmdOut || cmdCap < 2) return {Status::Invalid, CT_TEXT(RedirectSyntax)};
  cmdOut[0] = 0;

  bool inQuotes = false;
  bool seenVerbEnd = false;
  bool seenNonSpace = false;
  const char *opPos = nullptr;
  bool opAppend = false;

  for (const char *p = raw; *p; ++p) {
    char c = *p;
    if (inQuotes) {
      if (c == '\\') {
        if (!p[1] || (p[1] != '"' && p[1] != '\\'))
          return {Status::Invalid, CT_TEXT(RedirectSyntax)};
        ++p;
        continue;
      }
      if (c == '"') inQuotes = false;
      continue;
    }
    if (c == '"') {
      inQuotes = true;
      seenNonSpace = true;
      continue;
    }
    if (c == ' ' || c == '\t') {
      if (seenNonSpace) seenVerbEnd = true;
      continue;
    }
    if (c == '>') {
      if (opPos) return {Status::Invalid, CT_TEXT(RedirectSyntax)};
      opPos = p;
      if (p[1] == '>') {
        opAppend = true;
        ++p;
      }
      if (p[1] == '>') return {Status::Invalid, CT_TEXT(RedirectSyntax)};
      seenVerbEnd = true;
      continue;
    }
    if (c == '<' || c == '|' || c == ';' || c == '&' || c == '$' || c == '`') {
      return {Status::Invalid, CT_TEXT(RedirectSyntax)};
    }
    if (seenVerbEnd && (c == '*' || c == '?')) {
      return {Status::Invalid, CT_TEXT(RedirectSyntax)};
    }
    seenNonSpace = true;
  }
  if (inQuotes) return {Status::Invalid, CT_TEXT(RedirectSyntax)};

  if (!opPos) {
    size_t len = strlen(raw);
    if (len >= cmdCap) return {Status::Invalid, CT_TEXT(CommandTooLong)};
    memcpy(cmdOut, raw, len + 1);
    return {};
  }

  // Extract command portion before > / >>
  size_t cmdLen = size_t(opPos - raw);
  while (cmdLen && (raw[cmdLen - 1] == ' ' || raw[cmdLen - 1] == '\t')) --cmdLen;
  if (!cmdLen || cmdLen >= cmdCap) return {Status::Invalid, CT_TEXT(RedirectSyntax)};
  memcpy(cmdOut, raw, cmdLen);
  cmdOut[cmdLen] = 0;

  // Extract single target operand after > / >>
  const char *after = opPos + (opAppend ? 2 : 1);
  while (*after == ' ' || *after == '\t') ++after;
  if (!*after) return {Status::Invalid, CT_TEXT(RedirectSyntax)};
  if (!Objects::operand(after, redir.targetRaw, true) || *after)
    return {Status::Invalid, CT_TEXT(RedirectSyntax)};

  redir.active = true;
  redir.append = opAppend;
  return {};
}

// PSRAM-allocated output capture sink & deferred overwrite staging (0 static RAM).
struct RedirectSink {
  static constexpr size_t MaxBytes = 65536;
  static constexpr size_t MaxAppendTotal = 1048576;
  char data[MaxBytes]{};
  size_t used = 0;
  bool overflow = false;
  bool pendingCr = false;
  bool append = false;
  bool awaitingConfirm = false;
  Vfs::Target target{};
  Vfs::Path displayPath{};
  // Identity snapshots taken before overwrite confirmation.
  uint32_t expectedGen = 0;
  uint32_t expectedSerial = 0;
  uint64_t expectedStamp = 0;
  size_t expectedSize = 0;
  uint32_t expectedRev = 0;
  int expectedId = Tree::Missing;
  char ioBuf[2048]{};

  bool pushByte(char c) {
    if (used >= MaxBytes) {
      overflow = true;
      return false;
    }
    data[used++] = c;
    return true;
  }
  bool flushPending() {
    if (!pendingCr) return !overflow;
    pendingCr = false;
    return pushByte('\r');
  }
  bool writeRaw(const char *s, size_t n) {
    if (overflow) return false;
    for (size_t i = 0; i < n; ++i) {
      char c = s[i];
      if (pendingCr) {
        pendingCr = false;
        if (c == '\n') {
          if (!pushByte('\n')) return false;
          continue;
        }
        if (!pushByte('\r')) return false;
      }
      if (c == '\r') {
        pendingCr = true;
        continue;
      }
      if (!pushByte(c)) return false;
    }
    return true;
  }
  bool writeStr(const char *s) { return s ? writeRaw(s, strlen(s)) : true; }
  bool writeLn(const char *s) {
    if (s && !writeStr(s)) return false;
    return writeRaw("\n", 1);
  }

  Result commit(bool confirmed, bool anySshActive, bool &needConfirm,
                char (&recovery)[Storage::MaxPath]) {
    needConfirm = false;
    recovery[0] = 0;
    flushPending();
    if (overflow) return {Status::Denied, CT_TEXT(RedirectLimit)};

    if (target.kind == Vfs::Kind::Connections) {
      if (append) return {Status::Denied, CT_TEXT(RedirectAppendSdOnly)};
      if (anySshActive) return {Status::Busy, CT_TEXT(EndSshFirstQ)};
      Profiles::Login parsed{};
      if (!Vfs::ConnectionCodec::parse(data, used, parsed))
        return {Status::Invalid, CT_TEXT(InvalidConnectionFormat)};
      const char *rel = target.relative();
      int existing = Tree::resolve(0, rel);
      if (existing != Tree::Missing) {
        if (Tree::group(existing)) return {Status::Invalid, CT_TEXT(NotAReadableFile)};
        if (!confirmed) {
          expectedRev = Tree::revision;
          expectedId = existing;
          needConfirm = true;
          return {Status::Confirm, CT_TEXT(RedirectOverwriteCt)};
        }
        if (Tree::revision != expectedRev || existing != expectedId)
          return {Status::Denied, CT_TEXT(TargetChangedRefreshAndRetry)};
        auto err = Tree::importRecord(0, rel, parsed, true);
        return Objects::result(err);
      }
      if (confirmed) return {Status::Denied, CT_TEXT(TargetChangedRefreshAndRetry)};
      auto err = Tree::importRecord(0, rel, parsed, false);
      if (err == Tree::Error::Full) return {Status::Failed, CT_TEXT(LoginLimit)};
      return Objects::result(err);
    }

    if (target.kind != Vfs::Kind::Sd) return {Status::Denied, CT_TEXT(ReadOnlyNode)};
    const char *rel = target.relative();
    if (!*rel || Storage::isProtectedPath(rel))
      return {Status::Denied, CT_TEXT(ProtectedFile)};

    auto m = Storage::ensureMounted();
    if (m != Storage::Error::Ok) return Objects::result(m);
    uint32_t gen = Storage::generation;
    uint32_t serial = Storage::cardSerial();

    bool isDir = false;
    size_t existingSize = 0;
    uint64_t stamp = 0;
    auto st = Storage::statPath(rel, isDir, existingSize, &stamp);
    if (st == Storage::Error::Ok) {
      if (isDir) return Objects::result(Storage::Error::NotFile);
      if (append) {
        if (existingSize > MaxAppendTotal || used > MaxAppendTotal - existingSize)
          return {Status::Denied, CT_TEXT(RedirectLimit)};
      } else {
        if (!confirmed) {
          expectedGen = gen;
          expectedSerial = serial;
          expectedStamp = stamp;
          expectedSize = existingSize;
          needConfirm = true;
          return {Status::Confirm, CT_TEXT(RedirectOverwriteSd)};
        }
        if (gen != expectedGen || serial != expectedSerial ||
            stamp != expectedStamp || existingSize != expectedSize)
          return {Status::Denied, CT_TEXT(TargetChangedRefreshAndRetry)};
      }
    } else if (st == Storage::Error::NotFound) {
      if (confirmed) return {Status::Denied, CT_TEXT(TargetChangedRefreshAndRetry)};
      auto pe = Objects::checkParent(rel);
      if (pe != Storage::Error::Ok) return Objects::result(pe);
    } else {
      return Objects::result(st);
    }

    // Write complete output into an exclusive temp file first.
    Storage::WriteStream ws;
    char temp[Storage::MaxPath]{};
    if (!Storage::tempName(rel, "tmp", temp))
      return Objects::result(Storage::Error::InvalidPath);
    auto oe = Storage::openWrite(temp, ws);
    if (oe != Storage::Error::Ok) return Objects::result(oe);

    // If appending to an existing file, stream-copy existing bytes in 2 KiB chunks.
    if (append && st == Storage::Error::Ok && existingSize > 0) {
      size_t off = 0;
      while (off < existingSize) {
        size_t want = existingSize - off;
        if (want > sizeof ioBuf) want = sizeof ioBuf;
        size_t got = 0, curSize = 0;
        auto re = Storage::readChunk(rel, off, ioBuf, want, got, curSize);
        if (re != Storage::Error::Ok || got != want || curSize != existingSize ||
            Storage::generation != gen) {
          Storage::closeWrite(ws, false);
          return Objects::result(re != Storage::Error::Ok ? re : Storage::Error::IoError);
        }
        auto we = Storage::writeChunk(ws, reinterpret_cast<const uint8_t *>(ioBuf), got);
        if (we != Storage::Error::Ok) {
          Storage::closeWrite(ws, false);
          return Objects::result(we);
        }
        off += got;
      }
    }

    if (used > 0) {
      auto we = Storage::writeChunk(ws, reinterpret_cast<const uint8_t *>(data), used);
      if (we != Storage::Error::Ok) {
        Storage::closeWrite(ws, false);
        return Objects::result(we);
      }
    }
    auto ce = Storage::closeWrite(ws, true);
    if (ce != Storage::Error::Ok) {
      Storage::removePath(temp, gen);
      return Objects::result(ce);
    }

    if (st == Storage::Error::Ok) {
      auto re = Storage::replaceFile(temp, rel, gen, recovery);
      if (re != Storage::Error::Ok) {
        Storage::removePath(temp, gen);
        return Objects::result(re);
      }
      return {};
    }
    auto re = Storage::renamePath(temp, rel);
    if (re != Storage::Error::Ok) {
      Storage::removePath(temp, gen);
      return Objects::result(re);
    }
    return {};
  }
};
} // namespace CT::Shell
