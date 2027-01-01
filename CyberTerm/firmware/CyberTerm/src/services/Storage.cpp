#include "I18n.h"
#include "Storage.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO_ARCH_ESP32
#include <esp_random.h>
#include <esp_timer.h>
#include <dirent.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>
#include <sys/stat.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>
#include <driver/sdmmc_host.h>
#endif

namespace CT::Storage {

// Never synthesize a missing Home while creating a descendant.
static Error checkHome(const char *path,bool directory=false){
  if(!strcasecmp(path,"cyberterm"))return directory?Error::Ok:Error::InvalidPath;
  if(strncasecmp(path,"cyberterm/",10))return Error::Ok;
  bool dir=false;size_t size=0;
  auto status=statPath("cyberterm",dir,size);
  return status!=Error::Ok?status:dir?Error::Ok:Error::NotDir;
}

bool isProtectedPath(const char *relPath) {
  if (!relPath || !*relPath) return false;
  while (*relPath == '/') ++relPath;
  size_t len = strlen(relPath);
  if (!len) return false;
  if (!strcasecmp(relPath, "cyberterm/.history") ||
      !strcasecmp(relPath, "cyberterm/.history.tmp") ||
      !strcasecmp(relPath, "cyberterm/.history.old") ||
      !strcasecmp(relPath, "cyberterm/.usb_exchange.img") ||
      !strcasecmp(relPath, "cyberterm/.usb_exchange.tmp")) return true;
  if (!strcasecmp(relPath, "cyberterm/backups") ||
      !strncasecmp(relPath, "cyberterm/backups/", 18)) return true;
  if (len >= 6 && !strcasecmp(relPath + len - 6, ".ctbak")) return true;
  // Internal transaction temp/old files (.ct.<hex>.<ext>)
  const char *p = relPath;
  while (*p) {
    if (!strncasecmp(p, ".ct.", 4)) return true;
    const char *sl = strchr(p, '/');
    if (!sl) break;
    p = sl + 1;
  }
  return false;
}

const char *errorMessage(Error e) {
  switch (e) {
    case Error::Ok: return "";
    case Error::NoCard: return CT_TEXT(NoSdCardDetected);
    case Error::MissingHome: return CT_TEXT(CreateCybertermOnSdCard);
    case Error::InvalidPath: return CT_TEXT(InvalidSdPath);
    case Error::NotFound: return CT_TEXT(FileOrFolderNotFound);
    case Error::NotFile: return CT_TEXT(NotAReadableFile);
    case Error::NotDir: return CT_TEXT(NotADirectory);
    case Error::AlreadyExists: return CT_TEXT(AlreadyExists);
    case Error::NotEmpty: return CT_TEXT(DirectoryNotEmpty);
    case Error::TooLarge: return CT_TEXT(FileTooLarge);
    case Error::IoError: return CT_TEXT(SdCardIOError);
  }
  return CT_TEXT(SdCardError);
}

bool normalizePath(const char *input, char *out, size_t outLen) {
  if (!out || outLen < 2) return false;
  out[0] = 0;
  if (!input) return false;
  const char *p = input;
  bool tilde = false;
  if (p[0] == '~') {
    if (p[1] == 0) {
      if (strlen("cyberterm") >= outLen) return false;
      strcpy(out, "cyberterm");
      return true;
    }
    if (p[1] == '/') {
      tilde = true;
      p += 2;
    } else {
      return false;
    }
  } else if (*p == '/') {
    ++p; // absolute from SD card root /
  }
  if (*p == '\\') return false;

  size_t rawLen = strlen(p);
  while (rawLen && p[rawLen - 1] == '/') --rawLen;

  size_t pos = 0;
  if (tilde) {
    const char *home = "cyberterm";
    size_t hlen = strlen(home);
    if (hlen >= outLen) return false;
    memcpy(out, home, hlen);
    pos = hlen;
    out[pos] = 0;
  }
  if (!rawLen) return true;

  size_t i = 0;
  while (i < rawLen) {
    size_t segStart = i;
    while (i < rawLen && p[i] != '/') {
      unsigned char ch = (unsigned char)p[i];
      if (ch < 0x20 || ch == 0x7f || ch == '\\') return false;
      ++i;
    }
    size_t segLen = i - segStart;
    if (segLen == 0) return false; // reject double slashes
    if ((segLen == 1 && p[segStart] == '.') ||
        (segLen == 2 && p[segStart] == '.' && p[segStart + 1] == '.')) {
      return false;
    }
    if (pos) {
      if (pos + 1 >= outLen) return false;
      out[pos++] = '/';
    }
    if (pos + segLen >= outLen) return false;
    memcpy(out + pos, p + segStart, segLen);
    pos += segLen;
    if (i < rawLen && p[i] == '/') ++i;
  }
  out[pos] = 0;
  return true;
}

bool joinPath(const char *dir, const char *name, char *out, size_t outLen) {
  if (!name || !*name || strchr(name, '/') || strchr(name, '\\')) return false;
  if (!dir || !*dir) return normalizePath(name, out, outLen);
  char tmp[MaxPath + MaxName + 2];
  int n = snprintf(tmp, sizeof tmp, "%s/%s", dir, name);
  if (n <= 0 || size_t(n) >= sizeof tmp) return false;
  return normalizePath(tmp, out, outLen);
}

bool parentPath(const char *relPath, char *out, size_t outLen) {
  if (!out || !outLen) return false;
  out[0] = 0;
  if (!relPath || !*relPath) return false;
  const char *slash = strrchr(relPath, '/');
  if (!slash) return true; // parent is root ""
  size_t len = size_t(slash - relPath);
  if (len >= outLen) return false;
  memcpy(out, relPath, len);
  out[len] = 0;
  return true;
}

static int ciCompare(const char *a, const char *b) {
  while (*a && *b) {
    int ca = tolower((unsigned char)*a++);
    int cb = tolower((unsigned char)*b++);
    if (ca != cb) return ca - cb;
  }
  return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static void sortEntries(Entry *entries, size_t count) {
  for (size_t i = 1; i < count; ++i) {
    Entry key = entries[i];
    size_t j = i;
    while (j > 0) {
      const Entry &prev = entries[j - 1];
      bool after = (key.isDir != prev.isDir)
                       ? key.isDir
                       : (ciCompare(key.name, prev.name) < 0);
      if (!after) break;
      entries[j] = entries[j - 1];
      --j;
    }
    entries[j] = key;
  }
}

Error resolveReadPath(const char *input, char *out, size_t outLen) {
  if (!input || !*input || !out || outLen < 2) return Error::InvalidPath;
  char norm[MaxPath]{};
  if (!normalizePath(input, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if (input[0] == '/' || input[0] == '~') {
    if (strlen(norm) >= outLen) return Error::InvalidPath;
    strcpy(out, norm);
    return Error::Ok;
  }
  // Bare relative path: check /cyberterm/<path> first for personal-home ergonomics,
  // then fall back to /<path> at SD card root.
  char inHome[MaxPath]{};
  int n = snprintf(inHome, sizeof inHome, "cyberterm/%s", norm);
  if (n > 0 && size_t(n) < sizeof inHome) {
    bool isDir = false;
    size_t sz = 0;
    Error st = statPath(inHome, isDir, sz);
    if (st == Error::Ok) {
      if (strlen(inHome) >= outLen) return Error::InvalidPath;
      strcpy(out, inHome);
      return Error::Ok;
    }
    if (st != Error::NotFound) return st;
  }
  if (strlen(norm) >= outLen) return Error::InvalidPath;
  strcpy(out, norm);
  return Error::Ok;
}

#ifdef ARDUINO_ARCH_ESP32
static constexpr const char *MountPoint = "/sd";

static constexpr int PinClk = 38;
static constexpr int PinCmd = 21;
static constexpr int PinD0 = 39;
static sdmmc_card_t *sCard = nullptr;
// cp, ed and SCP share a single foreground writer. On a card error the
// stream still owns a FILE in the VFS until closeWrite returns it.
static bool writerOpen=false,detachPending=false;

static bool buildFullPath(const char *relPath, char *full, size_t fullLen) {
  char norm[MaxPath];
  if (!normalizePath(relPath, norm, sizeof norm)) return false;
  int n = norm[0] ? snprintf(full, fullLen, "%s/%s", MountPoint, norm)
                  : snprintf(full, fullLen, "%s", MountPoint);
  return n > 0 && size_t(n) < fullLen;
}

bool isMounted() { return sCard != nullptr; }
uint32_t cardSerial(){return !sCard?0:sCard->cid.serial?sCard->cid.serial:1;}

void unmount() {
  if(writerOpen){detachPending=true;return;}
  if (sCard) {
    ++generation;
    esp_vfs_fat_sdcard_unmount(MountPoint, sCard);
    sCard = nullptr;
  }
}

static Error mountCard(bool preview) {
  if(detachPending)return Error::NoCard;
  if (sCard) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      // Invalidate selections before a later request mounts another card.
      return Error::NoCard;
    }
  }
  if (!sCard) {
    esp_vfs_fat_sdmmc_mount_config_t mountCfg = {};
    mountCfg.format_if_mount_failed = false;
    mountCfg.max_files = 4;
    mountCfg.allocation_unit_size = 16 * 1024;

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    sdmmc_slot_config_t slotCfg = SDMMC_SLOT_CONFIG_DEFAULT();
    slotCfg.width = 1;
    slotCfg.clk = (gpio_num_t)PinClk;
    slotCfg.cmd = (gpio_num_t)PinCmd;
    slotCfg.d0 = (gpio_num_t)PinD0;

    esp_err_t err = esp_vfs_fat_sdmmc_mount(MountPoint, &host, &slotCfg, &mountCfg, &sCard);
    if (err != ESP_OK || !sCard) {
      sCard = nullptr;
      return Error::NoCard;
    }
  }
  (void)preview;
  return Error::Ok;
}

Error ensureMounted(){return mountCard(false);}

Error statFs(SpaceInfo &out) {
  out = SpaceInfo{};
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  uint64_t total = 0, freeBytes = 0;
  if (esp_vfs_fat_info(MountPoint, &total, &freeBytes) != ESP_OK) {
    if (sdmmc_get_status(sCard) != ESP_OK) { unmount(); return Error::NoCard; }
    return Error::IoError;
  }
  out.total = total;
  out.free = freeBytes;
  out.used = total >= freeBytes ? (total - freeBytes) : 0;
  return Error::Ok;
}

// Verify every path component matches exact on-disk casing on FAT32.
static Error verifyExactCase(const char *normPath) {
  if (!normPath || !*normPath) return Error::Ok;
  char parent[MaxPath + 32];
  int plen = snprintf(parent, sizeof parent, "%s", MountPoint);
  if (plen <= 0 || size_t(plen) >= sizeof parent) return Error::InvalidPath;
  const char *p = normPath;
  while (*p) {
    const char *slash = strchr(p, '/');
    size_t segLen = slash ? size_t(slash - p) : strlen(p);
    if (!segLen || segLen >= MaxName) return Error::InvalidPath;
    char seg[MaxName];
    memcpy(seg, p, segLen);
    seg[segLen] = 0;
    DIR *dir = opendir(parent);
    if (!dir) {
      if (sdmmc_get_status(sCard) != ESP_OK) {
        unmount();
        return Error::NoCard;
      }
      return Error::NotFound;
    }
    bool found = false;
    while (struct dirent *de = readdir(dir)) {
      if (!strcmp(de->d_name, seg)) {
        found = true;
        break;
      }
    }
    closedir(dir);
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    if (!found) return Error::NotFound;
    if (size_t(plen) + 1 + segLen >= sizeof parent) return Error::InvalidPath;
    parent[plen++] = '/';
    memcpy(parent + plen, seg, segLen);
    plen += int(segLen);
    parent[plen] = 0;
    if (!slash) break;
    p = slash + 1;
  }
  return Error::Ok;
}

Error listDir(const char *relDir, Entry *entries, size_t maxEntries,
              size_t &outCount, bool &truncated, bool preview, bool includeHidden) {
  outCount = 0;
  truncated = false;
  static char full[MaxPath + 32];
  static char child[MaxPath + MaxName + 34];
  static char normDir[MaxPath];
  if (!normalizePath(relDir ? relDir : "", normDir, sizeof normDir)) return Error::InvalidPath;
  if (!buildFullPath(normDir, full, sizeof full)) return Error::InvalidPath;
  Error m = mountCard(preview);
  if (m != Error::Ok) return m;
  if (normDir[0]) {
    Error exact = verifyExactCase(normDir);
    if (exact != Error::Ok) return exact;
  }

  DIR *dir = opendir(full);
  if (!dir) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    struct stat st {};
    if (stat(full, &st) == 0 && !S_ISDIR(st.st_mode)) return Error::NotDir;
    return Error::NotFound;
  }

  struct dirent *ent = nullptr;
  const int64_t start=esp_timer_get_time();
  while ((ent = readdir(dir)) != nullptr) {
    if(preview && esp_timer_get_time()-start>50000){truncated=true;break;}
    if (!ent->d_name[0] || !strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..")) continue;
    if (ent->d_name[0] == '.') {
      if (!includeHidden) continue;
      char childRel[MaxPath];
      if (!joinPath(normDir, ent->d_name, childRel, sizeof childRel) || isProtectedPath(childRel)) continue;
    }
    if (outCount >= maxEntries) {
      truncated = true;
      break;
    }
    if(strlen(ent->d_name)>=MaxName){truncated=true;continue;}
    int n = snprintf(child, sizeof child, "%s/%s", full, ent->d_name);
    if (n <= 0 || size_t(n) >= sizeof child) continue;
    struct stat st {};
    if (stat(child, &st) != 0) {
      if(preview){closedir(dir);outCount=0;return Error::IoError;}
      continue;
    }
    if (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode)) continue;
    Entry &e = entries[outCount++];
    snprintf(e.name, sizeof e.name, "%s", ent->d_name);
    e.isDir = S_ISDIR(st.st_mode);
    e.size = e.isDir ? 0u : uint32_t(st.st_size > 0 ? st.st_size : 0);
  }
  closedir(dir);
  if (sdmmc_get_status(sCard) != ESP_OK) {
    unmount();
    outCount = 0;
    return Error::IoError;
  }
  sortEntries(entries, outCount);
  return Error::Ok;
}

Error statPath(const char *relPath, bool &isDir, size_t &fileSize,uint64_t *stamp) {
  isDir = false;
  fileSize = 0;
  char norm[MaxPath];
  if (!normalizePath(relPath ? relPath : "", norm, sizeof norm)) return Error::InvalidPath;
  char full[MaxPath + 32];
  if (!buildFullPath(norm, full, sizeof full)) return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (norm[0]) {
    Error exact = verifyExactCase(norm);
    if (exact != Error::Ok) return exact;
  }
  struct stat st {};
  if (stat(full, &st) != 0) {
    const int cause=errno;
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return cause==ENOENT?Error::NotFound:Error::IoError;
  }
  isDir = S_ISDIR(st.st_mode);
  if(stamp)*stamp=(uint64_t(uint32_t(st.st_mtime))<<32)|uint32_t(st.st_ino);
  if(!isDir && (st.st_size<0 || uint64_t(st.st_size)>SIZE_MAX))return Error::TooLarge;
  fileSize = isDir ? 0u : size_t(st.st_size > 0 ? st.st_size : 0);
  return Error::Ok;
}

Error readChunk(const char *relPath, size_t offset, char *buf, size_t maxLen,
                size_t &outRead, size_t &fileSize) {
  outRead = 0;
  fileSize = 0;
  if (!relPath || !*relPath || !buf || !maxLen) return Error::InvalidPath;
  char norm[MaxPath];
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  char full[MaxPath + 32];
  if (!buildFullPath(norm, full, sizeof full)) return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  Error exact = verifyExactCase(norm);
  if (exact != Error::Ok) return exact;

  struct stat st {};
  if (stat(full, &st) != 0) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::NotFound;
  }
  if (!S_ISREG(st.st_mode)) return Error::NotFile;
  fileSize = st.st_size > 0 ? size_t(st.st_size) : 0;
  if (offset >= fileSize) return Error::Ok;

  FILE *f = fopen(full, "rb");
  if (!f) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::IoError;
  }
  if (fseek(f, long(offset), SEEK_SET) != 0) {
    fclose(f);
    unmount();
    return Error::IoError;
  }
  outRead = fread(buf, 1, maxLen, f);
  bool hadErr = ferror(f) != 0;
  fclose(f);
  if (hadErr || sdmmc_get_status(sCard) != ESP_OK) {
    unmount();
    outRead = 0;
    return Error::IoError;
  }
  return Error::Ok;
}

Error readAll(const char *relPath, char *buf, size_t maxLen, size_t &outRead) {
  outRead = 0;
  if (!buf || maxLen < 2) return Error::InvalidPath;
  buf[0] = 0;
  bool isDir = false;
  size_t fileSize = 0;
  Error st = statPath(relPath, isDir, fileSize);
  if (st != Error::Ok) return st;
  if (isDir) return Error::NotFile;
  if (fileSize >= maxLen) return Error::TooLarge;
  size_t got = 0;
  Error rd = readChunk(relPath, 0, buf, fileSize, got, fileSize);
  if (rd != Error::Ok) return rd;
  buf[got] = 0;
  outRead = got;
  return Error::Ok;
}

static Error ensureParentDirs(const char *normPath) {
  static char cur[MaxPath + 32];
  cur[0] = 0;
  int baseLen = snprintf(cur, sizeof cur, "%s", MountPoint);
  if (baseLen <= 0) return Error::InvalidPath;
  const char *p = normPath;
  while (*p) {
    const char *slash = strchr(p, '/');
    if (!slash) break;
    size_t segLen = size_t(slash - p);
    if (size_t(baseLen) + 1 + segLen >= sizeof cur) return Error::InvalidPath;
    cur[baseLen++] = '/';
    memcpy(cur + baseLen, p, segLen);
    baseLen += int(segLen);
    cur[baseLen] = 0;
    struct stat st {};
    if (stat(cur, &st) == 0) {
      if (!S_ISDIR(st.st_mode)) return Error::NotDir;
    } else if (mkdir(cur, 0755) != 0 && errno != EEXIST) {
      if (sdmmc_get_status(sCard) != ESP_OK) {
        unmount();
        return Error::NoCard;
      }
      return Error::IoError;
    }
    p = slash + 1;
  }
  return Error::Ok;
}

Error makeDir(const char *relPath) {
  static char norm[MaxPath];
  norm[0] = 0;
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(auto e=checkHome(norm,true);e!=Error::Ok)return e;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  Error pe = ensureParentDirs(norm);
  if (pe != Error::Ok) return pe;
  static char full[MaxPath + 32];
  int n = snprintf(full, sizeof full, "%s/%s", MountPoint, norm);
  if (n <= 0 || size_t(n) >= sizeof full) return Error::InvalidPath;
  struct stat st {};
  if (stat(full, &st) == 0) {
    return S_ISDIR(st.st_mode) ? Error::AlreadyExists : Error::NotDir;
  }
  if (mkdir(full, 0755) != 0) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::IoError;
  }
  return Error::Ok;
}

Error makeDirP(const char *relPath, int &createdCount, bool &partial) {
  createdCount = 0;
  partial = false;
  static char norm[MaxPath];
  norm[0] = 0;
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(auto e=checkHome(norm,true);e!=Error::Ok)return e;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  // Preflight existing segments for file conflict before mutating anything.
  static char cur[MaxPath + 32];
  int baseLen = snprintf(cur, sizeof cur, "%s", MountPoint);
  if (baseLen <= 0) return Error::InvalidPath;
  const char *p = norm;
  int depth = 0;
  while (*p) {
    if (++depth > 16) return Error::InvalidPath;
    const char *sl = strchr(p, '/');
    size_t segLen = sl ? size_t(sl - p) : strlen(p);
    if (size_t(baseLen) + 1 + segLen >= sizeof cur) return Error::InvalidPath;
    cur[baseLen++] = '/';
    memcpy(cur + baseLen, p, segLen);
    baseLen += int(segLen);
    cur[baseLen] = 0;
    struct stat st {};
    if (stat(cur, &st) == 0 && !S_ISDIR(st.st_mode)) return Error::NotDir;
    if (!sl) break;
    p = sl + 1;
  }
  // Create missing segments and track endpoints for rollback on failure.
  int createdLen[16]{};
  baseLen = snprintf(cur, sizeof cur, "%s", MountPoint);
  p = norm;
  while (*p) {
    const char *sl = strchr(p, '/');
    size_t segLen = sl ? size_t(sl - p) : strlen(p);
    cur[baseLen++] = '/';
    memcpy(cur + baseLen, p, segLen);
    baseLen += int(segLen);
    cur[baseLen] = 0;
    struct stat st {};
    if (stat(cur, &st) == 0) {
      if (!S_ISDIR(st.st_mode)) {
        for (int i = createdCount - 1; i >= 0; --i) {
          cur[createdLen[i]] = 0;
          if (rmdir(cur) != 0) partial = true;
        }
        return Error::NotDir;
      }
    } else if (mkdir(cur, 0755) == 0) {
      createdLen[createdCount++] = baseLen;
    } else {
      Error cause = (sdmmc_get_status(sCard) != ESP_OK) ? Error::NoCard : Error::IoError;
      if (cause == Error::NoCard) {
        unmount();
        partial = createdCount > 0;
        return cause;
      }
      for (int i = createdCount - 1; i >= 0; --i) {
        cur[createdLen[i]] = 0;
        if (rmdir(cur) != 0) partial = true;
      }
      return cause;
    }
    if (!sl) break;
    p = sl + 1;
  }
  return Error::Ok;
}

Error touchFile(const char *relPath) {
  static char norm[MaxPath];
  norm[0] = 0;
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(auto e=checkHome(norm);e!=Error::Ok)return e;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  Error pe = ensureParentDirs(norm);
  if (pe != Error::Ok) return pe;
  static char full[MaxPath + 32];
  int n = snprintf(full, sizeof full, "%s/%s", MountPoint, norm);
  if (n <= 0 || size_t(n) >= sizeof full) return Error::InvalidPath;
  struct stat st {};
  if (stat(full, &st) == 0) {
    Error exact = verifyExactCase(norm);
    if (exact == Error::NotFound) return Error::AlreadyExists;
    if (exact != Error::Ok) return exact;
    if (S_ISDIR(st.st_mode)) return Error::NotFile;
    time_t now = time(nullptr);
    if (now >= 1700000000) {
      struct utimbuf tb{now, now};
      utime(full, &tb);
    }
    return Error::Ok;
  }
  FILE *f = fopen(full, "ab");
  if (!f) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::IoError;
  }
  int closed=fclose(f);
  if (closed!=0 || sdmmc_get_status(sCard) != ESP_OK) {
    unmount();
    return Error::IoError;
  }
  return Error::Ok;
}

Error readBytes(const char *relPath, uint8_t *buf, size_t maxLen, size_t &outRead) {
  outRead = 0;
  if (!buf || !maxLen) return Error::InvalidPath;
  bool isDir = false;
  size_t fileSize = 0;
  Error st = statPath(relPath, isDir, fileSize);
  if (st != Error::Ok) return st;
  if (isDir) return Error::NotFile;
  if (fileSize > maxLen) return Error::TooLarge;
  if (!fileSize) return Error::Ok;
  size_t got = 0;
  size_t expected=fileSize;
  Error rd = readChunk(relPath, 0, reinterpret_cast<char *>(buf), expected, got, fileSize);
  if(rd==Error::Ok && (got!=expected || fileSize!=expected))return Error::IoError;
  if (rd != Error::Ok) return rd;
  outRead = got;
  return Error::Ok;
}

Error writeAll(const char *relPath, const uint8_t *data, size_t len) {
  static char norm[MaxPath];
  norm[0] = 0;
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(auto e=checkHome(norm);e!=Error::Ok)return e;
  if (len && !data) return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  Error pe = ensureParentDirs(norm);
  if (pe != Error::Ok) return pe;
  static char full[MaxPath + 32];
  int n = snprintf(full, sizeof full, "%s/%s", MountPoint, norm);
  if (n <= 0 || size_t(n) >= sizeof full) return Error::InvalidPath;
  struct stat st {};
  if (stat(full, &st) == 0) return Error::AlreadyExists;
  FILE *f = fopen(full, "wbx");
  if (!f) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::IoError;
  }
  size_t written = len ? fwrite(data, 1, len, f) : 0;
  int flushed = fflush(f);
  fclose(f);
  if (written != len || flushed != 0 || sdmmc_get_status(sCard) != ESP_OK) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::IoError;
  }
  return Error::Ok;
}

Error openRead(const char *relPath, ReadStream &out) {
  out = ReadStream{};
  if (!relPath || !*relPath) return Error::InvalidPath;
  if (!normalizePath(relPath, out.path, sizeof out.path) || !out.path[0]) return Error::InvalidPath;
  char full[MaxPath + 32];
  if (!buildFullPath(out.path, full, sizeof full)) return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  Error exact = verifyExactCase(out.path);
  if (exact != Error::Ok) return exact;
  struct stat st {};
  if (stat(full, &st) != 0) {
    if (sdmmc_get_status(sCard) != ESP_OK) { unmount(); return Error::NoCard; }
    return Error::NotFound;
  }
  if (!S_ISREG(st.st_mode)) return Error::NotFile;
  FILE *f = fopen(full, "rb");
  if (!f) {
    if (sdmmc_get_status(sCard) != ESP_OK) { unmount(); return Error::NoCard; }
    return Error::IoError;
  }
  out.impl = f;
  out.expectedGen = generation;
  out.fileSize = st.st_size > 0 ? size_t(st.st_size) : 0;
  out.offset = 0;
  return Error::Ok;
}

Error readStreamChunk(ReadStream &s, uint8_t *buf, size_t maxLen, size_t &outRead) {
  outRead = 0;
  if (!s.impl || !buf || !maxLen) return Error::IoError;
  if (s.expectedGen != generation || !isMounted()) return Error::NoCard;
  FILE *f = static_cast<FILE *>(s.impl);
  size_t r = fread(buf, 1, maxLen, f);
  bool hadErr = ferror(f) != 0;
  if (hadErr || (!r && s.offset < s.fileSize)) {
    if (!sCard || sdmmc_get_status(sCard) != ESP_OK) { unmount(); return Error::NoCard; }
    return Error::IoError;
  }
  s.offset += r;
  outRead = r;
  return Error::Ok;
}

void closeRead(ReadStream &s) {
  if (!s.impl) return;
  fclose(static_cast<FILE *>(s.impl));
  s.impl = nullptr;
}

Error openWrite(const char *relPath, WriteStream &out) {
  if(writerOpen)return Error::IoError;
  out = WriteStream{};
  if (!normalizePath(relPath, out.path, sizeof out.path) || !out.path[0]) return Error::InvalidPath;
  if(auto e=checkHome(out.path);e!=Error::Ok)return e;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  Error pe = ensureParentDirs(out.path);
  if (pe != Error::Ok) return pe;
  static char full[MaxPath + 32];
  int n = snprintf(full, sizeof full, "%s/%s", MountPoint, out.path);
  if (n <= 0 || size_t(n) >= sizeof full) return Error::InvalidPath;
  struct stat st {};
  if (stat(full, &st) == 0) return Error::AlreadyExists;
  FILE *f = fopen(full, "wbx");
  if (!f) {
    if (sdmmc_get_status(sCard) != ESP_OK) { unmount(); return Error::NoCard; }
    return Error::IoError;
  }
  out.impl = f;
  writerOpen=true;
  out.expectedGen = generation;
  return Error::Ok;
}

Error writeChunk(WriteStream &s, const uint8_t *data, size_t len) {
  if (!s.impl) return Error::IoError;
  if (s.expectedGen != generation || !isMounted()) return Error::NoCard;
  if (!len) return Error::Ok;
  if (!data) return Error::InvalidPath;
  FILE *f = static_cast<FILE *>(s.impl);
  size_t w = fwrite(data, 1, len, f);
  if (w != len || sdmmc_get_status(sCard) != ESP_OK) {
    if (sdmmc_get_status(sCard) != ESP_OK) { unmount(); return Error::NoCard; }
    return Error::IoError;
  }
  return Error::Ok;
}

Error closeWrite(WriteStream &s, bool commit) {
  if (!s.impl) return Error::Ok;
  FILE *f = static_cast<FILE *>(s.impl);
  s.impl = nullptr;
  int fl = commit ? fflush(f) : 0;
  int cl = fclose(f);
  writerOpen=false;
  if(detachPending || !sCard || sdmmc_get_status(sCard)!=ESP_OK){
    detachPending=false;
    unmount();
    return Error::NoCard;
  }
  if (!commit) {
    return removePath(s.path, s.expectedGen);
  }
  if (fl != 0 || cl != 0 || s.expectedGen != generation)return Error::IoError;
  return Error::Ok;
}

Error removePath(const char *relPath,uint32_t expected,bool checkOnly) {
  static char norm[MaxPath];
  norm[0] = 0;
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(!strcasecmp(norm,"cyberterm"))return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if(expected!=generation)return Error::NoCard;
  Error exact = verifyExactCase(norm);
  if (exact != Error::Ok) return exact;
  static char full[MaxPath + 32];
  int n = snprintf(full, sizeof full, "%s/%s", MountPoint, norm);
  if (n <= 0 || size_t(n) >= sizeof full) return Error::InvalidPath;
  struct stat st {};
  if (stat(full, &st) != 0) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::NotFound;
  }
  if (S_ISDIR(st.st_mode)) {
    // Check directory is empty before removing (never recursive delete).
    DIR *dir = opendir(full);
    if (!dir) return Error::IoError;
    bool hasChild = false;
    while (struct dirent *de = readdir(dir)) {
      if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
      hasChild = true;
      break;
    }
    closedir(dir);
    if (hasChild) return Error::NotEmpty;
    if(checkOnly)return Error::Ok;
    if (rmdir(full) != 0) {
      if (sdmmc_get_status(sCard) != ESP_OK) {
        unmount();
        return Error::NoCard;
      }
      return errno == ENOTEMPTY ? Error::NotEmpty : Error::IoError;
    }
    return Error::Ok;
  }
  if(checkOnly)return Error::NotDir;
  if (unlink(full) != 0) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::IoError;
  }
  return Error::Ok;
}

Error renamePath(const char *oldRelPath, const char *newRelPath) {
  static char oldNorm[MaxPath], newNorm[MaxPath];
  oldNorm[0] = newNorm[0] = 0;
  if (!normalizePath(oldRelPath, oldNorm, sizeof oldNorm) || !oldNorm[0]) return Error::InvalidPath;
  if (!normalizePath(newRelPath, newNorm, sizeof newNorm) || !newNorm[0]) return Error::InvalidPath;
  if(!strcasecmp(oldNorm,"cyberterm"))return Error::InvalidPath;
  if(auto e=checkHome(newNorm);e!=Error::Ok)return e;
  if (!strcmp(oldNorm, newNorm)) return Error::AlreadyExists;
  // Prevent moving a directory into its own subtree.
  size_t oldLen = strlen(oldNorm);
  if (!strncmp(newNorm, oldNorm, oldLen) && newNorm[oldLen] == '/') return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  Error exact = verifyExactCase(oldNorm);
  if (exact != Error::Ok) return exact;
  static char oldFull[MaxPath + 32], newFull[MaxPath + 32];
  int n1 = snprintf(oldFull, sizeof oldFull, "%s/%s", MountPoint, oldNorm);
  int n2 = snprintf(newFull, sizeof newFull, "%s/%s", MountPoint, newNorm);
  if (n1 <= 0 || size_t(n1) >= sizeof oldFull || n2 <= 0 || size_t(n2) >= sizeof newFull)
    return Error::InvalidPath;
  struct stat st {};
  if (stat(oldFull, &st) != 0) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::NotFound;
  }
  // Safe two-step rename for case-only rename on FAT32 (e.g. Test.txt -> test.txt).
  if (!strcasecmp(oldNorm, newNorm)) {
    char tmpRel[MaxPath]{}, tmpFull[MaxPath + 32]{};
    bool okTmp = false;
    static const char *const suffixes[] = { ".ct0", ".ct1", ".ct2", ".ct3" };
    for (const char *sfx : suffixes) {
      if (!tempName(oldNorm, sfx, tmpRel)) break;
      int nt = snprintf(tmpFull, sizeof tmpFull, "%s/%s", MountPoint, tmpRel);
      if (nt > 0 && size_t(nt) < sizeof tmpFull && stat(tmpFull, &st) != 0) {
        okTmp = true;
        break;
      }
    }
    if (!okTmp) return Error::IoError;
    if (rename(oldFull, tmpFull) != 0) {
      if (sdmmc_get_status(sCard) != ESP_OK) { unmount(); return Error::NoCard; }
      return Error::IoError;
    }
    if (rename(tmpFull, newFull) != 0) {
      rename(tmpFull, oldFull);
      if (sdmmc_get_status(sCard) != ESP_OK) { unmount(); return Error::NoCard; }
      return Error::IoError;
    }
    return Error::Ok;
  }
  if (stat(newFull, &st) == 0) return Error::AlreadyExists;
  Error pe = ensureParentDirs(newNorm);
  if (pe != Error::Ok) return pe;
  if (rename(oldFull, newFull) != 0) {
    if (sdmmc_get_status(sCard) != ESP_OK) {
      unmount();
      return Error::NoCard;
    }
    return Error::IoError;
  }
  return Error::Ok;
}

#else // Host simulation for desktop tests
static SimState sSim;
static uint32_t simMountedSerial;

SimState &sim() { return sSim; }
void simReset() { sSim = SimState{}; }
void simMkdir(const char *relDir) {
  char norm[MaxPath];
  if (!normalizePath(relDir, norm, sizeof norm) || !norm[0]) return;
  std::string cur;
  const char *p = norm;
  while (*p) {
    const char *slash = strchr(p, '/');
    if (!cur.empty()) cur += '/';
    cur.append(p, slash ? size_t(slash - p) : strlen(p));
    sSim.dirs.insert(cur);
    if (!slash) break;
    p = slash + 1;
  }
}
void simPut(const char *relPath, const char *content) {
  char norm[MaxPath];
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return;
  char parent[MaxPath];
  if (parentPath(norm, parent, sizeof parent) && parent[0]) simMkdir(parent);
  sSim.files[norm] = content ? content : "";
}

bool isMounted() { return sSim.mounted; }
uint32_t cardSerial(){return sSim.mounted?sSim.serial:0;}
void unmount() { if(sSim.mounted)++generation; sSim.mounted = false; }

static Error mountCard(bool preview) {
  if (!sSim.inserted) {
    unmount();
    return Error::NoCard;
  }
  if (sSim.ioError) {
    unmount();
    return Error::IoError;
  }
  if(sSim.mounted && simMountedSerial!=sSim.serial){unmount();return Error::NoCard;}
  if (!sSim.mounted) {
    simMountedSerial=sSim.serial;
    sSim.mounted = true;
  }
  (void)preview;
  return Error::Ok;
}

Error ensureMounted(){return mountCard(false);}

Error statFs(SpaceInfo &out) {
  out = SpaceInfo{};
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  out.total = sSim.totalBytes;
  if (sSim.freeBytes > 0) {
    out.free = sSim.freeBytes > out.total ? out.total : sSim.freeBytes;
    out.used = out.total - out.free;
  } else {
    uint64_t used = 0;
    for (const auto &kv : sSim.files) used += kv.second.size();
    out.used = used > out.total ? out.total : used;
    out.free = out.total - out.used;
  }
  return Error::Ok;
}

Error listDir(const char *relDir, Entry *entries, size_t maxEntries,
              size_t &outCount, bool &truncated, bool preview, bool includeHidden) {
  outCount = 0;
  truncated = false;
  char norm[MaxPath];
  if (!normalizePath(relDir ? relDir : "", norm, sizeof norm)) return Error::InvalidPath;
  Error m = mountCard(preview);
  if (m != Error::Ok) return m;
  std::string prefix(norm);
  if (!prefix.empty()) {
    if (sSim.files.count(prefix)) return Error::NotDir;
    if (!sSim.dirs.count(prefix)) return Error::NotFound;
    prefix += '/';
  }

  std::set<std::string> seenDirs;
  for (const auto &d : sSim.dirs) {
    if (d.size() <= prefix.size() || d.compare(0, prefix.size(), prefix) != 0) continue;
    std::string rest = d.substr(prefix.size());
    size_t sl = rest.find('/');
    std::string child = sl == std::string::npos ? rest : rest.substr(0, sl);
    if(child.size()>=MaxName){truncated=true;continue;}
    if (child.empty()) continue;
    if (child[0] == '.') {
      if (!includeHidden) continue;
      std::string fullRel = prefix + child;
      if (isProtectedPath(fullRel.c_str())) continue;
    }
    seenDirs.insert(child);
  }
  for (const auto &child : seenDirs) {
    if (outCount >= maxEntries) {
      truncated = true;
      break;
    }
    Entry &e = entries[outCount++];
    snprintf(e.name, sizeof e.name, "%s", child.c_str());
    e.isDir = true;
    e.size = 0;
  }
  for (const auto &kv : sSim.files) {
    const std::string &path = kv.first;
    if (path.size() <= prefix.size() || path.compare(0, prefix.size(), prefix) != 0) continue;
    std::string rest = path.substr(prefix.size());
    if (rest.find('/') != std::string::npos) continue;
    if(rest.size()>=MaxName){truncated=true;continue;}
    if (rest.empty()) continue;
    if (rest[0] == '.') {
      if (!includeHidden) continue;
      if (isProtectedPath(path.c_str())) continue;
    }
    if (outCount >= maxEntries) {
      truncated = true;
      break;
    }
    Entry &e = entries[outCount++];
    snprintf(e.name, sizeof e.name, "%s", rest.c_str());
    e.isDir = false;
    e.size = uint32_t(kv.second.size());
  }
  sortEntries(entries, outCount);
  return Error::Ok;
}

Error statPath(const char *relPath, bool &isDir, size_t &fileSize,uint64_t *stamp) {
  isDir = false;
  fileSize = 0;
  char norm[MaxPath];
  if (!normalizePath(relPath ? relPath : "", norm, sizeof norm)) return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (!norm[0] || sSim.dirs.count(norm)) {
    isDir = true;
    return Error::Ok;
  }
  auto it = sSim.files.find(norm);
  if (it == sSim.files.end()) return Error::NotFound;
  fileSize = it->second.size();
  if(stamp)*stamp=std::hash<std::string>{}(it->second);
  return Error::Ok;
}

Error readChunk(const char *relPath, size_t offset, char *buf, size_t maxLen,
                size_t &outRead, size_t &fileSize) {
  outRead = 0;
  fileSize = 0;
  if (!relPath || !*relPath || !buf || !maxLen) return Error::InvalidPath;
  char norm[MaxPath];
  if (!normalizePath(relPath, norm, sizeof norm)) return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (sSim.dirs.count(norm)) return Error::NotFile;
  auto it = sSim.files.find(norm);
  if (it == sSim.files.end()) return Error::NotFound;
  fileSize = it->second.size();
  if (offset >= fileSize) return Error::Ok;
  size_t n = fileSize - offset;
  if (n > maxLen) n = maxLen;
  if(sSim.shortRead && n)--n;
  memcpy(buf, it->second.data() + offset, n);
  outRead = n;
  return Error::Ok;
}

Error readAll(const char *relPath, char *buf, size_t maxLen, size_t &outRead) {
  outRead = 0;
  if (!buf || maxLen < 2) return Error::InvalidPath;
  buf[0] = 0;
  bool isDir = false;
  size_t fileSize = 0;
  Error st = statPath(relPath, isDir, fileSize);
  if (st != Error::Ok) return st;
  if (isDir) return Error::NotFile;
  if (fileSize >= maxLen) return Error::TooLarge;
  size_t got = 0;
  Error rd = readChunk(relPath, 0, buf, fileSize, got, fileSize);
  if (rd != Error::Ok) return rd;
  buf[got] = 0;
  outRead = got;
  return Error::Ok;
}

static bool simCaseConflict(const char *norm, const char *exclude = nullptr) {
  if (!norm || !*norm) return false;
  for (const auto &kv : sSim.files) {
    if (exclude && kv.first == exclude) continue;
    if (!strcasecmp(kv.first.c_str(), norm)) return true;
  }
  for (const auto &d : sSim.dirs) {
    if (exclude && d == exclude) continue;
    if (!strcasecmp(d.c_str(), norm)) return true;
  }
  return false;
}

Error makeDir(const char *relPath) {
  char norm[MaxPath]{};
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(auto e=checkHome(norm,true);e!=Error::Ok)return e;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (sSim.files.count(norm)) return Error::NotDir;
  if (sSim.dirs.count(norm) || simCaseConflict(norm)) return Error::AlreadyExists;
  // Check parent segments aren't files.
  std::string cur;
  const char *p = norm;
  while (*p) {
    const char *slash = strchr(p, '/');
    if (!cur.empty()) cur += '/';
    cur.append(p, slash ? size_t(slash - p) : strlen(p));
    if (sSim.files.count(cur)) return Error::NotDir;
    if (!sSim.dirs.count(cur) && simCaseConflict(cur.c_str())) return Error::AlreadyExists;
    sSim.dirs.insert(cur);
    if (!slash) break;
    p = slash + 1;
  }
  return Error::Ok;
}

Error makeDirP(const char *relPath, int &createdCount, bool &partial) {
  createdCount = 0;
  partial = false;
  char norm[MaxPath]{};
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(auto e=checkHome(norm,true);e!=Error::Ok)return e;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  std::string cur;
  const char *p = norm;
  int depth = 0;
  while (*p) {
    if (++depth > 16) return Error::InvalidPath;
    const char *slash = strchr(p, '/');
    if (!cur.empty()) cur += '/';
    cur.append(p, slash ? size_t(slash - p) : strlen(p));
    if (sSim.files.count(cur)) return Error::NotDir;
    if (!sSim.dirs.count(cur) && simCaseConflict(cur.c_str())) return Error::AlreadyExists;
    if (!slash) break;
    p = slash + 1;
  }
  cur.clear();
  p = norm;
  std::string created[16];
  while (*p) {
    const char *slash = strchr(p, '/');
    if (!cur.empty()) cur += '/';
    cur.append(p, slash ? size_t(slash - p) : strlen(p));
    if (!sSim.dirs.count(cur)) {
      if (sSim.diskFull) {
        for (int i = createdCount - 1; i >= 0; --i) sSim.dirs.erase(created[i]);
        return Error::IoError;
      }
      sSim.dirs.insert(cur);
      created[createdCount++] = cur;
    }
    if (!slash) break;
    p = slash + 1;
  }
  return Error::Ok;
}

Error touchFile(const char *relPath) {
  char norm[MaxPath]{};
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(auto e=checkHome(norm);e!=Error::Ok)return e;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (sSim.dirs.count(norm)) return Error::NotFile;
  if (sSim.files.count(norm)) return Error::Ok;
  if (simCaseConflict(norm)) return Error::AlreadyExists;
  char parent[MaxPath]{};
  if (parentPath(norm, parent, sizeof parent) && parent[0]) {
    if (sSim.files.count(parent)) return Error::NotDir;
    simMkdir(parent);
  }
  sSim.files[norm] = "";
  return Error::Ok;
}

Error readBytes(const char *relPath, uint8_t *buf, size_t maxLen, size_t &outRead) {
  outRead = 0;
  if (!buf || !maxLen) return Error::InvalidPath;
  bool isDir = false;
  size_t fileSize = 0;
  Error st = statPath(relPath, isDir, fileSize);
  if (st != Error::Ok) return st;
  if (isDir) return Error::NotFile;
  if (fileSize > maxLen) return Error::TooLarge;
  if (!fileSize) return Error::Ok;
  size_t got = 0;
  size_t expected=fileSize;
  Error rd = readChunk(relPath, 0, reinterpret_cast<char *>(buf), expected, got, fileSize);
  if(rd==Error::Ok && (got!=expected || fileSize!=expected))return Error::IoError;
  if (rd != Error::Ok) return rd;
  outRead = got;
  return Error::Ok;
}

Error writeAll(const char *relPath, const uint8_t *data, size_t len) {
  char norm[MaxPath]{};
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(auto e=checkHome(norm);e!=Error::Ok)return e;
  if (len && !data) return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (sSim.dirs.count(norm)) return Error::NotFile;
  char parent[MaxPath]{};
  if (parentPath(norm, parent, sizeof parent) && parent[0]) {
    if (sSim.files.count(parent)) return Error::NotDir;
    simMkdir(parent);
  }
  if (sSim.files.count(norm) || simCaseConflict(norm)) return Error::AlreadyExists;
  sSim.files[norm] = len ? std::string(reinterpret_cast<const char *>(data), len) : std::string();
  return Error::Ok;
}

Error openRead(const char *relPath, ReadStream &out) {
  out = ReadStream{};
  if (!relPath || !*relPath) return Error::InvalidPath;
  if (!normalizePath(relPath, out.path, sizeof out.path) || !out.path[0]) return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (sSim.dirs.count(out.path)) return Error::NotFile;
  auto it = sSim.files.find(out.path);
  if (it == sSim.files.end()) return Error::NotFound;
  out.impl = reinterpret_cast<void *>(1);
  out.expectedGen = generation;
  out.fileSize = it->second.size();
  out.offset = 0;
  return Error::Ok;
}

Error readStreamChunk(ReadStream &s, uint8_t *buf, size_t maxLen, size_t &outRead) {
  outRead = 0;
  if (!s.impl || !buf || !maxLen) return Error::IoError;
  if (s.expectedGen != generation || !sSim.inserted || !sSim.mounted) return Error::NoCard;
  if (sSim.ioError) return Error::IoError;
  auto it = sSim.files.find(s.path);
  if (it == sSim.files.end()) return Error::NotFound;
  if (s.offset >= it->second.size()) return Error::Ok;
  size_t avail = it->second.size() - s.offset;
  size_t n = avail > maxLen ? maxLen : avail;
  if (sSim.shortRead && n > 1) n = 1;
  memcpy(buf, it->second.data() + s.offset, n);
  s.offset += n;
  outRead = n;
  return Error::Ok;
}

void closeRead(ReadStream &s) { s.impl = nullptr; }

Error openWrite(const char *relPath, WriteStream &out) {
  out = WriteStream{};
  if (!normalizePath(relPath, out.path, sizeof out.path) || !out.path[0]) return Error::InvalidPath;
  if(auto e=checkHome(out.path);e!=Error::Ok)return e;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (sSim.dirs.count(out.path)) return Error::NotFile;
  char parent[MaxPath]{};
  if (parentPath(out.path, parent, sizeof parent) && parent[0]) {
    if (sSim.files.count(parent)) return Error::NotDir;
    simMkdir(parent);
  }
  if (sSim.files.count(out.path) || simCaseConflict(out.path)) return Error::AlreadyExists;
  sSim.files[out.path] = std::string();
  out.impl = reinterpret_cast<void *>(1);
  out.expectedGen = generation;
  return Error::Ok;
}

Error writeChunk(WriteStream &s, const uint8_t *data, size_t len) {
  if (!s.impl) return Error::IoError;
  if (s.expectedGen != generation || !sSim.inserted || !sSim.mounted) return Error::NoCard;
  if (sSim.ioError || sSim.diskFull) return Error::IoError;
  if (len) {
    if (!data) return Error::InvalidPath;
    sSim.files[s.path].append(reinterpret_cast<const char *>(data), len);
  }
  return Error::Ok;
}

Error closeWrite(WriteStream &s, bool commit) {
  if (!s.impl) return Error::Ok;
  s.impl = nullptr;
  if (!commit) {
    return removePath(s.path,s.expectedGen);
  }
  if (s.expectedGen != generation || !sSim.inserted || !sSim.mounted) return Error::NoCard;
  if (sSim.ioError) return Error::IoError;
  return Error::Ok;
}

Error removePath(const char *relPath,uint32_t expected,bool checkOnly) {
  char norm[MaxPath]{};
  if (!normalizePath(relPath, norm, sizeof norm) || !norm[0]) return Error::InvalidPath;
  if(!strcasecmp(norm,"cyberterm"))return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if(expected!=generation)return Error::NoCard;
  if(sSim.failCleanup && strstr(norm,".old"))return Error::IoError;
  if(sSim.failTempCleanup && strstr(norm,".tmp"))return Error::IoError;
  auto fit = sSim.files.find(norm);
  if (fit != sSim.files.end()) {
    if(checkOnly)return Error::NotDir;
    sSim.files.erase(fit);
    return Error::Ok;
  }
  auto dit = sSim.dirs.find(norm);
  if (dit == sSim.dirs.end()) return Error::NotFound;
  std::string prefix = std::string(norm) + '/';
  for (const auto &d : sSim.dirs) {
    if (d.size() > prefix.size() && d.compare(0, prefix.size(), prefix) == 0)
      return Error::NotEmpty;
  }
  for (const auto &kv : sSim.files) {
    if (kv.first.size() > prefix.size() && kv.first.compare(0, prefix.size(), prefix) == 0)
      return Error::NotEmpty;
  }
  if(!checkOnly)sSim.dirs.erase(dit);
  return Error::Ok;
}

Error renamePath(const char *oldRelPath, const char *newRelPath) {
  char oldNorm[MaxPath]{}, newNorm[MaxPath]{};
  if((sSim.failCommit && strstr(oldRelPath,".tmp")) ||
     (sSim.failRollback && strstr(oldRelPath,".old")))return Error::IoError;
  if (!normalizePath(oldRelPath, oldNorm, sizeof oldNorm) || !oldNorm[0]) return Error::InvalidPath;
  if (!normalizePath(newRelPath, newNorm, sizeof newNorm) || !newNorm[0]) return Error::InvalidPath;
  if(!strcasecmp(oldNorm,"cyberterm"))return Error::InvalidPath;
  if(auto e=checkHome(newNorm);e!=Error::Ok)return e;
  if (!strcmp(oldNorm, newNorm)) return Error::AlreadyExists;
  size_t oldLen = strlen(oldNorm);
  if (!strncmp(newNorm, oldNorm, oldLen) && newNorm[oldLen] == '/') return Error::InvalidPath;
  Error m = ensureMounted();
  if (m != Error::Ok) return m;
  if (!sSim.files.count(oldNorm) && !sSim.dirs.count(oldNorm)) return Error::NotFound;
  bool caseOnly = !strcasecmp(oldNorm, newNorm);
  if (sSim.files.count(newNorm) || sSim.dirs.count(newNorm)) return Error::AlreadyExists;
  if (!caseOnly && simCaseConflict(newNorm, oldNorm)) return Error::AlreadyExists;
  char parent[MaxPath]{};
  if (parentPath(newNorm, parent, sizeof parent) && parent[0]) {
    if (sSim.files.count(parent)) return Error::NotDir;
    simMkdir(parent);
  }
  auto fit = sSim.files.find(oldNorm);
  if (fit != sSim.files.end()) {
    std::string data = fit->second;
    sSim.files.erase(fit);
    sSim.files[newNorm] = data;
    return Error::Ok;
  }
  auto dit = sSim.dirs.find(oldNorm);
  if (dit == sSim.dirs.end()) return Error::NotFound;
  std::string oldPrefix = std::string(oldNorm) + '/';
  std::string newPrefix = std::string(newNorm) + '/';
  std::set<std::string> movedDirs;
  for (auto it = sSim.dirs.begin(); it != sSim.dirs.end();) {
    if (*it == oldNorm) {
      movedDirs.insert(newNorm);
      it = sSim.dirs.erase(it);
    } else if (it->size() > oldPrefix.size() && it->compare(0, oldPrefix.size(), oldPrefix) == 0) {
      movedDirs.insert(newPrefix + it->substr(oldPrefix.size()));
      it = sSim.dirs.erase(it);
    } else {
      ++it;
    }
  }
  sSim.dirs.insert(movedDirs.begin(), movedDirs.end());
  std::map<std::string, std::string> movedFiles;
  for (auto it = sSim.files.begin(); it != sSim.files.end();) {
    if (it->first.size() > oldPrefix.size() && it->first.compare(0, oldPrefix.size(), oldPrefix) == 0) {
      movedFiles[newPrefix + it->first.substr(oldPrefix.size())] = it->second;
      it = sSim.files.erase(it);
    } else {
      ++it;
    }
  }
  for (auto &kv : movedFiles) sSim.files[kv.first] = kv.second;
  return Error::Ok;
}
#endif

bool tempName(const char *target,const char *suffix,char (&out)[MaxPath]){
  const char *slash=strrchr(target,'/');
#ifdef ARDUINO_ARCH_ESP32
  unsigned tag=esp_random();
#else
  static unsigned seq;
  unsigned tag=++seq;
#endif
  int n=snprintf(out,sizeof out,"%.*s.ct.%08x.%s",slash?int(slash-target+1):0,target,tag,suffix);
  return n>0 && size_t(n)<sizeof out && strcasecmp(out,target);
}

// FAT has no atomic replace. Never remove the old version until the
// complete replacement has a name. Report a stranded recovery file.
Error replaceFile(const char *temp,const char *target,uint32_t gen,char (&recovery)[MaxPath]){
  recovery[0]=0;
  char old[MaxPath];
  if(!tempName(target,"old",old))return Error::InvalidPath;
  if(gen!=generation)return Error::NoCard;
  Error e=renamePath(target,old);
  if(e!=Error::Ok)return e;
  e=gen==generation?renamePath(temp,target):Error::NoCard;
  Error cleanup=gen!=generation?Error::NoCard:
                e==Error::Ok?removePath(old,gen):renamePath(old,target);
  if(cleanup!=Error::Ok){strcpy(recovery,old);return cleanup;}
  return e;
}
} // namespace CT::Storage
