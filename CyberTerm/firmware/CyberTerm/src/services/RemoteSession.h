#pragma once
#include "../config/FeaturesConfig.h"
#include "../command/Engine.h"
#include "Storage.h"
#include <stddef.h>
#include <stdint.h>

namespace CT::RemoteTerm {

static constexpr size_t InputLineMax = CT::CommandLimit; // 400 B
static constexpr size_t OutputQueueCap = 2048;
static constexpr size_t OutputTurnMax = 512;
static constexpr size_t MaxCatBytes = 64 * 1024;
static constexpr uint32_t SlowDrainTimeoutMs = 15000;
static constexpr uint16_t DefaultCols = 80;
static constexpr uint16_t DefaultRows = 24;
static constexpr uint16_t MinCols = 20;
static constexpr uint16_t MaxCols = 240;
static constexpr uint16_t MinRows = 5;
static constexpr uint16_t MaxRows = 100;
static constexpr size_t VolatileHistSlots = 4;
static constexpr size_t VolatileHistLen = 128;

// Compute terminal display column width for a Unicode codepoint (1 or 2).
uint8_t codepointWidth(uint32_t cp);

// Sanitize untrusted text (file contents / filenames) so no ESC/OSC/CSI/C0/C1
// control sequences can manipulate the remote terminal. Converts LF to CRLF.
size_t sanitizeText(const char *src, size_t srcLen, char *dst, size_t dstCap);

struct SessionContext {
  uint32_t sessionId = 0;
  uint32_t generation = 0;
  uint16_t cols = DefaultCols;
  uint16_t rows = DefaultRows;
  bool shareEnabled = false;
  uint32_t shareMountGen = 0;
  uint32_t shareCardSerial = 0;
  char cwd[Storage::MaxPath] = "/";

  // Line editor state
  char line[InputLineMax + 1]{};
  size_t lineLen = 0;
  size_t cursor = 0;
  bool lineOverflow = false;
  bool prevCr = false;

  // Cross-packet UTF-8 accumulator
  uint8_t utf8Buf[4]{};
  uint8_t utf8Need = 0;
  uint8_t utf8Have = 0;

  // Escape sequence FSM
  enum class EscState : uint8_t { None, Esc, Csi, Osc, OscEsc, Ss3 };
  EscState esc = EscState::None;
  char escBuf[64]{};
  size_t escLen = 0;

  // Optional volatile history (wiped on exit, never persisted to CTH2)
  char hist[VolatileHistSlots][VolatileHistLen]{};
  size_t histCount = 0;
  int histPos = -1;

  // Bounded output ring buffer
  uint8_t outBuf[OutputQueueCap]{};
  size_t outHead = 0;
  size_t outLen = 0;
  uint32_t stalledSinceMs = 0;

  // Lifecycle & cancellation
  bool active = false;
  bool inFlight = false;
  bool cancelRequested = false;
  bool closeRequested = false;
  bool slowClosed = false;

  // Chunked file read state (for remote `cat`)
  struct FileRead {
    bool open = false;
    uint32_t gen = 0;
    uint32_t mountGen = 0;
    uint32_t cardSerial = 0;
    size_t sent = 0;
    Storage::ReadStream stream{};
  } reader;

  using CommandHandler = void (*)(SessionContext &ctx, const char *line, void *user);

  void start(uint32_t id, uint32_t gen, bool allowShare, uint32_t mountGen, uint32_t serial);
  void close();
  void cancel();
  void invalidateShare();

  // Window resize: ignores 0; clamps non-zero to [20..240] x [5..100].
  void resize(uint32_t newCols, uint32_t newRows);

  // Output queue helpers (generation-checked).
  size_t outputFree() const { return OutputQueueCap - outLen; }
  size_t outputPending() const { return outLen; }
  size_t writeRaw(uint32_t gen, const char *data, size_t len);
  size_t writeStr(uint32_t gen, const char *text);
  size_t writeLine(uint32_t gen, const char *text);
  size_t writeSafeText(uint32_t gen, const char *data, size_t len);
  void writePrompt();
  void redrawLine();

  // Drain pending output bytes to transport. Returns bytes copied out.
  size_t peekOutput(uint8_t *dst, size_t maxLen) const;
  void consumeOutput(size_t n, uint32_t nowMs);
  bool checkSlowDrain(uint32_t nowMs);

  // Feed incoming bytes from SSH channel. Returns true if valid user input was seen.
  bool feedInput(const uint8_t *data, size_t len, uint32_t nowMs,
                 CommandHandler onCommand, void *user);

  // Start / pump chunked read of an already-validated share file.
  bool beginFileRead(const char *relSdPath, uint32_t mountGen, uint32_t serial);
  void abortFileRead(bool emitNotice);
  void pumpFileRead(uint32_t nowMs);

private:
  void clearLineState();
  void pushHistory(const char *cmd);
  void insertBytes(const uint8_t *bytes, size_t n);
  void backspace();
  void deleteAtCursor();
  void moveLeft();
  void moveRight();
  void commitLine(CommandHandler onCommand, void *user);
  bool handleCsi(char finalChar);
  void formatPrompt(char *out, size_t cap) const;
  size_t lineDisplayCols(size_t upToByte) const;
};

} // namespace CT::RemoteTerm
