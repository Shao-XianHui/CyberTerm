#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#endif
#include "../command/Engine.h"

namespace CT {
// Non-blocking PC keyboard echo and command result queue.
// Echo is kept in a single overwriteable slot so stalled serial readers never
// accumulate stale edits or block keys, display, or SSH. Results have priority.
class PcFeedback {
  static constexpr size_t ResultCap = 1024;
  static constexpr size_t EchoCap = 128;
  // A complete help listing or numbered ed buffer can exceed the normal queue.
  // Grow only for human output and free on drain. Keep the legacy wire queue fixed.
  static constexpr size_t BurstCap = 12 * 1024;
  char base[ResultCap]{};
  char *results = base;
  size_t resLen = 0;
  char echoBuf[EchoCap]{};
  size_t echoLen = 0;
  uint32_t trackedOp = 0;
  Status trackedStatus = Status::Ok;
  bool machine = false;
  uint8_t warningOffset = 0;
  const char *warning = nullptr;

  void releaseBurst() {
    if (results != base) free(results);
    results = base;
    warning = nullptr;
    warningOffset = 0;
  }

  void pushResultRaw(const char *s, size_t n) {
    if (!n || n >= ResultCap) return;
    if (!machine && results == base && resLen + n > ResultCap && !warning) {
#ifdef ARDUINO_ARCH_ESP32
      char *burst = ESP.getFreePsram() >= 256 * 1024 + BurstCap
                    ? static_cast<char *>(ps_malloc(BurstCap)) : nullptr;
#else
      char *burst = static_cast<char *>(malloc(BurstCap));
#endif
      if (burst) {
        memcpy(burst,base,resLen);
        results = burst;
      }
    }
    const size_t capacity = results == base ? ResultCap : BurstCap;
    while (resLen + n > capacity) {
      if (!machine && !warning) warning = CT_TEXT(PcOutputLost);
      // Drop oldest complete line so the most recent result is preserved.
      const char *nl = static_cast<const char *>(memchr(results, '\n', resLen));
      if (!nl) {
        resLen = 0;
        break;
      }
      size_t drop = size_t(nl - results) + 1;
      memmove(results, results + drop, resLen - drop);
      resLen -= drop;
    }
    memcpy(results + resLen, s, n);
    resLen += n;
  }

public:
  PcFeedback() = default;
  PcFeedback(const PcFeedback &) = delete;
  PcFeedback &operator=(const PcFeedback &) = delete;
  ~PcFeedback() { releaseBurst(); }
  bool protocol() const { return machine; }
  void begin(bool useProtocol) {
    clear();
    machine = useProtocol;
  }

  void clear() {
    releaseBurst();
    resLen = 0;
    echoLen = 0;
    trackedOp = 0;
    trackedStatus = Status::Ok;
  }

  void echoLine(const char *text, unsigned cursorPos, const char *prefix = ":") {
    if (!text) text = "";
    if (!prefix) prefix = ":";
    size_t len = strlen(text);
    if (cursorPos > len) cursorPos = unsigned(len);
    unsigned start=cursorPos>48?cursorPos-48:0;
    cursorPos-=start;text+=start;len-=start;
    if(len>52)len=52;
    int n = snprintf(echoBuf, sizeof echoBuf, "\r%s%.*s\x1b[K", prefix, int(len), text);
    if (n < 0 || size_t(n) >= sizeof echoBuf) {
      echoLen = 0;
      return;
    }
    if (cursorPos < len) {
      int m = snprintf(echoBuf + n, sizeof echoBuf - size_t(n), "\x1b[%uD",
                       unsigned(len - cursorPos));
      if (m > 0 && size_t(n + m) < sizeof echoBuf) n += m;
    }
    echoLen = size_t(n);
  }

  void echoCancel() {
    // Erase the cancelled ':' line and return to column 0.
    static constexpr char clr[] = "\r\x1b[K";
    memcpy(echoBuf, clr, sizeof(clr) - 1);
    echoLen = sizeof(clr) - 1;
  }

  void echoSubmit() {
    // Commit current line (if still unsent, keep it before newline if room, else just newline).
    if (echoLen) {
      pushResultRaw(echoBuf, echoLen);
      echoLen = 0;
    }
    pushResultRaw("\r\n", 2);
  }

  void emitRaw(const char *text) {
    if (!text || !*text) return;
    pushResultRaw(text, strlen(text));
  }

  void emitStatus(const Result &r) {
    if (!machine) {
      const char *text = r.message;
      if (!text || !*text) {
        switch (r.status) {
          case Status::Ok: return;
          case Status::Confirm: text = CT_TEXT(ConfirmOnDevice); break;
          case Status::Pending: text = CT_TEXT(PcWaiting); break;
          case Status::Cancelled: text = CT_TEXT(Cancelled); break;
          default: text = CT_TEXT(Failed); break;
        }
      }
      if (!r.ok() && r.status != Status::Confirm && r.status != Status::Pending &&
          r.status != Status::Cancelled) emitRaw("ERR: ");
      emitRaw(text);
      emitRaw("\r\n");
      return;
    }
    char line[256]{};
    int n = 0;
    switch (r.status) {
      case Status::Ok:
        if (r.message && *r.message) n = snprintf(line, sizeof line, "OK %s\r\n", r.message);
        else n = snprintf(line, sizeof line, "OK\r\n");
        break;
      case Status::Pending:
        n = snprintf(line, sizeof line, "PENDING\r\n");
        break;
      case Status::Confirm:
        n = snprintf(line, sizeof line, "CONFIRM on device\r\n");
        break;
      case Status::Cancelled:
        n = snprintf(line, sizeof line, "ERROR %s\r\n",
                     (r.message && *r.message) ? r.message : "Cancelled");
        break;
      case Status::Timeout:
        n = snprintf(line, sizeof line, "ERROR %s\r\n",
                     (r.message && *r.message) ? r.message : "Timed out");
        break;
      default:
        n = snprintf(line, sizeof line, "ERROR %s\r\n",
                     (r.message && *r.message) ? r.message : "Failed");
        break;
    }
    if (n > 0 && size_t(n) < sizeof line) pushResultRaw(line, size_t(n));
  }

  void track(const Result &r) {
    emitStatus(r);
    if ((r.status == Status::Pending || r.status == Status::Confirm) && r.operation) {
      trackedOp = r.operation;
      trackedStatus = r.status;
    } else {
      trackedOp = 0;
    }
  }

  void poll(Result (*query)(uint32_t)) {
    if (!trackedOp || !query) return;
    Result r = query(trackedOp);
    if (r.status == trackedStatus) return;
    trackedStatus = r.status;
    emitStatus(r);
    if (r.status != Status::Pending && r.status != Status::Confirm) {
      trackedOp = 0;
    }
  }

  uint32_t activeOp() const { return trackedOp; }
  bool pending() const { return resLen > 0 || echoLen > 0; }

  // Non-blocking drain: write results first, then latest echo atomically if space allows.
  size_t drain(char *out, size_t avail) {
    if (!out || !avail) return 0;
    if (resLen) {
      if (warning) {
        size_t len = strlen(warning + warningOffset);
        size_t n = avail < len ? avail : len;
        memcpy(out,warning + warningOffset,n);
        warningOffset += n;
        if (n == len) { warning = nullptr; warningOffset = 0; }
        return n;
      }
      size_t n = resLen < avail ? resLen : avail;
      memcpy(out, results, n);
      memmove(results, results + n, resLen - n);
      resLen -= n;
      if (!resLen) releaseBurst();
      return n;
    }
    if (echoLen && avail >= echoLen) {
      size_t n = echoLen;
      memcpy(out, echoBuf, n);
      echoLen = 0;
      return n;
    }
    return 0;
  }
};
} // namespace CT
