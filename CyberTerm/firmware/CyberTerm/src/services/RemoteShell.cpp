#include "RemoteShell.h"
#include "RemoteShare.h"
#include "Storage.h"
#include "../../Version.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>

namespace CT::RemoteShell {

static bool hasRedirectSyntax(const char *line) {
  for (const char *p = line; *p; ++p) {
    if (*p == '>' || *p == '<' || *p == '|' || *p == ';' || *p == '&') return true;
  }
  return false;
}

static void splitVerbArgs(const char *line, char *verb, size_t verbCap,
                          const char *&argsOut) {
  verb[0] = 0;
  argsOut = "";
  while (*line == ' ' || *line == '\t') ++line;
  size_t vlen = 0;
  while (line[vlen] && line[vlen] != ' ' && line[vlen] != '\t') ++vlen;
  if (vlen >= verbCap) vlen = verbCap - 1;
  memcpy(verb, line, vlen);
  verb[vlen] = 0;
  const char *a = line + vlen;
  while (*a == ' ' || *a == '\t') ++a;
  argsOut = a;
}

static bool hasExtraToken(const char *args) {
  if (!args || !*args) return false;
  const char *p = args;
  while (*p && *p != ' ' && *p != '\t') ++p;
  while (*p == ' ' || *p == '\t') ++p;
  return *p != 0;
}

static void trimArg(const char *in, char *out, size_t cap) {
  if (!in || !out || !cap) return;
  size_t len = strlen(in);
  while (len && (in[len - 1] == ' ' || in[len - 1] == '\t')) --len;
  if (len >= cap) len = cap - 1;
  memcpy(out, in, len);
  out[len] = 0;
}

static void cmdHelp(RemoteTerm::SessionContext &ctx, bool shareOk) {
  const uint32_t g = ctx.generation;
  ctx.writeLine(g, "Available remote commands (read-only):");
  ctx.writeLine(g, "  help   info   uname   uptime   free   exit");
  if (shareOk) {
    ctx.writeLine(g, "Shared files (/ and ~ map to the authorized share root, separate from local ~):");
    ctx.writeLine(g, "  df   pwd   cd [path]   ls [path]   cat <file>");
  }
}

static void cmdInfo(RemoteTerm::SessionContext &ctx) {
  const uint32_t g = ctx.generation;
  char line[96];
  snprintf(line, sizeof line, "Firmware: %s (%s)", CT_SOFTWARE_VERSION, CT_BOARD_NAME);
  ctx.writeLine(g, line);
  uint32_t sec = uint32_t(millis() / 1000);
  snprintf(line, sizeof line, "Uptime: %uh %um %us",
           unsigned(sec / 3600), unsigned((sec % 3600) / 60), unsigned(sec % 60));
  ctx.writeLine(g, line);
  snprintf(line, sizeof line, "Heap free: %u B  PSRAM free: %u B",
           unsigned(ESP.getFreeHeap()), unsigned(ESP.getFreePsram()));
  ctx.writeLine(g, line);
}

static void cmdUname(RemoteTerm::SessionContext &ctx) {
  char line[64];
  snprintf(line, sizeof line, "CyberTerm %s %s", CT_SOFTWARE_VERSION, CT_BOARD_NAME);
  ctx.writeLine(ctx.generation, line);
}

static void cmdUptime(RemoteTerm::SessionContext &ctx) {
  uint32_t sec = uint32_t(millis() / 1000);
  char line[64];
  snprintf(line, sizeof line, "up %u days, %02u:%02u:%02u",
           unsigned(sec / 86400), unsigned((sec % 86400) / 3600),
           unsigned((sec % 3600) / 60), unsigned(sec % 60));
  ctx.writeLine(ctx.generation, line);
}

static void cmdFree(RemoteTerm::SessionContext &ctx) {
  const uint32_t g = ctx.generation;
  char line[96];
  size_t hFree = ESP.getFreeHeap();
  size_t hMin = ESP.getMinFreeHeap();
  size_t hMax = ESP.getMaxAllocHeap();
  size_t pTotal = ESP.getPsramSize();
  size_t pFree = ESP.getFreePsram();
  size_t pUsed = pTotal >= pFree ? pTotal - pFree : 0;
  snprintf(line, sizeof line, "RAM   free:%u  min:%u  maxblk:%u",
           unsigned(hFree), unsigned(hMin), unsigned(hMax));
  ctx.writeLine(g, line);
  snprintf(line, sizeof line, "PSRAM total:%u  used:%u  free:%u",
           unsigned(pTotal), unsigned(pUsed), unsigned(pFree));
  ctx.writeLine(g, line);
}

static void cmdDf(RemoteTerm::SessionContext &ctx) {
  Storage::SpaceInfo sp{};
  if (Storage::statFs(sp) != Storage::Error::Ok) {
    ctx.writeLine(ctx.generation, "Error: share volume unavailable");
    return;
  }
  char line[96];
  snprintf(line, sizeof line, "share  total:%llu KiB  used:%llu KiB  free:%llu KiB",
           (unsigned long long)(sp.total / 1024),
           (unsigned long long)(sp.used / 1024),
           (unsigned long long)(sp.free / 1024));
  ctx.writeLine(ctx.generation, line);
}

static void cmdCd(RemoteTerm::SessionContext &ctx, const char *args) {
  if (!*args) {
    strcpy(ctx.cwd, "/");
    return;
  }
  if (hasExtraToken(args)) {
    ctx.writeLine(ctx.generation, "Usage: cd [path]");
    return;
  }
  char target[Storage::MaxPath];
  trimArg(args, target, sizeof target);
  char virt[Storage::MaxPath]{};
  char sdRel[Storage::MaxPath]{};
  bool isDir = false;
  auto err = RemoteShare::resolve(ctx.cwd, target, virt, sizeof virt, sdRel, sizeof sdRel, isDir);
  if (err != Storage::Error::Ok) {
    ctx.writeLine(ctx.generation, "Error: path not found or denied");
    return;
  }
  if (!isDir) {
    ctx.writeLine(ctx.generation, "Error: not a directory");
    return;
  }
  strlcpy(ctx.cwd, virt, sizeof ctx.cwd);
}

static void cmdLs(RemoteTerm::SessionContext &ctx, const char *args) {
  if (hasExtraToken(args)) {
    ctx.writeLine(ctx.generation, "Usage: ls [path]");
    return;
  }
  char target[Storage::MaxPath]{};
  if (*args) {
    trimArg(args, target, sizeof target);
    if (target[0] == '-') {
      ctx.writeLine(ctx.generation, "Error: options not supported in remote ls");
      return;
    }
  } else {
    strlcpy(target, ctx.cwd, sizeof target);
  }
  char virt[Storage::MaxPath]{};
  char sdRel[Storage::MaxPath]{};
  bool isDir = false;
  auto err = RemoteShare::resolve(ctx.cwd, target, virt, sizeof virt, sdRel, sizeof sdRel, isDir);
  if (err != Storage::Error::Ok) {
    ctx.writeLine(ctx.generation, "Error: path not found or denied");
    return;
  }
  if (!isDir) {
    const char *base = strrchr(virt, '/');
    const char *name = base ? base + 1 : virt;
    ctx.writeSafeText(ctx.generation, name, strlen(name));
    ctx.writeRaw(ctx.generation, "\r\n", 2);
    return;
  }
  Storage::Entry entries[Storage::MaxEntries];
  size_t count = 0;
  bool trunc = false;
  err = RemoteShare::listDir(sdRel, entries, Storage::MaxEntries, count, trunc);
  if (err != Storage::Error::Ok) {
    ctx.writeLine(ctx.generation, "Error: cannot list directory");
    return;
  }
  for (size_t i = 0; i < count; ++i) {
    ctx.writeSafeText(ctx.generation, entries[i].name, strlen(entries[i].name));
    if (entries[i].isDir) ctx.writeRaw(ctx.generation, "/", 1);
    ctx.writeRaw(ctx.generation, "\r\n", 2);
  }
  if (trunc) ctx.writeLine(ctx.generation, "(truncated)");
}

static void cmdCat(RemoteTerm::SessionContext &ctx, const char *args) {
  if (!*args || hasExtraToken(args)) {
    ctx.writeLine(ctx.generation, "Usage: cat <file>");
    return;
  }
  char target[Storage::MaxPath];
  trimArg(args, target, sizeof target);
  if (target[0] == '-') {
    ctx.writeLine(ctx.generation, "Error: options not supported in remote cat");
    return;
  }
  char virt[Storage::MaxPath]{};
  char sdRel[Storage::MaxPath]{};
  bool isDir = false;
  auto err = RemoteShare::resolve(ctx.cwd, target, virt, sizeof virt, sdRel, sizeof sdRel, isDir);
  if (err != Storage::Error::Ok) {
    ctx.writeLine(ctx.generation, "Error: file not found or denied");
    return;
  }
  if (isDir) {
    ctx.writeLine(ctx.generation, "Error: is a directory");
    return;
  }
  const auto &st = RemoteShare::state();
  if (!ctx.beginFileRead(sdRel, st.mountGen, st.cardSerial)) {
    ctx.writeLine(ctx.generation, "Error: cannot read file (max 64 KiB text)");
    return;
  }
  // Pump first chunk immediately; subsequent chunks pump on transport ticks.
  ctx.pumpFileRead(uint32_t(millis()));
}

void execute(RemoteTerm::SessionContext &ctx, const char *line, void * /*user*/) {
  if (!ctx.active || !line) return;
  while (*line == ' ' || *line == '\t') ++line;
  if (!*line) return;

  if (hasRedirectSyntax(line)) {
    ctx.writeLine(ctx.generation, "Denied: redirection and shell operators not allowed");
    return;
  }

  char verb[20]{};
  const char *args = "";
  splitVerbArgs(line, verb, sizeof verb, args);
  if (!*verb) return;

  // Refresh share availability (auto-clears if card swapped/removed).
  const bool shareOk = ctx.shareEnabled && RemoteShare::isAvailable();
  if (ctx.shareEnabled && !shareOk) {
    ctx.invalidateShare();
  }

  // Validate against Engine's authoritative Origin::Remote resolution first.
  const CommandSpec *spec = nullptr;
  Request req{verb, args, Origin::Remote};
  Result resolved = commands.resolve(req, spec);
  if (!resolved.ok() || !spec || !isRemoteCommandAllowed(spec->name, shareOk)) {
    if (isRemoteCommandAllowed(verb, true) && !shareOk) {
      ctx.writeLine(ctx.generation, "Unavailable: file sharing is disabled or SD unavailable");
    } else {
      ctx.writeLine(ctx.generation, "Denied: command not allowed");
    }
    return;
  }

  if (!strcmp(spec->name, "exit")) {
    if (*args) { ctx.writeLine(ctx.generation, "Usage: exit"); return; }
    ctx.closeRequested = true;
    return;
  }
  if (!strcmp(spec->name, "help")) {
    if (*args) { ctx.writeLine(ctx.generation, "Usage: help"); return; }
    cmdHelp(ctx, shareOk);
    return;
  }
  if (!strcmp(spec->name, "info")) {
    if (*args) { ctx.writeLine(ctx.generation, "Usage: info"); return; }
    cmdInfo(ctx);
    return;
  }
  if (!strcmp(spec->name, "uname")) {
    if (*args) { ctx.writeLine(ctx.generation, "Usage: uname"); return; }
    cmdUname(ctx);
    return;
  }
  if (!strcmp(spec->name, "uptime")) {
    if (*args) { ctx.writeLine(ctx.generation, "Usage: uptime"); return; }
    cmdUptime(ctx);
    return;
  }
  if (!strcmp(spec->name, "free")) {
    if (*args) { ctx.writeLine(ctx.generation, "Usage: free"); return; }
    cmdFree(ctx);
    return;
  }
  if (!strcmp(spec->name, "df")) {
    if (*args) { ctx.writeLine(ctx.generation, "Usage: df"); return; }
    cmdDf(ctx);
    return;
  }
  if (!strcmp(spec->name, "pwd")) {
    if (*args) { ctx.writeLine(ctx.generation, "Usage: pwd"); return; }
    ctx.writeLine(ctx.generation, ctx.cwd);
    return;
  }
  if (!strcmp(spec->name, "cd")) {
    cmdCd(ctx, args);
    return;
  }
  if (!strcmp(spec->name, "ls")) {
    cmdLs(ctx, args);
    return;
  }
  if (!strcmp(spec->name, "cat")) {
    cmdCat(ctx, args);
    return;
  }
  ctx.writeLine(ctx.generation, "Denied: command not allowed");
}

} // namespace CT::RemoteShell
