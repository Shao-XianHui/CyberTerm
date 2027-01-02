#pragma once
#include <stddef.h>
#include <stdint.h>

namespace CT::TunnelBridge {

static constexpr size_t DirBufCap = 1024;
static constexpr size_t TurnMax = 512;
static constexpr uint32_t HalfCloseDrainMs = 3000;
static constexpr uint32_t StallTimeoutMs = 15000;

struct RingBuf {
  uint8_t data[DirBufCap]{};
  size_t head = 0;
  size_t len = 0;

  void clear() { head = 0; len = 0; }
  size_t used() const { return len; }
  size_t freeSpace() const { return DirBufCap - len; }
  bool empty() const { return len == 0; }

  size_t push(const uint8_t *src, size_t n);
  size_t peek(uint8_t *dst, size_t maxLen) const;
  void consume(size_t n);
};

// Bounded bidirectional byte pump between outer SSH forwarded channel and
// inner loopback TCP socket. Never allocates per chunk, never duplicates bytes.
struct BidirectionalPump {
  RingBuf gwToLocal;
  RingBuf localToGw;

  bool gwEof = false;
  bool localEof = false;
  bool localWriteClosed = false;
  bool gwWriteClosed = false;
  bool cancelled = false;
  bool stalled = false;

  uint32_t halfCloseSinceMs = 0;
  uint32_t stallSinceMs = 0;
  uint64_t bytesGwToLocal = 0;
  uint64_t bytesLocalToGw = 0;

  void reset();
  void cancel() { cancelled = true; }

  // Feed bytes read from gateway channel / local loopback socket.
  size_t onGwRead(const uint8_t *src, size_t len, uint32_t nowMs);
  size_t onLocalRead(const uint8_t *src, size_t len, uint32_t nowMs);

  // Pull bounded chunk (<= TurnMax) to write to local socket / gateway channel.
  size_t nextToLocal(uint8_t *dst, size_t maxLen) const;
  void ackToLocal(size_t written, uint32_t nowMs);

  size_t nextToGw(uint8_t *dst, size_t maxLen) const;
  void ackToGw(size_t written, uint32_t nowMs);

  void markGwEof(uint32_t nowMs);
  void markLocalEof(uint32_t nowMs);

  // True when half-close shutdown should be sent on that side.
  bool shouldCloseLocalWrite() const { return gwEof && gwToLocal.empty() && !localWriteClosed; }
  bool shouldCloseGwWrite() const { return localEof && localToGw.empty() && !gwWriteClosed; }

  // Check timeouts and completion. Returns true while bridge should stay alive.
  bool tick(uint32_t nowMs);
};

} // namespace CT::TunnelBridge
