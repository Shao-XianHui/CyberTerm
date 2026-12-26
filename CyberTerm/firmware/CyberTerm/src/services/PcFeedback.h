#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../command/Engine.h"

namespace CT {
// Non-blocking PC keyboard echo and command result queue.
// Echo is kept in a single overwriteable slot so stalled serial readers never
// accumulate stale edits or block keys, display, or SSH. Results have priority.
class PcFeedback {
  static constexpr size_t ResultCap = 1024;
  static constexpr size_t EchoCap = 128;
  char results[ResultCap]{};
  size_t resLen = 0;
  char echoBuf[EchoCap]{};
  size_t echoLen = 0;
  uint32_t trackedOp = 0;
  Status trackedStatus = Status::Ok;

  void pushResultRaw(const char *s, size_t n) {
    if (!n || n >= ResultCap) return;
    while (resLen + n > ResultCap) {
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
  void clear() {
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
      size_t n = resLen < avail ? resLen : avail;
      memcpy(out, results, n);
      memmove(results, results + n, resLen - n);
      resLen -= n;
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
