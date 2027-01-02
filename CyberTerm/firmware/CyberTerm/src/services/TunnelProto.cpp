#include "TunnelProto.h"
#include <Arduino.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace CT::TunnelProto {

bool buildExecCommand(const TunnelAuth::Config &cfg, char *out, size_t cap) {
  if (!out || cap < 32 || !cfg.valid()) return false;
  int n = snprintf(out, cap, "tcp --proxy_name %s --remote_port %u",
                   cfg.proxyName, unsigned(cfg.remotePort));
  return n > 0 && size_t(n) < cap;
}

void ReceiptParser::reset() {
  totalBytes = 0;
  lineBuf[0] = 0;
  lineLen = 0;
  seenType = false;
  seenName = false;
  seenRemote = false;
  parsedType[0] = 0;
  parsedName[0] = 0;
  parsedPort = 0;
  status = ReceiptStatus::Pending;
}

static const char *skipWs(const char *s) {
  while (*s == ' ' || *s == '\t') ++s;
  return s;
}

static void trimRight(char *s) {
  size_t n = strlen(s);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) s[--n] = 0;
}

static bool extractExactPort(const char *addr, uint16_t &outPort) {
  outPort = 0;
  if (!addr || !*addr) return false;
  const char *colon = strrchr(addr, ':');
  if (!colon || !colon[1]) return false;
  const char *p = colon + 1;
  uint32_t val = 0;
  size_t digits = 0;
  while (*p) {
    if (*p < '0' || *p > '9') return false;
    val = val * 10u + uint32_t(*p - '0');
    if (val > 65535u) return false;
    ++digits;
    ++p;
  }
  if (!digits || val == 0) return false;
  outPort = uint16_t(val);
  return true;
}

static bool containsCaseInsensitive(const char *hay, const char *needle) {
  if (!hay || !needle || !*needle) return false;
  size_t nlen = strlen(needle);
  for (const char *p = hay; *p; ++p) {
    size_t i = 0;
    while (i < nlen && p[i] && tolower(static_cast<unsigned char>(p[i])) ==
                                   tolower(static_cast<unsigned char>(needle[i]))) {
      ++i;
    }
    if (i == nlen) return true;
  }
  return false;
}

void ReceiptParser::processLine(const char *rawLine, const TunnelAuth::Config &expected) {
  if (status != ReceiptStatus::Pending) return;
  char line[MaxLineBytes + 1];
  strlcpy(line, rawLine, sizeof line);
  trimRight(line);
  const char *p = skipWs(line);
  if (!*p) return;

  // Detect explicit gateway errors first.
  if (containsCaseInsensitive(p, "port already used") ||
      containsCaseInsensitive(p, "port unavailable") ||
      containsCaseInsensitive(p, "already exists")) {
    status = ReceiptStatus::PortConflict;
    return;
  }
  if (containsCaseInsensitive(p, "authorization failed") ||
      containsCaseInsensitive(p, "permission denied") ||
      containsCaseInsensitive(p, "not allowed")) {
    status = ReceiptStatus::AuthDenied;
    return;
  }

  // Parse "Key: Value" lines (frps 0.70.1 terminal receipt format).
  const char *colon = strchr(p, ':');
  if (!colon) return;
  size_t klen = size_t(colon - p);
  while (klen && (p[klen - 1] == ' ' || p[klen - 1] == '\t')) --klen;
  const char *val = skipWs(colon + 1);

  if (klen == 4 && !strncmp(p, "Type", 4)) {
    if (seenType) { status = ReceiptStatus::Mismatch; return; }
    seenType = true;
    strlcpy(parsedType, val, sizeof parsedType);
    if (strcmp(parsedType, "tcp") != 0) { status = ReceiptStatus::Mismatch; return; }
  } else if (klen == 9 && !strncmp(p, "ProxyName", 9)) {
    if (seenName) { status = ReceiptStatus::Mismatch; return; }
    seenName = true;
    strlcpy(parsedName, val, sizeof parsedName);
    if (strcmp(parsedName, expected.proxyName) != 0) { status = ReceiptStatus::Mismatch; return; }
  } else if (klen == 13 && !strncmp(p, "RemoteAddress", 13)) {
    if (seenRemote) { status = ReceiptStatus::Mismatch; return; }
    seenRemote = true;
    uint16_t port = 0;
    if (!extractExactPort(val, port) || port != expected.remotePort) {
      status = ReceiptStatus::Mismatch;
      return;
    }
    parsedPort = port;
  }

  if (seenType && seenName && seenRemote) {
    status = ReceiptStatus::Ok;
  }
}

ReceiptStatus ReceiptParser::feed(const char *data, size_t len, const TunnelAuth::Config &expected) {
  if (status != ReceiptStatus::Pending || !data || !len) return status;
  for (size_t i = 0; i < len && status == ReceiptStatus::Pending; ++i) {
    if (++totalBytes > MaxReceiptBytes) {
      status = ReceiptStatus::Overflow;
      return status;
    }
    char c = data[i];
    if (c == 0) {
      status = ReceiptStatus::FormatError;
      return status;
    }
    if (c == '\n') {
      lineBuf[lineLen] = 0;
      processLine(lineBuf, expected);
      lineLen = 0;
    } else if (c != '\r') {
      if (lineLen >= MaxLineBytes) {
        status = ReceiptStatus::Overflow;
        return status;
      }
      lineBuf[lineLen++] = c;
    }
  }
  return status;
}

ReceiptStatus ReceiptParser::finishEof() {
  if (status == ReceiptStatus::Ok) return status;
  if (status == ReceiptStatus::Pending) {
    status = ReceiptStatus::PrematureEof;
  }
  return status;
}

} // namespace CT::TunnelProto
