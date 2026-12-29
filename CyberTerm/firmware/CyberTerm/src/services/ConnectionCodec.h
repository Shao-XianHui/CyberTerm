#pragma once
#include "../../Fields.h"
#include "../../Profiles.h"
#include <stdio.h>
#include <string.h>

namespace CT::Vfs {
// V2.3 canonical public connection text format (CT-CONNECTION 1).
// Never includes passwords, private keys, PINs, or trusted host fingerprints.
struct ConnectionCodec {
  static constexpr size_t MaxBytes = 1024;
  static constexpr const char *Header = "CT-CONNECTION 1";

  static bool format(const Profiles::Login &t, char *out, size_t cap, size_t *outLen = nullptr) {
    if (!out || cap < 64) return false;
    int n = snprintf(out, cap,
                     "CT-CONNECTION 1\nhost=%s\nport=%u\nuser=%s\nauth=%s\n",
                     t.host, unsigned(t.port ? t.port : 22), t.user,
                     t.usesKey() ? "key" : "password");
    if (n <= 0 || size_t(n) >= cap || size_t(n) > MaxBytes) return false;
    if (outLen) *outLen = size_t(n);
    return true;
  }

  static bool validUserField(const char *s) {
    for (; *s; ++s) {
      unsigned char c = uint8_t(*s);
      if (c <= 32 || c >= 127) return false;
    }
    return true;
  }

  static bool parse(const char *data, size_t len, Profiles::Login &out) {
    Profiles::wipe(&out, sizeof out);
    if (!data || !len || len > MaxBytes) return false;
    // Reject NUL and non-LF/CR control bytes or non-ASCII bytes upfront.
    for (size_t i = 0; i < len; ++i) {
      unsigned char c = uint8_t(data[i]);
      if (c == '\n') continue;
      if (c == '\r') {
        if (i + 1 >= len || data[i + 1] != '\n') return false;
        continue;
      }
      if (c < 32 || c >= 127) return false;
    }

    const char *p = data;
    const char *end = data + len;
    auto nextLine = [&](char *dst, size_t cap) -> bool {
      if (p >= end) return false;
      const char *start = p;
      while (p < end && *p != '\n' && *p != '\r') ++p;
      size_t n = size_t(p - start);
      if (p < end) {
        if (*p == '\r') ++p;
        if (p < end && *p == '\n') ++p;
      }
      if (n >= cap) return false;
      memcpy(dst, start, n);
      dst[n] = 0;
      return true;
    };

    char line[128]{};
    // 1. Version header
    if (!nextLine(line, sizeof line) || strcmp(line, Header)) return false;
    // 2. host=<host>
    if (!nextLine(line, sizeof line) || strncmp(line, "host=", 5)) return false;
    const char *host = line + 5;
    if (strlen(host) >= sizeof out.host) return false;
    if (*host && !validHost(host)) return false;
    strlcpy(out.host, host, sizeof out.host);
    // 3. port=<1..65535>
    if (!nextLine(line, sizeof line) || strncmp(line, "port=", 5)) return false;
    const char *portStr = line + 5;
    if (!*portStr || portStr[0] == '0') return false;
    unsigned port = parsePort(portStr);
    if (!port) return false;
    out.port = uint16_t(port);
    // 4. user=<user>
    if (!nextLine(line, sizeof line) || strncmp(line, "user=", 5)) return false;
    const char *user = line + 5;
    if (strlen(user) >= sizeof out.user || !validUserField(user)) return false;
    strlcpy(out.user, user, sizeof out.user);
    // 5. auth=password|key
    if (!nextLine(line, sizeof line) || strncmp(line, "auth=", 5)) return false;
    const char *auth = line + 5;
    if (!strcmp(auth, "key")) {
      strlcpy(out.password, Profiles::Login::KeyMarker, sizeof out.password);
    } else if (!strcmp(auth, "password")) {
      out.password[0] = 0;
    } else {
      return false;
    }
    // No trailing records or extra blank lines allowed.
    if (p != end) return false;
    out.finger[0] = 0;
    return true;
  }
};
} // namespace CT::Vfs
