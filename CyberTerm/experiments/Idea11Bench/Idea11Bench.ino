// IDEA-11 Research Probe: CDC+MSC Composite, Isolated FAT32 Image, and 100 MiB Streaming SFTP Bench
// Hardware: Waveshare ESP32-S3-RLCD-4.2 (Mono) — SDMMC 1-bit (CLK=38, CMD=21, D0=39)
// FQBN: esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,FlashMode=qio,PartitionScheme=app3M_fat9M_16MB,USBMode=default,CDCOnBoot=cdc

#include <Arduino.h>
#include <USB.h>
#include <USBMSC.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>
#include <driver/sdmmc_host.h>
#include <diskio_impl.h>
#include <ff.h>
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>
#include <libssh_esp32.h>
#include <libssh/libssh.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <atomic>
#include <mutex>

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

// ---- Global TinyUSB MSC (must be constructed before app_main calls USB.begin) ----
static USBMSC msc;

// ---- SDMMC (Mono / 4.2C pins) ----
static constexpr const char *SdMount = "/sd";
static constexpr const char *UsbMount = "/usb";
static constexpr const char *ImgPath = "/sd/cyberterm/.usb_exchange.img";
static constexpr int PinClk = 38;
static constexpr int PinCmd = 21;
static constexpr int PinD0 = 39;

static sdmmc_card_t *gCard = nullptr;
static std::mutex gIoMu;

// ---- Virtual FAT32 image state ----
static int gImgFd = -1;
static uint32_t gImgBlocks = 0; // 512-byte sectors
static constexpr uint16_t SectorSize = 512;
static BYTE gUsbPdrv = FF_DRV_NOT_USED;
static FATFS *gUsbFs = nullptr;
static bool gUsbLocalMounted = false;
static std::atomic<bool> gMscHostOwned{false};
static std::atomic<bool> gUsbMounted{false};
static std::atomic<bool> gHostEjected{false};
static std::atomic<uint32_t> gMscReadOps{0};
static std::atomic<uint32_t> gMscWriteOps{0};
static std::atomic<uint64_t> gMscReadBytes{0};
static std::atomic<uint64_t> gMscWriteBytes{0};
static std::atomic<uint32_t> gMscBoundsRejected{0};
static std::atomic<uint32_t> gUsbdStackHwm{UINT32_MAX};

// ---- USB event hook ----
static void usbEventCb(void *, esp_event_base_t base, int32_t id, void *) {
  if (base != ARDUINO_USB_EVENTS) return;
  if (id == ARDUINO_USB_STARTED_EVENT) {
    gUsbMounted.store(true);
    gHostEjected.store(false);
  } else if (id == ARDUINO_USB_STOPPED_EVENT || id == ARDUINO_USB_SUSPEND_EVENT) {
    gUsbMounted.store(false);
  } else if (id == ARDUINO_USB_RESUME_EVENT) {
    gUsbMounted.store(true);
  }
}

// ---- Bounds-checked image block I/O (shared by MSC and local FatFs diskio) ----
static bool validRange(uint32_t lba, uint32_t offset, uint32_t len) {
  if (!gImgBlocks || gImgFd < 0) return false;
  if (offset >= SectorSize) return false;
  uint64_t start = uint64_t(lba) * SectorSize + offset;
  uint64_t total = uint64_t(gImgBlocks) * SectorSize;
  if (start > total || len > total - start) return false;
  return true;
}

static int32_t imgReadRaw(uint32_t lba, uint32_t offset, void *buf, uint32_t len) {
  if (!validRange(lba, offset, len)) {
    gMscBoundsRejected.fetch_add(1);
    return -1;
  }
  if (!len) return 0;
  std::lock_guard<std::mutex> lk(gIoMu);
  off_t pos = off_t(uint64_t(lba) * SectorSize + offset);
  if (lseek(gImgFd, pos, SEEK_SET) != pos) return -1;
  uint8_t *p = static_cast<uint8_t *>(buf);
  uint32_t done = 0;
  while (done < len) {
    ssize_t r = read(gImgFd, p + done, len - done);
    if (r <= 0) return -1;
    done += uint32_t(r);
  }
  return int32_t(done);
}

static int32_t imgWriteRaw(uint32_t lba, uint32_t offset, const void *buf, uint32_t len) {
  if (!validRange(lba, offset, len)) {
    gMscBoundsRejected.fetch_add(1);
    return -1;
  }
  if (!len) return 0;
  std::lock_guard<std::mutex> lk(gIoMu);
  off_t pos = off_t(uint64_t(lba) * SectorSize + offset);
  if (lseek(gImgFd, pos, SEEK_SET) != pos) return -1;
  const uint8_t *p = static_cast<const uint8_t *>(buf);
  uint32_t done = 0;
  while (done < len) {
    ssize_t w = write(gImgFd, p + done, len - done);
    if (w <= 0) return -1;
    done += uint32_t(w);
  }
  return int32_t(done);
}

// ---- TinyUSB MSC callbacks (run on usbd task) ----
static void sampleUsbdStack() {
  uint32_t hwm = uint32_t(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t));
  uint32_t prev = gUsbdStackHwm.load();
  if (hwm < prev) gUsbdStackHwm.store(hwm);
}

static int32_t onMscRead(uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize) {
  sampleUsbdStack();
  if (!gMscHostOwned.load()) return -1;
  int32_t r = imgReadRaw(lba, offset, buffer, bufsize);
  if (r > 0) {
    gMscReadOps.fetch_add(1);
    gMscReadBytes.fetch_add(uint64_t(r));
  }
  return r;
}

static int32_t onMscWrite(uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize) {
  sampleUsbdStack();
  if (!gMscHostOwned.load()) return -1;
  int32_t w = imgWriteRaw(lba, offset, buffer, bufsize);
  if (w > 0) {
    gMscWriteOps.fetch_add(1);
    gMscWriteBytes.fetch_add(uint64_t(w));
  }
  return w;
}

static bool onMscStartStop(uint8_t, bool start, bool load_eject) {
  sampleUsbdStack();
  if (!start && load_eject) {
    gHostEjected.store(true);
    gMscHostOwned.store(false);
    msc.mediaPresent(false);
  }
  return true;
}

// ---- FatFs diskio implementation for local /usb mount ----
static DSTATUS usbDiskInit(BYTE) { return gImgFd >= 0 && !gMscHostOwned.load() ? 0 : STA_NOINIT; }
static DSTATUS usbDiskStatus(BYTE) { return gImgFd >= 0 && !gMscHostOwned.load() ? 0 : STA_NOINIT; }
static DRESULT usbDiskRead(BYTE, BYTE *buff, DWORD sector, UINT count) {
  if (gMscHostOwned.load()) return RES_NOTRDY;
  uint32_t bytes = uint32_t(count) * SectorSize;
  return imgReadRaw(sector, 0, buff, bytes) == int32_t(bytes) ? RES_OK : RES_ERROR;
}
static DRESULT usbDiskWrite(BYTE, const BYTE *buff, DWORD sector, UINT count) {
  if (gMscHostOwned.load()) return RES_NOTRDY;
  uint32_t bytes = uint32_t(count) * SectorSize;
  return imgWriteRaw(sector, 0, buff, bytes) == int32_t(bytes) ? RES_OK : RES_ERROR;
}
static DRESULT usbDiskIoctl(BYTE, BYTE cmd, void *buff) {
  switch (cmd) {
    case CTRL_SYNC:
      if (gImgFd >= 0) { std::lock_guard<std::mutex> lk(gIoMu); fsync(gImgFd); }
      return RES_OK;
    case GET_SECTOR_COUNT:
      *static_cast<DWORD *>(buff) = gImgBlocks;
      return RES_OK;
    case GET_SECTOR_SIZE:
      *static_cast<WORD *>(buff) = SectorSize;
      return RES_OK;
    case GET_BLOCK_SIZE:
      *static_cast<DWORD *>(buff) = 1;
      return RES_OK;
    default:
      return RES_PARERR;
  }
}

// ---- SD mount ----
static bool ensureSdMounted() {
  if (gCard) {
    if (sdmmc_get_status(gCard) == ESP_OK) return true;
    esp_vfs_fat_sdcard_unmount(SdMount, gCard);
    gCard = nullptr;
  }
  esp_vfs_fat_sdmmc_mount_config_t cfg = {};
  cfg.format_if_mount_failed = false;
  cfg.max_files = 8;
  cfg.allocation_unit_size = 16 * 1024;
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  slot.width = 1;
  slot.clk = (gpio_num_t)PinClk;
  slot.cmd = (gpio_num_t)PinCmd;
  slot.d0 = (gpio_num_t)PinD0;
  esp_err_t err = esp_vfs_fat_sdmmc_mount(SdMount, &host, &slot, &cfg, &gCard);
  if (err != ESP_OK || !gCard) { gCard = nullptr; return false; }
  struct stat st {};
  if (stat("/sd/cyberterm", &st) != 0) mkdir("/sd/cyberterm", 0755);
  return true;
}

static bool unmountUsbLocal() {
  if (!gUsbLocalMounted) return true;
  char drv[4] = {char('0' + gUsbPdrv), ':', 0, 0};
  f_mount(nullptr, drv, 0);
  esp_vfs_fat_unregister_path(UsbMount);
  gUsbFs = nullptr;
  ff_diskio_unregister(gUsbPdrv);
  gUsbPdrv = FF_DRV_NOT_USED;
  gUsbLocalMounted = false;
  if (gImgFd >= 0) { std::lock_guard<std::mutex> lk(gIoMu); fsync(gImgFd); }
  return true;
}

static bool mountUsbLocal(bool formatIfNeeded) {
  if (gUsbLocalMounted) return true;
  if (gImgFd < 0 || !gImgBlocks || gMscHostOwned.load()) return false;
  if (ff_diskio_get_drive(&gUsbPdrv) != ESP_OK) return false;
  static const ff_diskio_impl_t impl = {
    .init = usbDiskInit, .status = usbDiskStatus,
    .read = usbDiskRead, .write = usbDiskWrite, .ioctl = usbDiskIoctl
  };
  ff_diskio_register(gUsbPdrv, &impl);
  char drv[4] = {char('0' + gUsbPdrv), ':', 0, 0};
  esp_vfs_fat_conf_t conf = { .base_path = UsbMount, .fat_drive = drv, .max_files = 4 };
  if (esp_vfs_fat_register_cfg(&conf, &gUsbFs) != ESP_OK) {
    ff_diskio_unregister(gUsbPdrv);
    gUsbPdrv = FF_DRV_NOT_USED;
    return false;
  }
  FRESULT fr = f_mount(gUsbFs, drv, 1);
  if (fr != FR_OK && formatIfNeeded) {
    uint8_t *work = static_cast<uint8_t *>(heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!work) work = static_cast<uint8_t *>(malloc(4096));
    MKFS_PARM opt = { FM_FAT32 | FM_SFD, 0, 0, 0, 0 };
    if (work) {
      fr = f_mkfs(drv, &opt, work, 4096);
      free(work);
      if (fr == FR_OK) {
        fr = f_mount(gUsbFs, drv, 1);
        if (fr == FR_OK) {
          char lbl[24];
          snprintf(lbl, sizeof lbl, "%sCYBERTERM", drv);
          f_setlabel(lbl);
        }
      } else {
        Serial.printf("DBG f_mkfs drv=%s fr=%d blocks=%u\n", drv, int(fr), unsigned(gImgBlocks));
      }
    }
  }
  if (fr != FR_OK) {
    Serial.printf("DBG f_mount drv=%s fr=%d\n", drv, int(fr));
    esp_vfs_fat_unregister_path(UsbMount);
    gUsbFs = nullptr;
    ff_diskio_unregister(gUsbPdrv);
    gUsbPdrv = FF_DRV_NOT_USED;
    return false;
  }
  gUsbLocalMounted = true;
  return true;
}

static void cmdMscInit(uint32_t sizeMB) {
  if (sizeMB < 64 || sizeMB > 512) { Serial.println("ERR sizeMB must be 64..512"); return; }
  if (!ensureSdMounted()) { Serial.println("ERR no SD card"); return; }
  if (gMscHostOwned.load()) {
    gMscHostOwned.store(false);
    msc.mediaPresent(false);
  }
  unmountUsbLocal();
  if (gImgFd >= 0) { close(gImgFd); gImgFd = -1; }

  uint64_t wantBytes = uint64_t(sizeMB) * 1024ULL * 1024ULL;
  struct stat st {};
  bool needCreate = (stat(ImgPath, &st) != 0 || uint64_t(st.st_size) != wantBytes);
  uint32_t t0 = millis();
  if (needCreate) {
    unlink(ImgPath);
    int fd = open(ImgPath, O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (fd < 0) { Serial.printf("ERR open img errno=%d\n", errno); return; }
    constexpr size_t ZBuf = 32768;
    uint8_t *zeros = static_cast<uint8_t *>(heap_caps_calloc(1, ZBuf, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!zeros) { close(fd); Serial.println("ERR no psram"); return; }
    uint64_t rem = wantBytes;
    bool ok = true;
    while (rem > 0) {
      size_t chunk = rem > ZBuf ? ZBuf : size_t(rem);
      ssize_t w = write(fd, zeros, chunk);
      if (w != ssize_t(chunk)) { ok = false; break; }
      rem -= chunk;
    }
    free(zeros);
    if (!ok || fsync(fd) != 0) { close(fd); unlink(ImgPath); Serial.println("ERR prealloc failed"); return; }
    gImgFd = fd;
  } else {
    gImgFd = open(ImgPath, O_RDWR);
    if (gImgFd < 0) { Serial.printf("ERR reopen img errno=%d\n", errno); return; }
  }
  gImgBlocks = uint32_t(wantBytes / SectorSize);
  bool mounted = mountUsbLocal(true);
  uint32_t elapsed = millis() - t0;
  if (!mounted) { Serial.println("ERR mountUsbLocal failed"); return; }
  Serial.printf("OK MSC_INIT size_mb=%u blocks=%u created=%d elapsed_ms=%u\n",
                unsigned(sizeMB), unsigned(gImgBlocks), needCreate ? 1 : 0, unsigned(elapsed));
}

static void cmdMscHandoff() {
  if (gImgFd < 0 || !gImgBlocks) { Serial.println("ERR call MSC_INIT first"); return; }
  unmountUsbLocal();
  gHostEjected.store(false);
  gMscReadOps.store(0); gMscWriteOps.store(0);
  gMscReadBytes.store(0); gMscWriteBytes.store(0);
  gMscHostOwned.store(true);
  msc.vendorID("CyberTrm");
  msc.productID("Exchange Drive");
  msc.productRevision("1.0");
  msc.onRead(onMscRead);
  msc.onWrite(onMscWrite);
  msc.onStartStop(onMscStartStop);
  msc.isWritable(true);
  msc.begin(gImgBlocks, SectorSize);
  msc.mediaPresent(true);
  Serial.printf("OK MSC_HANDOFF blocks=%u bytes=%llu\n",
                unsigned(gImgBlocks), (unsigned long long)(uint64_t(gImgBlocks) * SectorSize));
}

static void cmdMscReclaim() {
  gMscHostOwned.store(false);
  msc.mediaPresent(false);
  delay(100);
  if (gImgFd >= 0) { std::lock_guard<std::mutex> lk(gIoMu); fsync(gImgFd); }
  bool ok = mountUsbLocal(false);
  Serial.printf("OK MSC_RECLAIM mounted=%d ejected=%d r_ops=%u r_bytes=%llu w_ops=%u w_bytes=%llu rejected=%u usbd_hwm=%u\n",
                ok ? 1 : 0, gHostEjected.load() ? 1 : 0,
                unsigned(gMscReadOps.load()), (unsigned long long)gMscReadBytes.load(),
                unsigned(gMscWriteOps.load()), (unsigned long long)gMscWriteBytes.load(),
                unsigned(gMscBoundsRejected.load()), unsigned(gUsbdStackHwm.load()));
  if (ok) {
    DIR *d = opendir(UsbMount);
    if (d) {
      while (struct dirent *e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char fp[256];
        snprintf(fp, sizeof fp, "%s/%s", UsbMount, e->d_name);
        struct stat st {};
        stat(fp, &st);
        Serial.printf("USB_FILE name=%s size=%lu\n", e->d_name, (unsigned long)st.st_size);
      }
      closedir(d);
    }
  }
}

static void cmdMscBounds() {
  uint8_t dummy[512]{};
  uint32_t before = gMscBoundsRejected.load();
  bool r1 = imgReadRaw(gImgBlocks, 0, dummy, 512) < 0;
  bool r2 = imgReadRaw(0xFFFFFFFFu, 0, dummy, 512) < 0;
  bool r3 = imgReadRaw(gImgBlocks - 1, 512, dummy, 1) < 0;
  bool r4 = imgWriteRaw(gImgBlocks - 1, 256, dummy, 512) < 0;
  uint32_t after = gMscBoundsRejected.load();
  Serial.printf("OK MSC_BOUNDS pass=%d r1=%d r2=%d r3=%d r4=%d rejected=%u\n",
                (r1 && r2 && r3 && r4 && after - before == 4) ? 1 : 0,
                r1, r2, r3, r4, unsigned(after - before));
}

// ---- Deterministic synthetic file gen & SHA-256 ----
static void hexSha(const uint8_t d[32], char out[65]) {
  static constexpr char H[] = "0123456789abcdef";
  for (int i = 0; i < 32; ++i) { out[i * 2] = H[d[i] >> 4]; out[i * 2 + 1] = H[d[i] & 15]; }
  out[64] = 0;
}

static void cmdLocalGen(const char *path, uint64_t totalBytes) {
  if (!ensureSdMounted()) { Serial.println("ERR no SD"); return; }
  FILE *f = fopen(path, "wb");
  if (!f) { Serial.printf("ERR fopen %s errno=%d\n", path, errno); return; }
  constexpr size_t B = 32768;
  uint8_t *buf = static_cast<uint8_t *>(heap_caps_malloc(B, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!buf) { fclose(f); Serial.println("ERR oom"); return; }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  uint32_t state = 0x11223344u;
  uint64_t rem = totalBytes;
  uint32_t t0 = millis();
  bool ok = true;
  while (rem > 0) {
    size_t n = rem > B ? B : size_t(rem);
    uint32_t *w = reinterpret_cast<uint32_t *>(buf);
    for (size_t i = 0; i < n / 4; ++i) {
      state ^= state << 13; state ^= state >> 17; state ^= state << 5;
      w[i] = state;
    }
    for (size_t i = (n / 4) * 4; i < n; ++i) buf[i] = uint8_t(state >> ((i & 3) * 8));
    mbedtls_sha256_update(&sha, buf, n);
    if (fwrite(buf, 1, n, f) != n) { ok = false; break; }
    rem -= n;
  }
  fflush(f);
  int fd = fileno(f);
  if (fd >= 0) fsync(fd);
  fclose(f);
  free(buf);
  uint32_t ms = millis() - t0;
  uint8_t dig[32]{};
  mbedtls_sha256_finish(&sha, dig);
  mbedtls_sha256_free(&sha);
  char hex[65]; hexSha(dig, hex);
  double kbps = ms ? (double(totalBytes) / 1024.0) / (double(ms) / 1000.0) : 0.0;
  Serial.printf("%s LOCAL_GEN path=%s bytes=%llu elapsed_ms=%u kbps=%.1f sha256=%s\n",
                ok ? "OK" : "ERR", path, (unsigned long long)totalBytes, unsigned(ms), kbps, hex);
}

static void cmdLocalSha(const char *path) {
  if (!ensureSdMounted()) { Serial.println("ERR no SD"); return; }
  FILE *f = fopen(path, "rb");
  if (!f) { Serial.printf("ERR fopen %s errno=%d\n", path, errno); return; }
  constexpr size_t B = 32768;
  uint8_t *buf = static_cast<uint8_t *>(heap_caps_malloc(B, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!buf) { fclose(f); Serial.println("ERR oom"); return; }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  uint64_t total = 0;
  uint32_t t0 = millis();
  while (true) {
    size_t r = fread(buf, 1, B, f);
    if (!r) break;
    mbedtls_sha256_update(&sha, buf, r);
    total += r;
  }
  fclose(f);
  free(buf);
  uint32_t ms = millis() - t0;
  uint8_t dig[32]{};
  mbedtls_sha256_finish(&sha, dig);
  mbedtls_sha256_free(&sha);
  char hex[65]; hexSha(dig, hex);
  double kbps = ms ? (double(total) / 1024.0) / (double(ms) / 1000.0) : 0.0;
  Serial.printf("OK LOCAL_SHA path=%s bytes=%llu elapsed_ms=%u kbps=%.1f sha256=%s\n",
                path, (unsigned long long)total, unsigned(ms), kbps, hex);
}

// ---- Read saved Wi-Fi & Vimer credentials from CyberTerm NVS (never printed!) ----
namespace NvsCreds {
struct WifiRec { uint32_t order = 0; char name[33]{}, password[64]{}; };
struct LoginRec {
  uint32_t order = 0;
  char host[97]{}, user[49]{}, finger[56]{}, password[97]{};
  uint16_t port = 0;
  char alias[25]{};
  bool usesKey() const { return !strcmp(password, "\x01key"); }
};
struct KeyRec { char pem[512]{}, pub[128]{}, finger[56]{}; };

template <class T> struct Sealed {
  uint8_t iv[12], tag[16], data[sizeof(T)];
  bool decrypt(Preferences &db, const char *id, T &out) {
    uint8_t key[32]{};
    bool ok = false;
    if (db.getBytes("key1", key, 32) == 32) {
      mbedtls_gcm_context ctx;
      mbedtls_gcm_init(&ctx);
      if (!mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256)) {
        ok = !mbedtls_gcm_auth_decrypt(&ctx, sizeof data, iv, 12,
                reinterpret_cast<const uint8_t *>(id), strlen(id), tag, 16,
                data, reinterpret_cast<uint8_t *>(&out));
      }
      mbedtls_gcm_free(&ctx);
    }
    memset(key, 0, sizeof key);
    return ok;
  }
};

static bool openBank(Preferences &db) {
  Preferences idDb;
  uint8_t bank = 0;
  if (idDb.begin("ctidentity", true)) {
    if (idDb.isKey("bank1")) idDb.getBytes("bank1", &bank, 1);
    idDb.end();
  }
  return db.begin(bank ? "ctprofilesB" : "ctprofiles", true);
}

static bool connectSavedWifi() {
  if (WiFi.isConnected()) return true;
  Preferences db;
  if (!openBank(db)) return false;
  WifiRec best{};
  for (int i = 0; i < 6; ++i) {
    char k[4] = {'w', '1', char('0' + i), 0};
    if (!db.isKey(k)) continue;
    Sealed<WifiRec> blob{};
    WifiRec r{};
    if (db.getBytes(k, &blob, sizeof blob) == sizeof blob && blob.decrypt(db, k, r) && r.order > best.order)
      best = r;
  }
  db.end();
  if (!best.name[0]) return false;
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(best.name, best.password);
  memset(&best, 0, sizeof best);
  uint32_t t0 = millis();
  while (!WiFi.isConnected() && millis() - t0 < 15000) delay(100);
  return WiFi.isConnected();
}

static bool loadAccount(const char *alias, LoginRec &out, KeyRec &keyOut) {
  Preferences db;
  if (!openBank(db)) return false;
  bool found = false;
  for (int i = 0; i < 16; ++i) {
    char k[4] = {'s', '2', char(i < 10 ? '0' + i : 'a' + i - 10), 0};
    if (!db.isKey(k)) continue;
    Sealed<LoginRec> blob{};
    LoginRec r{};
    if (db.getBytes(k, &blob, sizeof blob) == sizeof blob && blob.decrypt(db, k, r)) {
      if (!strcasecmp(r.alias, alias)) { out = r; found = true; break; }
    }
  }
  if (found && out.usesKey() && db.isKey("k10")) {
    Sealed<KeyRec> kb{};
    if (db.getBytes("k10", &kb, sizeof kb) == sizeof kb) kb.decrypt(db, "k10", keyOut);
  }
  db.end();
  return found;
}
} // namespace NvsCreds

// ---- Streaming Pipelined SFTP Bench ----
namespace SftpBench {
static constexpr uint8_t FXP_INIT = 1, FXP_VERSION = 2, FXP_OPEN = 3, FXP_CLOSE = 4;
static constexpr uint8_t FXP_READ = 5, FXP_WRITE = 6, FXP_STAT = 17, FXP_STATUS = 101;
static constexpr uint8_t FXP_HANDLE = 102, FXP_DATA = 103, FXP_ATTRS = 105;
static constexpr uint32_t FXF_READ = 1, FXF_WRITE = 2, FXF_CREAT = 8, FXF_TRUNC = 16;
static constexpr uint32_t FX_OK = 0, FX_EOF = 1;

static void putU32(uint8_t *p, uint32_t v) {
  p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}
static void putU64(uint8_t *p, uint64_t v) { putU32(p, uint32_t(v >> 32)); putU32(p + 4, uint32_t(v)); }
static uint32_t getU32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
static uint64_t getU64(const uint8_t *p) { return (uint64_t(getU32(p)) << 32) | getU32(p + 4); }

static bool sendAll(ssh_channel ch, const uint8_t *d, size_t len) {
  size_t off = 0; uint32_t t0 = millis();
  while (off < len) {
    int n = ssh_channel_write(ch, d + off, uint32_t(len - off));
    if (n > 0) { off += size_t(n); t0 = millis(); }
    else if (n == SSH_AGAIN || n == 0) { if (millis() - t0 > 15000) return false; delay(1); }
    else return false;
  }
  return true;
}
static bool recvAll(ssh_channel ch, uint8_t *d, size_t len) {
  size_t off = 0; uint32_t t0 = millis();
  while (off < len) {
    int n = ssh_channel_read_timeout(ch, d + off, uint32_t(len - off), 0, 250);
    if (n > 0) { off += size_t(n); t0 = millis(); }
    else if (n == 0 || n == SSH_AGAIN) {
      if (ssh_channel_is_eof(ch) || ssh_channel_is_closed(ch) || millis() - t0 > 15000) return false;
    } else return false;
  }
  return true;
}
static bool sendPkt(ssh_channel ch, const uint8_t *p, size_t n) {
  uint8_t h[4]; putU32(h, uint32_t(n));
  return sendAll(ch, h, 4) && sendAll(ch, p, n);
}
static bool recvPkt(ssh_channel ch, uint8_t *buf, size_t cap, uint8_t &type, size_t &plen) {
  uint8_t h[4];
  if (!recvAll(ch, h, 4)) return false;
  uint32_t n = getU32(h);
  if (n < 1 || n > cap || !recvAll(ch, buf, n)) return false;
  type = buf[0]; plen = n - 1;
  return true;
}

static bool verifyHost(ssh_session s, const char *finger) {
  ssh_key key = nullptr; unsigned char *hash = nullptr; size_t hlen = 0;
  if (ssh_get_server_publickey(s, &key) != SSH_OK) return false;
  int rc = ssh_get_publickey_hash(key, SSH_PUBLICKEY_HASH_SHA256, &hash, &hlen);
  ssh_key_free(key);
  if (rc != SSH_OK) return false;
  char *text = ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256, hash, hlen);
  ssh_clean_pubkey_hash(&hash);
  if (!text) return false;
  bool ok = !strcmp(text, finger);
  ssh_string_free_char(text);
  return ok;
}

static char gCipherPref[64]{};

static ssh_session openVimerSession() {
  NvsCreds::LoginRec acc{};
  NvsCreds::KeyRec dk{};
  if (!NvsCreds::loadAccount("Vimer", acc, dk)) return nullptr;
  ssh_session s = ssh_new();
  if (!s) return nullptr;
  long to = 12; int nodelay = 1; bool cfg = false; unsigned port = acc.port;
  ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &cfg);
  ssh_options_set(s, SSH_OPTIONS_HOST, acc.host);
  ssh_options_set(s, SSH_OPTIONS_PORT, &port);
  ssh_options_set(s, SSH_OPTIONS_USER, acc.user);
  ssh_options_set(s, SSH_OPTIONS_NODELAY, &nodelay);
  ssh_options_set(s, SSH_OPTIONS_TIMEOUT, &to);
  if (gCipherPref[0]) {
    ssh_options_set(s, SSH_OPTIONS_CIPHERS_C_S, gCipherPref);
    ssh_options_set(s, SSH_OPTIONS_CIPHERS_S_C, gCipherPref);
  }
  bool ok = (ssh_connect(s) == SSH_OK) && verifyHost(s, acc.finger);
  if (ok) {
    if (acc.usesKey()) {
      ssh_key priv = nullptr;
      ok = dk.pem[0] && ssh_pki_import_privkey_base64(dk.pem, nullptr, nullptr, nullptr, &priv) == SSH_OK &&
           priv && ssh_userauth_publickey(s, nullptr, priv) == SSH_AUTH_SUCCESS;
      if (priv) ssh_key_free(priv);
    } else {
      ok = ssh_userauth_password(s, nullptr, acc.password) == SSH_AUTH_SUCCESS;
    }
  }
  memset(&acc, 0, sizeof acc);
  memset(&dk, 0, sizeof dk);
  if (!ok) { ssh_disconnect(s); ssh_free(s); return nullptr; }
  return s;
}

struct BenchJob {
  bool upload;
  uint32_t chunkKB;
  uint32_t pipeDepth;
  char localPath[160];
  char remotePath[160];
};
static BenchJob gJob;
static std::atomic<bool> gBenchDone{false};

static void benchTask(void *) {
  uint32_t chunk = gJob.chunkKB * 1024;
  uint32_t pipe = gJob.pipeDepth;
  size_t bufCap = chunk + 512;
  uint8_t *buf = static_cast<uint8_t *>(heap_caps_malloc(bufCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  uint32_t minHeap = ESP.getFreeHeap(), minAlloc = ESP.getMaxAllocHeap(), minPsram = ESP.getFreePsram();
  auto sampleMem = [&]() {
    uint32_t h = ESP.getFreeHeap(), a = ESP.getMaxAllocHeap(), p = ESP.getFreePsram();
    if (h < minHeap) minHeap = h;
    if (a < minAlloc) minAlloc = a;
    if (p < minPsram) minPsram = p;
  };

  bool ok = false;
  uint64_t bytes = 0;
  uint32_t t0 = millis();
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);

  ssh_session s = nullptr;
  ssh_channel ch = nullptr;
  const char *cOut = "none", *cIn = "none";
  char cOutBuf[40]{}, cInBuf[40]{};
  do {
    if (!buf) break;
    s = openVimerSession();
    if (!s) break;
    if (const char *co = ssh_get_cipher_out(s)) strlcpy(cOutBuf, co, sizeof cOutBuf);
    if (const char *ci = ssh_get_cipher_in(s)) strlcpy(cInBuf, ci, sizeof cInBuf);
    cOut = cOutBuf[0] ? cOutBuf : "none";
    cIn = cInBuf[0] ? cInBuf : "none";
    ch = ssh_channel_new(s);
    if (!ch || ssh_channel_open_session(ch) != SSH_OK || ssh_channel_request_sftp(ch) != SSH_OK) break;
    // FXP_INIT
    uint8_t initPkt[5] = {FXP_INIT, 0, 0, 0, 3};
    uint8_t type = 0; size_t plen = 0;
    if (!sendPkt(ch, initPkt, 5) || !recvPkt(ch, buf, bufCap, type, plen) || type != FXP_VERSION) break;

    uint32_t reqId = 1;
    uint8_t handle[64]{}; size_t hlen = 0;
    // Open remote
    size_t rlen = strlen(gJob.remotePath);
    buf[0] = FXP_OPEN; putU32(buf + 1, reqId); putU32(buf + 5, uint32_t(rlen));
    memcpy(buf + 9, gJob.remotePath, rlen);
    putU32(buf + 9 + rlen, gJob.upload ? (FXF_WRITE | FXF_CREAT | FXF_TRUNC) : FXF_READ);
    putU32(buf + 13 + rlen, 0);
    uint32_t openId = reqId++;
    if (!sendPkt(ch, buf, 17 + rlen) || !recvPkt(ch, buf, bufCap, type, plen) ||
        type != FXP_HANDLE || getU32(buf + 1) != openId) break;
    hlen = getU32(buf + 5);
    if (!hlen || hlen > 64) break;
    memcpy(handle, buf + 9, hlen);

    t0 = millis();
    if (gJob.upload) {
      FILE *f = fopen(gJob.localPath, "rb");
      if (!f) break;
      struct stat st {}; stat(gJob.localPath, &st);
      uint64_t total = uint64_t(st.st_size);
      uint64_t off = 0;
      uint32_t inflight = 0;
      uint32_t expectIds[8]{};
      uint32_t head = 0, tail = 0;
      ok = true;
      size_t hdrSize = 21 + hlen;
      while (off < total || inflight > 0) {
        while (off < total && inflight < pipe) {
          size_t want = (total - off > chunk) ? chunk : size_t(total - off);
          size_t got = fread(buf + hdrSize, 1, want, f);
          if (got != want) { ok = false; break; }
          mbedtls_sha256_update(&sha, buf + hdrSize, got);
          uint32_t id = reqId++;
          buf[0] = FXP_WRITE; putU32(buf + 1, id); putU32(buf + 5, uint32_t(hlen));
          memcpy(buf + 9, handle, hlen);
          putU64(buf + 9 + hlen, off);
          putU32(buf + 17 + hlen, uint32_t(got));
          if (!sendPkt(ch, buf, hdrSize + got)) { ok = false; break; }
          expectIds[tail++ & 7] = id;
          ++inflight;
          off += got;
        }
        if (!ok) break;
        if (inflight > 0) {
          if (!recvPkt(ch, buf, bufCap, type, plen) || type != FXP_STATUS ||
              getU32(buf + 1) != expectIds[head++ & 7] || getU32(buf + 5) != FX_OK) { ok = false; break; }
          --inflight;
        }
        if ((off & 0xFFFFF) < chunk) { sampleMem(); vTaskDelay(1); }
      }
      fclose(f);
      bytes = off;
    } else {
      // Stat remote size first
      buf[0] = FXP_STAT; putU32(buf + 1, reqId); putU32(buf + 5, uint32_t(rlen));
      memcpy(buf + 9, gJob.remotePath, rlen);
      uint32_t sid = reqId++;
      if (!sendPkt(ch, buf, 9 + rlen) || !recvPkt(ch, buf, bufCap, type, plen) ||
          type != FXP_ATTRS || getU32(buf + 1) != sid) break;
      uint64_t total = getU64(buf + 9);
      FILE *f = fopen(gJob.localPath, "wb");
      if (!f) break;
      uint64_t reqOff = 0, gotOff = 0;
      uint32_t inflight = 0;
      uint32_t expectIds[8]{};
      uint32_t expectLen[8]{};
      uint32_t head = 0, tail = 0;
      ok = true;
      t0 = millis();
      while (gotOff < total || inflight > 0) {
        while (reqOff < total && inflight < pipe) {
          uint32_t want = (total - reqOff > chunk) ? chunk : uint32_t(total - reqOff);
          uint32_t id = reqId++;
          buf[0] = FXP_READ; putU32(buf + 1, id); putU32(buf + 5, uint32_t(hlen));
          memcpy(buf + 9, handle, hlen);
          putU64(buf + 9 + hlen, reqOff);
          putU32(buf + 17 + hlen, want);
          if (!sendPkt(ch, buf, 21 + hlen)) { ok = false; break; }
          expectIds[tail & 7] = id;
          expectLen[tail & 7] = want;
          ++tail; ++inflight;
          reqOff += want;
        }
        if (!ok) break;
        if (inflight > 0) {
          if (!recvPkt(ch, buf, bufCap, type, plen) || type != FXP_DATA ||
              getU32(buf + 1) != expectIds[head & 7]) { ok = false; break; }
          uint32_t dlen = getU32(buf + 5);
          if (!dlen || dlen > expectLen[head & 7] || plen < 8 + dlen) { ok = false; break; }
          mbedtls_sha256_update(&sha, buf + 9, dlen);
          if (fwrite(buf + 9, 1, dlen, f) != dlen) { ok = false; break; }
          gotOff += dlen;
          ++head; --inflight;
        }
        if ((gotOff & 0xFFFFF) < chunk) { sampleMem(); vTaskDelay(1); }
      }
      fflush(f);
      int fd = fileno(f);
      if (fd >= 0) fsync(fd);
      fclose(f);
      bytes = gotOff;
    }
    // Close remote handle
    buf[0] = FXP_CLOSE; putU32(buf + 1, reqId); putU32(buf + 5, uint32_t(hlen));
    memcpy(buf + 9, handle, hlen);
    uint32_t cid = reqId++;
    if (!sendPkt(ch, buf, 9 + hlen) || !recvPkt(ch, buf, bufCap, type, plen) ||
        type != FXP_STATUS || getU32(buf + 1) != cid || getU32(buf + 5) != FX_OK) ok = false;
  } while (false);

  uint32_t elapsed = millis() - t0;
  uint32_t hwm = uint32_t(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t));
  sampleMem();
  if (ch) { ssh_channel_close(ch); ssh_channel_free(ch); }
  if (s) { ssh_disconnect(s); ssh_free(s); }
  if (buf) free(buf);

  uint8_t dig[32]{};
  mbedtls_sha256_finish(&sha, dig);
  mbedtls_sha256_free(&sha);
  char hex[65]; hexSha(dig, hex);
  double kbps = elapsed ? (double(bytes) / 1024.0) / (double(elapsed) / 1000.0) : 0.0;
  Serial.printf("%s SCP_BENCH dir=%s chunk_kb=%u pipe=%u cipher=%s bytes=%llu elapsed_ms=%u kbps=%.1f "
                "min_heap=%u min_alloc=%u min_psram=%u stack_hwm=%u sha256=%s\n",
                ok ? "OK" : "ERR", gJob.upload ? "up" : "down",
                unsigned(gJob.chunkKB), unsigned(gJob.pipeDepth),
                gJob.upload ? cOut : cIn,
                (unsigned long long)bytes, unsigned(elapsed), kbps,
                unsigned(minHeap), unsigned(minAlloc), unsigned(minPsram), unsigned(hwm), hex);
  gBenchDone.store(true);
  vTaskDelete(nullptr);
}

static char gRemoteCmd[256]{};
static void remoteCmdTask(void *) {
  bool ok = false;
  ssh_session s = openVimerSession();
  if (s) {
    ssh_channel ch = ssh_channel_new(s);
    if (ch && ssh_channel_open_session(ch) == SSH_OK &&
        ssh_channel_request_exec(ch, gRemoteCmd) == SSH_OK) {
      char out[512]{};
      int total = 0;
      while (total < int(sizeof out) - 1) {
        int n = ssh_channel_read_timeout(ch, out + total, sizeof out - 1 - total, 0, 2000);
        if (n <= 0) break;
        total += n;
      }
      out[total] = 0;
      while (total > 0 && (out[total - 1] == '\n' || out[total - 1] == '\r')) out[--total] = 0;
      Serial.printf("OK REMOTE_CMD out=%s\n", out);
      ok = true;
    }
    if (ch) { ssh_channel_close(ch); ssh_channel_free(ch); }
    ssh_disconnect(s); ssh_free(s);
  }
  if (!ok) Serial.println("ERR REMOTE_CMD failed");
  gBenchDone.store(true);
  vTaskDelete(nullptr);
}
} // namespace SftpBench

static void cmdInfo() {
  bool sd = ensureSdMounted();
  uint64_t sdTot = 0, sdFree = 0;
  if (sd) esp_vfs_fat_info(SdMount, &sdTot, &sdFree);
  Serial.printf("OK INFO reset=%d free_heap=%u min_heap=%u max_alloc=%u free_psram=%u loop_hwm=%u "
                "sd=%d sd_tot_mb=%llu sd_free_mb=%llu wifi=%d usb_mounted=%d msc_host=%d usb_local=%d\n",
                int(esp_reset_reason()),
                unsigned(ESP.getFreeHeap()), unsigned(ESP.getMinFreeHeap()),
                unsigned(ESP.getMaxAllocHeap()), unsigned(ESP.getFreePsram()),
                unsigned(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)),
                sd ? 1 : 0, (unsigned long long)(sdTot >> 20), (unsigned long long)(sdFree >> 20),
                WiFi.isConnected() ? 1 : 0, gUsbMounted.load() ? 1 : 0,
                gMscHostOwned.load() ? 1 : 0, gUsbLocalMounted ? 1 : 0);
}

static void handleLine(char *line) {
  while (*line == ' ') ++line;
  size_t n = strlen(line);
  while (n && (line[n - 1] == '\r' || line[n - 1] == '\n' || line[n - 1] == ' ')) line[--n] = 0;
  if (!n) return;

  if (!strcmp(line, "INFO")) { cmdInfo(); return; }
  if (!strcmp(line, "WIFI_UP")) {
    bool ok = NvsCreds::connectSavedWifi();
    Serial.printf("%s WIFI_UP rssi=%d\n", ok ? "OK" : "ERR", ok ? int(WiFi.RSSI()) : 0);
    return;
  }
  if (!strncmp(line, "MSC_INIT ", 9)) { cmdMscInit(uint32_t(atoi(line + 9))); return; }
  if (!strcmp(line, "MSC_HANDOFF")) { cmdMscHandoff(); return; }
  if (!strcmp(line, "MSC_RECLAIM")) { cmdMscReclaim(); return; }
  if (!strcmp(line, "MSC_BOUNDS")) { cmdMscBounds(); return; }
  if (!strncmp(line, "LOCAL_GEN ", 10)) {
    char path[160]{}; unsigned long mb = 0;
    if (sscanf(line + 10, "%159s %lu", path, &mb) == 2)
      cmdLocalGen(path, uint64_t(mb) * 1024ULL * 1024ULL);
    else Serial.println("ERR usage: LOCAL_GEN <path> <sizeMB>");
    return;
  }
  if (!strncmp(line, "LOCAL_SHA ", 10)) { cmdLocalSha(line + 10); return; }
  if (!strncmp(line, "SET_CIPHER ", 11)) {
    const char *c = line + 11;
    if (!strcmp(c, "default")) SftpBench::gCipherPref[0] = 0;
    else strlcpy(SftpBench::gCipherPref, c, sizeof SftpBench::gCipherPref);
    Serial.printf("OK SET_CIPHER pref=%s\n", SftpBench::gCipherPref[0] ? SftpBench::gCipherPref : "default");
    return;
  }
  if (!strncmp(line, "SCP_BENCH ", 10)) {
    char dir[8]{}; unsigned ck = 0, pipe = 0;
    if (sscanf(line + 10, "%7s %u %u %159s %159s", dir, &ck, &pipe, SftpBench::gJob.localPath, SftpBench::gJob.remotePath) == 5) {
      SftpBench::gJob.upload = !strcmp(dir, "up");
      SftpBench::gJob.chunkKB = ck;
      SftpBench::gJob.pipeDepth = pipe;
      SftpBench::gBenchDone.store(false);
      if (xTaskCreatePinnedToCore(SftpBench::benchTask, "i11-scp", 20480, nullptr, 1, nullptr, 1) == pdPASS) {
        while (!SftpBench::gBenchDone.load()) delay(20);
      } else Serial.println("ERR task create");
    } else Serial.println("ERR usage: SCP_BENCH <up|down> <chunkKB> <pipe> <localPath> <remotePath>");
    return;
  }
  if (!strncmp(line, "REMOTE_CMD ", 11)) {
    strlcpy(SftpBench::gRemoteCmd, line + 11, sizeof SftpBench::gRemoteCmd);
    SftpBench::gBenchDone.store(false);
    if (xTaskCreatePinnedToCore(SftpBench::remoteCmdTask, "i11-cmd", 20480, nullptr, 1, nullptr, 1) == pdPASS) {
      while (!SftpBench::gBenchDone.load()) delay(20);
    } else Serial.println("ERR task create");
    return;
  }
  Serial.printf("ERR unknown: %s\n", line);
}

void setup() {
  USB.onEvent(usbEventCb);
  Serial.begin(115200);
  Serial.setDebugOutput(false);
  delay(300);
  ssh_init();
  ensureSdMounted();
  Serial.println("READY Idea11Bench");
}

static char gLine[320];
static size_t gPos = 0;
void loop() {
  while (Serial.available() > 0) {
    int c = Serial.read();
    if (c < 0) break;
    if (c == '\n' || c == '\r') {
      if (gPos) { gLine[gPos] = 0; gPos = 0; handleLine(gLine); }
    } else if (gPos + 1 < sizeof gLine) {
      gLine[gPos++] = char(c);
    }
  }
  delay(5);
}
