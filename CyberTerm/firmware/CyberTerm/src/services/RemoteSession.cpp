#include "RemoteSession.h"
#include <stdio.h>
#include <string.h>

namespace CT::RemoteTerm {

static void wipeBytes(void *p, size_t n) {
  volatile uint8_t *b = static_cast<volatile uint8_t *>(p);
  while (n--) *b++ = 0;
}

uint8_t codepointWidth(uint32_t cp) {
  if (cp < 0x20 || cp == 0x7f) return 0;
  if ((cp >= 0x1100 && cp <= 0x115f) ||
      (cp >= 0x2e80 && cp <= 0xa4cf) ||
      (cp >= 0xac00 && cp <= 0xd7a3) ||
      (cp >= 0xf900 && cp <= 0xfaff) ||
      (cp >= 0xfe10 && cp <= 0xfe19) ||
      (cp >= 0xfe30 && cp <= 0xfe6f) ||
      (cp >= 0xff00 && cp <= 0xff60) ||
      (cp >= 0xffe0 && cp <= 0xffe6) ||
      (cp >= 0x20000 && cp <= 0x2fffd) ||
      (cp >= 0x30000 && cp <= 0x3fffd)) {
    return 2;
  }
  return 1;
}

static size_t decodeUtf8(const uint8_t *s, size_t len, uint32_t &cp) {
  if (!len) return 0;
  uint8_t b0 = s[0];
  if (b0 < 0x80) { cp = b0; return 1; }
  if ((b0 & 0xe0) == 0xc0 && len >= 2 && (s[1] & 0xc0) == 0x80) {
    cp = ((uint32_t(b0 & 0x1f) << 6) | uint32_t(s[1] & 0x3f));
    return cp >= 0x80 ? 2 : 0;
  }
  if ((b0 & 0xf0) == 0xe0 && len >= 3 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80) {
    cp = ((uint32_t(b0 & 0x0f) << 12) | (uint32_t(s[1] & 0x3f) << 6) | uint32_t(s[2] & 0x3f));
    return (cp >= 0x800 && !(cp >= 0xd800 && cp <= 0xdfff)) ? 3 : 0;
  }
  if ((b0 & 0xf8) == 0xf0 && len >= 4 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80 && (s[3] & 0xc0) == 0x80) {
    cp = ((uint32_t(b0 & 0x07) << 18) | (uint32_t(s[1] & 0x3f) << 12) |
          (uint32_t(s[2] & 0x3f) << 6) | uint32_t(s[3] & 0x3f));
    return (cp >= 0x10000 && cp <= 0x10ffff) ? 4 : 0;
  }
  return 0;
}

size_t sanitizeText(const char *src, size_t srcLen, char *dst, size_t dstCap) {
  if (!src || !dst || !dstCap) return 0;
  size_t out = 0;
  size_t i = 0;
  while (i < srcLen && out < dstCap) {
    uint8_t b = static_cast<uint8_t>(src[i]);
    if (b == '\r') {
      ++i;
      continue;
    }
    if (b == '\n') {
      if (out + 2 > dstCap) break;
      dst[out++] = '\r';
      dst[out++] = '\n';
      ++i;
      continue;
    }
    if (b == '\t') {
      dst[out++] = '\t';
      ++i;
      continue;
    }
    if (b < 0x20 || b == 0x7f) {
      // Escape C0 / ESC / DEL as '?' so no terminal control sequence can be injected.
      dst[out++] = '?';
      ++i;
      continue;
    }
    if (b < 0x80) {
      dst[out++] = static_cast<char>(b);
      ++i;
      continue;
    }
    uint32_t cp = 0;
    size_t step = decodeUtf8(reinterpret_cast<const uint8_t *>(src + i), srcLen - i, cp);
    if (!step) {
      dst[out++] = '?';
      ++i;
      continue;
    }
    // Filter Unicode C1 control range U+0080..U+009F (e.g. CSI 0x9B, OSC 0x9D).
    if (cp >= 0x80 && cp <= 0x9f) {
      dst[out++] = '?';
      i += step;
      continue;
    }
    if (out + step > dstCap) break;
    memcpy(dst + out, src + i, step);
    out += step;
    i += step;
  }
  return out;
}

void SessionContext::start(uint32_t id, uint32_t gen, bool allowShare,
                           uint32_t mountGen, uint32_t serial) {
  close();
  sessionId = id;
  generation = gen;
  cols = DefaultCols;
  rows = DefaultRows;
  shareEnabled = allowShare;
  shareMountGen = mountGen;
  shareCardSerial = serial;
  strcpy(cwd, "/");
  active = true;
  inFlight = false;
  cancelRequested = false;
  closeRequested = false;
  slowClosed = false;
  stalledSinceMs = 0;
}

void SessionContext::close() {
  abortFileRead(false);
  ++generation;
  active = false;
  inFlight = false;
  cancelRequested = false;
  closeRequested = false;
  slowClosed = false;
  outHead = 0;
  outLen = 0;
  stalledSinceMs = 0;
  clearLineState();
  wipeBytes(hist, sizeof hist);
  histCount = 0;
  histPos = -1;
  wipeBytes(line, sizeof line);
  strcpy(cwd, "/");
}

void SessionContext::cancel() {
  cancelRequested = true;
  abortFileRead(true);
}

void SessionContext::invalidateShare() {
  shareEnabled = false;
  shareMountGen = 0;
  shareCardSerial = 0;
  strcpy(cwd, "/");
  abortFileRead(true);
}

void SessionContext::clearLineState() {
  line[0] = 0;
  lineLen = 0;
  cursor = 0;
  lineOverflow = false;
  utf8Need = 0;
  utf8Have = 0;
  esc = EscState::None;
  escLen = 0;
}

void SessionContext::resize(uint32_t newCols, uint32_t newRows) {
  bool changed = false;
  if (newCols > 0) {
    uint32_t clamped = newCols < MinCols ? MinCols : (newCols > MaxCols ? MaxCols : newCols);
    if (cols != uint16_t(clamped)) {
      cols = uint16_t(clamped);
      changed = true;
    }
  }
  if (newRows > 0) {
    uint32_t clamped = newRows < MinRows ? MinRows : (newRows > MaxRows ? MaxRows : newRows);
    if (rows != uint16_t(clamped)) {
      rows = uint16_t(clamped);
      changed = true;
    }
  }
  if (changed && active && !inFlight) {
    redrawLine();
  }
}

size_t SessionContext::writeRaw(uint32_t gen, const char *data, size_t len) {
  if (!active || gen != generation || !data || !len) return 0;
  size_t avail = OutputQueueCap - outLen;
  size_t take = len < avail ? len : avail;
  if (!take) return 0;
  size_t tail = (outHead + outLen) % OutputQueueCap;
  size_t first = OutputQueueCap - tail;
  if (first > take) first = take;
  memcpy(outBuf + tail, data, first);
  if (take > first) {
    memcpy(outBuf, data + first, take - first);
  }
  outLen += take;
  return take;
}

size_t SessionContext::writeStr(uint32_t gen, const char *text) {
  return text ? writeRaw(gen, text, strlen(text)) : 0;
}

size_t SessionContext::writeLine(uint32_t gen, const char *text) {
  size_t n = text ? writeStr(gen, text) : 0;
  n += writeRaw(gen, "\r\n", 2);
  return n;
}

size_t SessionContext::writeSafeText(uint32_t gen, const char *data, size_t len) {
  if (!active || gen != generation || !data || !len) return 0;
  char clean[OutputTurnMax];
  size_t total = 0;
  size_t off = 0;
  while (off < len && outputFree() > 0) {
    size_t chunk = len - off;
    if (chunk > sizeof(clean) / 2) chunk = sizeof(clean) / 2;
    size_t n = sanitizeText(data + off, chunk, clean, sizeof clean);
    if (n) total += writeRaw(gen, clean, n);
    off += chunk;
  }
  return total;
}

void SessionContext::formatPrompt(char *out, size_t cap) const {
  if (!shareEnabled) {
    snprintf(out, cap, "ct$ ");
  } else {
    snprintf(out, cap, "ct:%s$ ", cwd);
  }
}

void SessionContext::writePrompt() {
  if (!active) return;
  char p[Storage::MaxPath + 8];
  formatPrompt(p, sizeof p);
  writeStr(generation, p);
}

size_t SessionContext::lineDisplayCols(size_t upToByte) const {
  size_t total = 0;
  size_t i = 0;
  if (upToByte > lineLen) upToByte = lineLen;
  while (i < upToByte) {
    uint32_t cp = 0;
    size_t step = decodeUtf8(reinterpret_cast<const uint8_t *>(line + i), upToByte - i, cp);
    if (!step) {
      ++total;
      ++i;
    } else {
      total += codepointWidth(cp);
      i += step;
    }
  }
  return total;
}

void SessionContext::redrawLine() {
  if (!active) return;
  char p[Storage::MaxPath + 8];
  formatPrompt(p, sizeof p);
  size_t pCols = strlen(p);
  size_t availCols = cols > pCols + 2 ? cols - pCols - 1 : 8;
  size_t curCol = lineDisplayCols(cursor);

  // Horizontal scroll window if line exceeds terminal width.
  size_t startCol = curCol >= availCols ? (curCol - availCols + 1) : 0;
  size_t visStart = 0;
  size_t col = 0;
  while (visStart < lineLen && col < startCol) {
    uint32_t cp = 0;
    size_t step = decodeUtf8(reinterpret_cast<const uint8_t *>(line + visStart), lineLen - visStart, cp);
    if (!step) { ++col; ++visStart; }
    else { col += codepointWidth(cp); visStart += step; }
  }
  size_t visEnd = visStart;
  size_t drawnCols = 0;
  size_t cursorOffsetCols = 0;
  while (visEnd < lineLen) {
    uint32_t cp = 0;
    size_t step = decodeUtf8(reinterpret_cast<const uint8_t *>(line + visEnd), lineLen - visEnd, cp);
    size_t w = step ? codepointWidth(cp) : 1;
    if (drawnCols + w > availCols) break;
    if (visEnd < cursor) cursorOffsetCols += w;
    drawnCols += w;
    visEnd += step ? step : 1;
  }

  writeStr(generation, "\r\x1b[2K");
  writeStr(generation, p);
  if (visEnd > visStart) {
    writeRaw(generation, line + visStart, visEnd - visStart);
  }
  if (drawnCols > cursorOffsetCols) {
    char move[24];
    snprintf(move, sizeof move, "\x1b[%uD", unsigned(drawnCols - cursorOffsetCols));
    writeStr(generation, move);
  }
}

size_t SessionContext::peekOutput(uint8_t *dst, size_t maxLen) const {
  if (!dst || !maxLen || !outLen) return 0;
  size_t take = outLen < maxLen ? outLen : maxLen;
  size_t first = OutputQueueCap - outHead;
  if (first > take) first = take;
  memcpy(dst, outBuf + outHead, first);
  if (take > first) {
    memcpy(dst + first, outBuf, take - first);
  }
  return take;
}

void SessionContext::consumeOutput(size_t n, uint32_t nowMs) {
  if (!n) return;
  if (n >= outLen) {
    outHead = 0;
    outLen = 0;
    stalledSinceMs = 0;
  } else {
    outHead = (outHead + n) % OutputQueueCap;
    outLen -= n;
    stalledSinceMs = nowMs ? nowMs : 1;
  }
}

bool SessionContext::checkSlowDrain(uint32_t nowMs) {
  if (!active) return false;
  if (!outLen) {
    stalledSinceMs = 0;
    return false;
  }
  if (!stalledSinceMs) {
    stalledSinceMs = nowMs ? nowMs : 1;
    return false;
  }
  if (uint32_t(nowMs - stalledSinceMs) >= SlowDrainTimeoutMs) {
    slowClosed = true;
    closeRequested = true;
    return true;
  }
  return false;
}

void SessionContext::pushHistory(const char *cmd) {
  if (!cmd || !*cmd) return;
  size_t len = strlen(cmd);
  if (len >= VolatileHistLen) return;
  if (histCount && !strcmp(hist[histCount - 1], cmd)) return;
  if (histCount < VolatileHistSlots) {
    memcpy(hist[histCount++], cmd, len + 1);
  } else {
    memmove(hist[0], hist[1], (VolatileHistSlots - 1) * VolatileHistLen);
    memcpy(hist[VolatileHistSlots - 1], cmd, len + 1);
  }
  histPos = -1;
}

void SessionContext::insertBytes(const uint8_t *bytes, size_t n) {
  if (lineOverflow) return;
  if (lineLen + n > InputLineMax) {
    lineOverflow = true;
    return;
  }
  if (cursor < lineLen) {
    memmove(line + cursor + n, line + cursor, lineLen - cursor);
  }
  memcpy(line + cursor, bytes, n);
  cursor += n;
  lineLen += n;
  line[lineLen] = 0;
  redrawLine();
}

void SessionContext::backspace() {
  if (lineOverflow || cursor == 0) return;
  size_t prev = cursor - 1;
  while (prev > 0 && (static_cast<uint8_t>(line[prev]) & 0xc0) == 0x80) --prev;
  size_t del = cursor - prev;
  memmove(line + prev, line + cursor, lineLen - cursor + 1);
  cursor = prev;
  lineLen -= del;
  redrawLine();
}

void SessionContext::deleteAtCursor() {
  if (lineOverflow || cursor >= lineLen) return;
  size_t next = cursor + 1;
  while (next < lineLen && (static_cast<uint8_t>(line[next]) & 0xc0) == 0x80) ++next;
  size_t del = next - cursor;
  memmove(line + cursor, line + next, lineLen - next + 1);
  lineLen -= del;
  redrawLine();
}

void SessionContext::moveLeft() {
  if (lineOverflow || cursor == 0) return;
  size_t prev = cursor - 1;
  while (prev > 0 && (static_cast<uint8_t>(line[prev]) & 0xc0) == 0x80) --prev;
  cursor = prev;
  redrawLine();
}

void SessionContext::moveRight() {
  if (lineOverflow || cursor >= lineLen) return;
  size_t next = cursor + 1;
  while (next < lineLen && (static_cast<uint8_t>(line[next]) & 0xc0) == 0x80) ++next;
  cursor = next;
  redrawLine();
}

void SessionContext::commitLine(CommandHandler onCommand, void *user) {
  writeRaw(generation, "\r\n", 2);
  if (lineOverflow) {
    clearLineState();
    writeLine(generation, "Error: command too long (max 400 bytes)");
    writePrompt();
    return;
  }
  char submitted[InputLineMax + 1];
  memcpy(submitted, line, lineLen + 1);
  clearLineState();
  histPos = -1;
  if (*submitted) {
    pushHistory(submitted);
    if (onCommand) onCommand(*this, submitted, user);
  }
  if (active && !closeRequested && !reader.open) {
    writePrompt();
  }
}

bool SessionContext::handleCsi(char finalChar) {
  if (inFlight) return false;
  if (finalChar == 'D' && escLen == 0) { moveLeft(); return true; }
  if (finalChar == 'C' && escLen == 0) { moveRight(); return true; }
  if (finalChar == 'H' && escLen == 0) { cursor = 0; redrawLine(); return true; }
  if (finalChar == 'F' && escLen == 0) { cursor = lineLen; redrawLine(); return true; }
  if (finalChar == '~') {
    if (escLen == 1 && escBuf[0] == '3') { deleteAtCursor(); return true; }
    if (escLen == 1 && (escBuf[0] == '1' || escBuf[0] == '7')) { cursor = 0; redrawLine(); return true; }
    if (escLen == 1 && (escBuf[0] == '4' || escBuf[0] == '8')) { cursor = lineLen; redrawLine(); return true; }
  }
  if (finalChar == 'A' && escLen == 0 && histCount > 0) {
    if (histPos < 0) histPos = int(histCount) - 1;
    else if (histPos > 0) --histPos;
    lineLen = strlen(hist[histPos]);
    memcpy(line, hist[histPos], lineLen + 1);
    cursor = lineLen;
    lineOverflow = false;
    redrawLine();
    return true;
  }
  if (finalChar == 'B' && escLen == 0 && histCount > 0 && histPos >= 0) {
    if (histPos + 1 < int(histCount)) {
      ++histPos;
      lineLen = strlen(hist[histPos]);
      memcpy(line, hist[histPos], lineLen + 1);
      cursor = lineLen;
    } else {
      histPos = -1;
      line[0] = 0;
      lineLen = 0;
      cursor = 0;
    }
    lineOverflow = false;
    redrawLine();
    return true;
  }
  // Unknown CSI sequence (e.g. F12 "\x1b[24~"): silently consumed, not valid input.
  return false;
}

bool SessionContext::feedInput(const uint8_t *data, size_t len, uint32_t /*nowMs*/,
                               CommandHandler onCommand, void *user) {
  if (!active || closeRequested || !data || !len) return false;
  bool validInput = false;

  for (size_t i = 0; i < len && active && !closeRequested; ++i) {
    uint8_t b = data[i];

    // Merge adjacent CRLF even when split across packets.
    if (prevCr) {
      prevCr = false;
      if (b == '\n') continue;
    }

    // Handle active escape sequence FSM first.
    if (esc != EscState::None) {
      if (esc == EscState::Esc) {
        if (b == '[') { esc = EscState::Csi; escLen = 0; continue; }
        if (b == ']') { esc = EscState::Osc; escLen = 0; continue; }
        if (b == 'O') { esc = EscState::Ss3; escLen = 0; continue; }
        // Single-byte ESC sequence consumed.
        esc = EscState::None;
        escLen = 0;
        continue;
      }
      if (esc == EscState::Ss3) {
        esc = EscState::None;
        escLen = 0;
        if (!inFlight) {
          if (b == 'H') { cursor = 0; redrawLine(); validInput = true; }
          else if (b == 'F') { cursor = lineLen; redrawLine(); validInput = true; }
        }
        continue;
      }
      if (esc == EscState::Csi) {
        if (b >= 0x40 && b <= 0x7e) {
          if (handleCsi(char(b))) validInput = true;
          esc = EscState::None;
          escLen = 0;
        } else if (escLen + 1 < sizeof escBuf) {
          escBuf[escLen++] = char(b);
        } else {
          // Overlong CSI discarded to safe boundary.
          esc = EscState::None;
          escLen = 0;
        }
        continue;
      }
      if (esc == EscState::Osc) {
        if (b == 0x07) { esc = EscState::None; escLen = 0; }
        else if (b == 0x1b) { esc = EscState::OscEsc; }
        else if (++escLen >= sizeof escBuf) { esc = EscState::None; escLen = 0; }
        continue;
      }
      if (esc == EscState::OscEsc) {
        esc = EscState::None;
        escLen = 0;
        continue;
      }
    }

    // Ctrl+C cancels active read or clears current line.
    if (b == 0x03) {
      validInput = true;
      utf8Need = utf8Have = 0;
      if (reader.open || inFlight) {
        cancel();
        writeStr(generation, "^C\r\n");
        if (active && !closeRequested) writePrompt();
      } else {
        clearLineState();
        writeStr(generation, "^C\r\n");
        writePrompt();
      }
      continue;
    }

    // While a file read is streaming, ignore other input until it finishes or Ctrl+C.
    if (reader.open || inFlight) continue;

    // Ctrl+D closes shell ONLY on empty line.
    if (b == 0x04) {
      validInput = true;
      if (lineLen == 0 && !lineOverflow) {
        writeStr(generation, "\r\n");
        closeRequested = true;
        break;
      }
      continue;
    }

    if (b == 0x1b) {
      utf8Need = utf8Have = 0;
      esc = EscState::Esc;
      escLen = 0;
      continue;
    }

    if (b == '\r' || b == '\n') {
      validInput = true;
      utf8Need = utf8Have = 0;
      if (b == '\r') prevCr = true;
      commitLine(onCommand, user);
      continue;
    }

    if (b == 0x08 || b == 0x7f) {
      validInput = true;
      utf8Need = utf8Have = 0;
      backspace();
      continue;
    }

    // Printable ASCII
    if (b >= 0x20 && b < 0x7f) {
      validInput = true;
      utf8Need = utf8Have = 0;
      insertBytes(&b, 1);
      continue;
    }

    // Multi-byte UTF-8 accumulation across packets
    if (b >= 0x80) {
      if (utf8Need == 0) {
        if ((b & 0xe0) == 0xc0) { utf8Buf[0] = b; utf8Need = 2; utf8Have = 1; }
        else if ((b & 0xf0) == 0xe0) { utf8Buf[0] = b; utf8Need = 3; utf8Have = 1; }
        else if ((b & 0xf8) == 0xf0) { utf8Buf[0] = b; utf8Need = 4; utf8Have = 1; }
        // Stray continuation or invalid lead byte ignored.
      } else {
        if ((b & 0xc0) == 0x80) {
          utf8Buf[utf8Have++] = b;
          if (utf8Have == utf8Need) {
            uint32_t cp = 0;
            if (decodeUtf8(utf8Buf, utf8Need, cp) == utf8Need && !(cp >= 0x80 && cp <= 0x9f)) {
              validInput = true;
              insertBytes(utf8Buf, utf8Need);
            }
            utf8Need = utf8Have = 0;
          }
        } else {
          // Broken UTF-8 sequence: reset and ignore.
          utf8Need = utf8Have = 0;
        }
      }
      continue;
    }
    // Other C0 control chars ignored.
  }

  return validInput;
}

bool SessionContext::beginFileRead(const char *relSdPath, uint32_t mountGen, uint32_t serial) {
  abortFileRead(false);
  if (!active || !shareEnabled || !relSdPath || !*relSdPath) return false;
  if (!Storage::sameMedium(mountGen, serial)) return false;
  Storage::ReadStream st{};
  if (Storage::openRead(relSdPath, st) != Storage::Error::Ok) return false;
  if (st.fileSize > MaxCatBytes) {
    Storage::closeRead(st);
    return false;
  }
  reader.open = true;
  reader.gen = generation;
  reader.mountGen = mountGen;
  reader.cardSerial = serial;
  reader.sent = 0;
  reader.stream = st;
  inFlight = true;
  cancelRequested = false;
  return true;
}

void SessionContext::abortFileRead(bool emitNotice) {
  if (reader.open) {
    Storage::closeRead(reader.stream);
    reader.open = false;
  }
  inFlight = false;
  if (emitNotice && active && !closeRequested) {
    writeLine(generation, "");
  }
}

void SessionContext::pumpFileRead(uint32_t /*nowMs*/) {
  if (!reader.open) return;
  if (!active || closeRequested || cancelRequested || reader.gen != generation ||
      !shareEnabled || !Storage::sameMedium(reader.mountGen, reader.cardSerial)) {
    abortFileRead(false);
    if (active && !closeRequested && !cancelRequested) {
      writeLine(generation, "\r\nError: share unavailable");
      writePrompt();
    }
    return;
  }
  // Backpressure: pause production when queue doesn't have enough room for a sanitized turn.
  if (outputFree() < OutputTurnMax) return;

  uint8_t raw[OutputTurnMax / 2];
  size_t want = sizeof raw;
  if (reader.sent + want > MaxCatBytes) want = MaxCatBytes - reader.sent;
  if (!want) {
    Storage::closeRead(reader.stream);
    reader.open = false;
    inFlight = false;
    writeLine(generation, "");
    writePrompt();
    return;
  }

  size_t got = 0;
  auto err = Storage::readStreamChunk(reader.stream, raw, want, got);
  if (err != Storage::Error::Ok) {
    abortFileRead(false);
    writeLine(generation, "\r\nError: read failed");
    writePrompt();
    return;
  }
  if (got == 0) {
    Storage::closeRead(reader.stream);
    reader.open = false;
    inFlight = false;
    writeLine(generation, "");
    writePrompt();
    return;
  }

  // Reject binary NUL bytes in remote text cat.
  for (size_t i = 0; i < got; ++i) {
    if (raw[i] == 0) {
      abortFileRead(false);
      writeLine(generation, "\r\nError: binary file not supported");
      writePrompt();
      return;
    }
  }
  reader.sent += got;
  writeSafeText(reader.gen, reinterpret_cast<const char *>(raw), got);
}

} // namespace CT::RemoteTerm
