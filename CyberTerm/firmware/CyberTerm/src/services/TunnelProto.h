#pragma once
#include "TunnelAuth.h"
#include <stddef.h>
#include <stdint.h>

namespace CT::TunnelProto {

static constexpr size_t MaxReceiptBytes = 2048;
static constexpr size_t MaxLineBytes = 256;

enum class ReceiptStatus : uint8_t {
  Pending,
  Ok,
  PortConflict,
  AuthDenied,
  Mismatch,
  Overflow,
  PrematureEof,
  FormatError
};

// Build the strictly controlled frps 0.70.1 SSH gateway exec payload:
// "tcp --proxy_name <name> --remote_port <port>"
bool buildExecCommand(const TunnelAuth::Config &cfg, char *out, size_t cap);

// Bounded streaming parser for frps 0.70.1 gateway registration receipt.
// Rejects >2048 B total, >256 B line, duplicate conflicting fields, substring
// port matches, fake "success" text, and premature EOF.
struct ReceiptParser {
  size_t totalBytes = 0;
  char lineBuf[MaxLineBytes + 1]{};
  size_t lineLen = 0;

  bool seenType = false;
  bool seenName = false;
  bool seenRemote = false;
  char parsedType[16]{};
  char parsedName[33]{};
  uint16_t parsedPort = 0;
  ReceiptStatus status = ReceiptStatus::Pending;

  void reset();
  ReceiptStatus feed(const char *data, size_t len, const TunnelAuth::Config &expected);
  ReceiptStatus finishEof();

private:
  void processLine(const char *line, const TunnelAuth::Config &expected);
};

} // namespace CT::TunnelProto
