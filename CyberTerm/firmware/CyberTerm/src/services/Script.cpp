#include "Script.h"
#include "Options.h"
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
    return {Status::Invalid, CT_TEXT(UsageSourcePath)};
  }
  if (relPath[0] == '~') {
    return {Status::Invalid, CT_TEXT(TildeMovedToConnections)};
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
      snprintf(sDetail, sizeof sDetail, CT_TEXT(BinaryFileNotSupported), norm);
      return {Status::Invalid, sDetail};
    }
  }
  raw[len] = 0;

  snprintf(plan.path, sizeof plan.path, "%s", norm);
  plan.isCtrc = !strcmp(baseName(norm), "ctrc") || !strcmp(baseName(norm), ".ctrc");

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

    if (!lineLen || *p == '#' || *p == '"') {
      p = next;
      continue;
    }
    if (lineLen > 64) {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo, CT_TEXT(LineTooLong));
    }

    char line[65]{};
    memcpy(line, p, lineLen);
    line[lineLen] = 0;

    if (line[0] == ':') {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo, CT_TEXT(OmitLeading));
    }

    size_t vlen = strcspn(line, " \t");
    if (!vlen || vlen >= sizeof(Step::name)) {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo, CT_TEXT(UnknownCommand));
    }
    char verb[16]{};
    memcpy(verb, line, vlen);
    const char *arg = line + vlen;
    while (*arg == ' ' || *arg == '\t') ++arg;

    if (sshLine) {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo,
                    !strcmp(verb, "ssh") ? CT_TEXT(DuplicateSsh) : CT_TEXT(CommandAfterSsh));
    }

    const bool sound = !strcmp(verb, "sound");
    const bool setting = !strcmp(verb, "set");
    if (sound || setting || !strcmp(verb, "language")) {
      if (sound && strcmp(arg, "on") && strcmp(arg, "off")) {
        plan.clear();
        return failAt(Status::Invalid, norm, lineNo, CT_TEXT(UseSoundOnOff));
      }
      Options::Change change{};
      if (setting) {
        auto parsed = Options::parse(arg, Origin::Script, change);
        if (!parsed.ok()) {
          plan.clear();
          return failAt(parsed.status, norm, lineNo, parsed.message);
        }
      } else if (!sound && !I18n::parse(arg, plan.lang)) {
        plan.clear();
        return failAt(Status::Invalid, norm, lineNo, CT_TEXT(UnsupportedLanguage));
      }
      if (plan.stepCount >= MaxSteps) {
        plan.clear();
        return failAt(Status::Invalid, norm, lineNo, CT_TEXT(TooManyCommands));
      }
      Step &st = plan.steps[plan.stepCount++];
      snprintf(st.name, sizeof st.name, "%s", verb);
      snprintf(st.arg, sizeof st.arg, "%s", arg);
      if (sound || (setting && change.key == Options::Key::Sound)) {
        plan.hasSound = true;
        plan.soundOn = sound ? !strcmp(arg, "on") : change.value != 0;
      } else if (!setting) plan.hasLanguage = true;
      else if (change.key == Options::Key::Language) {
        plan.hasLanguage = true;
        plan.lang = I18n::Language(change.value);
      }
      else if (change.key == Options::Key::Idle) plan.idle = change.value;
      else if (change.key == Options::Key::Standby) plan.standby = change.value;
    } else if (!strcmp(verb, "ssh")) {
      if (plan.isCtrc) {
        plan.clear();
        return failAt(Status::Denied, norm, lineNo, CT_TEXT(SshNotAllowedInCtrc));
      }
      if (!*arg || strchr(arg, ' ') || strchr(arg, '\t') || strchr(arg, '@') ||
          strchr(arg, ':') || arg[0] == '-' || !Profiles::validAlias(arg)) {
        plan.clear();
        return failAt(Status::Invalid, norm, lineNo, CT_TEXT(UseSavedAliasOnly));
      }
      sshLine = lineNo;
      snprintf(sshAlias, sizeof sshAlias, "%s", arg);
    } else {
      plan.clear();
      return failAt(Status::Invalid, norm, lineNo, CT_TEXT(CommandNotAllowed));
    }
    p = next;
  }

  if (!plan.stepCount && !sshLine) {
    plan.clear();
    snprintf(sDetail, sizeof sDetail, CT_TEXT(EmptyScript), norm);
    return {Status::Invalid, sDetail};
  }

  if (sshLine) {
    if (ctx.session) {
      plan.clear();
      return failAt(Status::Busy, norm, sshLine, CT_TEXT(EndSshFirstQ), CT_TEXT(EndSshFirstQ));
    }
    if (!isOnline) {
      plan.clear();
      return failAt(Status::Denied, norm, sshLine, CT_TEXT(OfflineConnectWiFiFirst),
                    CT_TEXT(OfflineConnectWiFiFirst));
    }
    int idx = Profiles::accountByAlias(sshAlias);
    static Profiles::Login rec;
    Profiles::wipe(&rec, sizeof rec);
    if (idx < 0 || !Profiles::ssh.read(idx, rec)) {
      plan.clear();
      return failAt(Status::Failed, norm, sshLine, CT_TEXT(AccountNotFound), CT_TEXT(AccountNotFound));
    }
    if(!rec.configured() || !*rec.finger){
      Profiles::wipe(&rec,sizeof rec);
      plan.clear();
      return failAt(Status::Denied,norm,sshLine,CT_TEXT(DraftFields),CT_TEXT(DraftFields));
    }
    if (rec.usesKey() && !Profiles::hasKey()) {
      Profiles::wipe(&rec, sizeof rec);
      plan.clear();
      return failAt(Status::Failed, norm, sshLine, CT_TEXT(DeviceKeyUnavailable),
                    CT_TEXT(DeviceKeyUnavailable));
    }
    if (freePsram < 256 * 1024) {
      Profiles::wipe(&rec, sizeof rec);
      plan.clear();
      return failAt(Status::Failed, norm, sshLine, CT_TEXT(NotEnoughSshMemory),
                    CT_TEXT(NotEnoughSshMemory));
    }
    plan.hasSsh = true;
    plan.target = rec;
    Profiles::wipe(&rec, sizeof rec);
  }

  plan.valid = true;
  return {Status::Ok};
}
} // namespace CT::Script
