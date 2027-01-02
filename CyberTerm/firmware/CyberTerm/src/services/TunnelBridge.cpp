#include "TunnelBridge.h"
#include <string.h>

namespace CT::TunnelBridge {

size_t RingBuf::push(const uint8_t *src, size_t n) {
  if (!src || !n || len >= DirBufCap) return 0;
  size_t avail = DirBufCap - len;
  size_t take = n < avail ? n : avail;
  size_t tail = (head + len) % DirBufCap;
  size_t first = DirBufCap - tail;
  if (first > take) first = take;
  memcpy(data + tail, src, first);
  if (take > first) memcpy(data, src + first, take - first);
  len += take;
  return take;
}

size_t RingBuf::peek(uint8_t *dst, size_t maxLen) const {
  if (!dst || !maxLen || !len) return 0;
  size_t take = len < maxLen ? len : maxLen;
  size_t first = DirBufCap - head;
  if (first > take) first = take;
  memcpy(dst, data + head, first);
  if (take > first) memcpy(dst + first, data, take - first);
  return take;
}

void RingBuf::consume(size_t n) {
  if (!n) return;
  if (n >= len) {
    head = 0;
    len = 0;
  } else {
    head = (head + n) % DirBufCap;
    len -= n;
  }
}

void BidirectionalPump::reset() {
  gwToLocal.clear();
  localToGw.clear();
  gwEof = false;
  localEof = false;
  localWriteClosed = false;
  gwWriteClosed = false;
  cancelled = false;
  stalled = false;
  halfCloseSinceMs = 0;
  stallSinceMs = 0;
  bytesGwToLocal = 0;
  bytesLocalToGw = 0;
}

size_t BidirectionalPump::onGwRead(const uint8_t *src, size_t len, uint32_t nowMs) {
  if (cancelled || gwEof || !src || !len) return 0;
  size_t n = gwToLocal.push(src, len);
  if (n > 0) stallSinceMs = nowMs ? nowMs : 1;
  return n;
}

size_t BidirectionalPump::onLocalRead(const uint8_t *src, size_t len, uint32_t nowMs) {
  if (cancelled || localEof || !src || !len) return 0;
  size_t n = localToGw.push(src, len);
  if (n > 0) stallSinceMs = nowMs ? nowMs : 1;
  return n;
}

size_t BidirectionalPump::nextToLocal(uint8_t *dst, size_t maxLen) const {
  if (cancelled || localWriteClosed) return 0;
  if (maxLen > TurnMax) maxLen = TurnMax;
  return gwToLocal.peek(dst, maxLen);
}

void BidirectionalPump::ackToLocal(size_t written, uint32_t nowMs) {
  if (!written) return;
  gwToLocal.consume(written);
  bytesGwToLocal += written;
  stallSinceMs = (gwToLocal.empty() && localToGw.empty()) ? 0 : (nowMs ? nowMs : 1);
}

size_t BidirectionalPump::nextToGw(uint8_t *dst, size_t maxLen) const {
  if (cancelled || gwWriteClosed) return 0;
  if (maxLen > TurnMax) maxLen = TurnMax;
  return localToGw.peek(dst, maxLen);
}

void BidirectionalPump::ackToGw(size_t written, uint32_t nowMs) {
  if (!written) return;
  localToGw.consume(written);
  bytesLocalToGw += written;
  stallSinceMs = (gwToLocal.empty() && localToGw.empty()) ? 0 : (nowMs ? nowMs : 1);
}

void BidirectionalPump::markGwEof(uint32_t nowMs) {
  gwEof = true;
  if (!halfCloseSinceMs) halfCloseSinceMs = nowMs ? nowMs : 1;
}

void BidirectionalPump::markLocalEof(uint32_t nowMs) {
  localEof = true;
  if (!halfCloseSinceMs) halfCloseSinceMs = nowMs ? nowMs : 1;
}

bool BidirectionalPump::tick(uint32_t nowMs) {
  if (cancelled) return false;
  if (gwEof && localEof && gwToLocal.empty() && localToGw.empty()) return false;

  // Half-close drain limit (3 seconds)
  if ((gwEof || localEof) && halfCloseSinceMs) {
    if (uint32_t(nowMs - halfCloseSinceMs) >= HalfCloseDrainMs) {
      return false;
    }
  }

  // Sustained stall / congestion timeout (15 seconds with buffered data and zero progress)
  if (!gwToLocal.empty() || !localToGw.empty()) {
    if (!stallSinceMs) {
      stallSinceMs = nowMs ? nowMs : 1;
    } else if (uint32_t(nowMs - stallSinceMs) >= StallTimeoutMs) {
      stalled = true;
      return false;
    }
  } else {
    stallSinceMs = 0;
  }

  return true;
}

} // namespace CT::TunnelBridge
