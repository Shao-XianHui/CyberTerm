#include "Script.h"
#include <stdio.h>
#include <string.h>

namespace CT::Script {
static char sDetail[128]{};

const char *lastDetail() { return sDetail; }

static Result failAt(Status status, const char *path, unsigned line, const char *reason,
                     const char *overrideMsg = nullptr) {
  const char *name = path && *path ? path : "script";
  snprintf(sDetail, sizeof sDetail, "%s:%u: %s", name, line, reason);
  return {status, overrideMsg ? overrideMsg : sDetail};
}

static const char *baseName(const char *path) {
  const char *sl = strrchr(path, '/');
  return sl ? sl + 1 : path;
}

Result check(const char *relPath, const Context &ctx, bool isOnline,
             size_t freePsram, Plan &plan) {
  plan.clear();
  sDetail[0] = 0;
  if (!relPath || !*relPath) {
    return {Status::Invalid, "Usage: :source <path|%>"};
  }
  static char norm[Storage::MaxPath];
  norm[0] = 0;
  auto rerr = Storage::resolveReadPath(relPath, norm, sizeof norm);
  if (rerr != Storage::Error::Ok) {
    return {rerr == Storage::Error::InvalidPath ? Status::Invalid : Status::Failed,
            Storage::errorMessage(rerr)};
  }

  static char raw[MaxFileBytes + 1];
  size_t len = 0;
  auto err = Storage::readAll(norm, raw, sizeof raw, len);
  if (err != Storage::Error::Ok) {
    return {Status::Failed, Storage::errorMessage(err)};
  }
  for (size_t i = 0; i < len; ++i) {
    if (raw[i] == 0) {
      snprintf(sDetail, sizeof sDetail, "%s: binary file not supported", norm);
      return {Status::Invalid, sDetail};
    }
  }
  raw[len] = 0;

  snprintf(plan.path, sizeof plan.path, "%s", norm);
  plan.isCtrc = !strcmp(norm, "ctrc") || !strcmp(baseName(norm), "ctrc");

  const char *p = raw;
  unsigned lineNo = 0;
  unsigned sshLine = 0;
  char sshAlias[25]{};
  while (*p) {
    ++lineNo;
    const char *eol = strchr(p, '\n');
    size_t lineLen = eol ? size_t(eol - p) : strlen(p);
    const char *next = eol ? eol + 1 : p + lineLen;

    while (lineLen && (p[lineLen - 1] == '\r' || p[lineLen - 1] == ' ' || p[lineLen - 1] == '\t'))
      --lineLen;
    while (lineLen && (*p == ' ' || *p == '\t')) {
      ++p;
      --lineLen;
    }

    if (!lineLen || *p == '#') {
      p = next;
      continue;
    }
    if (lineLen > 64) {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo, "line too long");
    }

    char line[65]{};
    memcpy(line, p, lineLen);
    line[lineLen] = 0;

    if (line[0] == ':') {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo, "omit leading ':'");
    }

    size_t vlen = strcspn(line, " \t");
    if (!vlen || vlen >= sizeof(Step::name)) {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo, "unknown command");
    }
    char verb[16]{};
    memcpy(verb, line, vlen);
    const char *arg = line + vlen;
    while (*arg == ' ' || *arg == '\t') ++arg;

    if (sshLine) {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo,
                    !strcmp(verb, "ssh") ? "duplicate ssh" : "command after ssh");
    }

    if (!strcmp(verb, "sound")) {
      if (strcmp(arg, "on") && strcmp(arg, "off")) {
        plan.clear();
        return failAt(Status::Invalid, norm, lineNo, "use sound on|off");
      }
      if (plan.stepCount >= MaxSteps) {
        plan.clear();
        return failAt(Status::Invalid, norm, lineNo, "too many commands");
      }
      Step &st = plan.steps[plan.stepCount++];
      snprintf(st.name, sizeof st.name, "%s", "sound");
      snprintf(st.arg, sizeof st.arg, "%s", arg);
      plan.hasSound = true;
      plan.soundOn = !strcmp(arg, "on");
    } else if (!strcmp(verb, "ssh")) {
      if (plan.isCtrc) {
        plan.clear();
        return failAt(Status::Denied, norm, lineNo, "ssh not allowed in ctrc");
      }
      if (!*arg || strchr(arg, ' ') || strchr(arg, '\t') || strchr(arg, '@') ||
          strchr(arg, ':') || arg[0] == '-' || !Profiles::validAlias(arg)) {
        plan.clear();
        return failAt(Status::Invalid, norm, lineNo, "use saved alias only");
      }
      sshLine = lineNo;
      snprintf(sshAlias, sizeof sshAlias, "%s", arg);
    } else {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo, "command not allowed");
    }
    p = next;
  }

  if (!plan.stepCount && !sshLine) {
    plan.clear();
    snprintf(sDetail, sizeof sDetail, "%s: empty script", norm);
    return {Status::Invalid, sDetail};
  }

  if (sshLine) {
    if (ctx.session) {
      plan.clear();
      return failAt(Status::Busy, norm, sshLine, "End SSH first (:q)", "End SSH first (:q)");
    }
    if (!isOnline) {
      plan.clear();
      return failAt(Status::Denied, norm, sshLine, "Offline. Connect Wi-Fi first",
                    "Offline. Connect Wi-Fi first");
    }
    int idx = Profiles::accountByAlias(sshAlias);
    static Profiles::Login rec;
    Profiles::wipe(&rec, sizeof rec);
    if (idx < 0 || !Profiles::ssh.read(idx, rec)) {
      plan.clear();
      return failAt(Status::Failed, norm, sshLine, "Account not found", "Account not found");
    }
    if (rec.usesKey() && !Profiles::hasKey()) {
      Profiles::wipe(&rec, sizeof rec);
      plan.clear();
      return failAt(Status::Failed, norm, sshLine, "Device key unavailable",
                    "Device key unavailable");
    }
    if (freePsram < 256 * 1024) {
      Profiles::wipe(&rec, sizeof rec);
      plan.clear();
      return failAt(Status::Failed, norm, sshLine, "Not enough SSH memory",
                    "Not enough SSH memory");
    }
    plan.hasSsh = true;
    plan.target = rec;
    Profiles::wipe(&rec, sizeof rec);
  }

  plan.valid = true;
  return {Status::Ok};
}
} // namespace CT::Script
