#include "UsbExchange.h"
#include <string.h>

#if defined(ARDUINO_ARCH_ESP32)
#include <Arduino.h>
#include <USB.h>
#include <USBMSC.h>
#include <esp_heap_caps.h>
#include <esp_vfs_fat.h>
#include <diskio_impl.h>
#include <ff.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <atomic>
#include <mutex>

namespace CT::UsbExchange {

static constexpr const char *ImgPath = "/sd/cyberterm/.usb_exchange.img";
static constexpr const char *ImgTmpPath = "/sd/cyberterm/.usb_exchange.tmp";
static constexpr const char *MountPt = "/usb";
static constexpr uint16_t SectorSize = 512;
static constexpr uint32_t DefaultSizeMB = 160;

#if SOC_USB_OTG_SUPPORTED && CONFIG_TINYUSB_MSC_ENABLED
// Constructed before app_main() calls USB.begin() so TinyUSB enumerates CDC+MSC.
// media_present defaults to false until unlocked + Host enumerated + image ready.
static USBMSC sMsc;
#endif

static std::mutex sIoMu;
static int sImgFd = -1;
static uint32_t sImgBlocks = 0;
static uint32_t sSdGen = 0;
static BYTE sPdrv = FF_DRV_NOT_USED;
static FATFS *sFs = nullptr;
static bool sLocalMounted = false;
static State sState = State::Off;

static std::atomic<bool> sHostOwned{false};
static std::atomic<bool> sUsbEnumerated{false};
static std::atomic<bool> sHostEjected{false};
static std::atomic<uint32_t> sBoundsRejected{0};
static std::atomic<uint32_t> sUsbdHwm{UINT32_MAX};
static std::atomic<uint32_t> sLastIoMs{0};
static std::atomic<bool> sInitRunning{false};
static std::atomic<bool> sInitFailed{false};
static std::atomic<uint8_t> sInitPct{0};
static uint32_t sInitTriedGen = UINT32_MAX;

static bool validRange(uint32_t lba, uint32_t offset, uint32_t len) {
  if (!sImgBlocks || sImgFd < 0 || offset >= SectorSize) return false;
  uint64_t start = uint64_t(lba) * SectorSize + offset;
  uint64_t total = uint64_t(sImgBlocks) * SectorSize;
  return start <= total && len <= total - start;
}

static int32_t imgRead(uint32_t lba, uint32_t offset, void *buf, uint32_t len) {
  if (!validRange(lba, offset, len)) {
    sBoundsRejected.fetch_add(1);
    return -1;
  }
  if (!len) return 0;
  std::lock_guard<std::mutex> lk(sIoMu);
  off_t pos = off_t(uint64_t(lba) * SectorSize + offset);
  if (lseek(sImgFd, pos, SEEK_SET) != pos) return -1;
  uint8_t *p = static_cast<uint8_t *>(buf);
  uint32_t done = 0;
  while (done < len) {
    ssize_t r = read(sImgFd, p + done, len - done);
    if (r <= 0) return -1;
    done += uint32_t(r);
  }
  return int32_t(done);
}

static int32_t imgWrite(uint32_t lba, uint32_t offset, const void *buf, uint32_t len) {
  if (!validRange(lba, offset, len)) {
    sBoundsRejected.fetch_add(1);
    return -1;
  }
  if (!len) return 0;
  std::lock_guard<std::mutex> lk(sIoMu);
  off_t pos = off_t(uint64_t(lba) * SectorSize + offset);
  if (lseek(sImgFd, pos, SEEK_SET) != pos) return -1;
  const uint8_t *p = static_cast<const uint8_t *>(buf);
  uint32_t done = 0;
  while (done < len) {
    ssize_t w = write(sImgFd, p + done, len - done);
    if (w <= 0) return -1;
    done += uint32_t(w);
  }
  return int32_t(done);
}

#if SOC_USB_OTG_SUPPORTED && CONFIG_TINYUSB_MSC_ENABLED
static void sampleUsbd() {
  uint32_t hwm = uint32_t(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t));
  if (hwm < sUsbdHwm.load()) sUsbdHwm.store(hwm);
}

static void usbEventCb(void *, esp_event_base_t base, int32_t id, void *) {
  if (base != ARDUINO_USB_EVENTS) return;
  if (id == ARDUINO_USB_STARTED_EVENT) {
    sUsbEnumerated.store(true);
    sHostEjected.store(false);
  } else if (id == ARDUINO_USB_STOPPED_EVENT || id == ARDUINO_USB_SUSPEND_EVENT) {
    sUsbEnumerated.store(false);
  } else if (id == ARDUINO_USB_RESUME_EVENT) {
    sUsbEnumerated.store(true);
  }
}

static int32_t onMscRead(uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize) {
  sampleUsbd();
  if (!sHostOwned.load()) return -1;
  sLastIoMs.store(millis());
  return imgRead(lba, offset, buffer, bufsize);
}

static int32_t onMscWrite(uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize) {
  sampleUsbd();
  if (!sHostOwned.load()) return -1;
  sLastIoMs.store(millis());
  return imgWrite(lba, offset, buffer, bufsize);
}

static bool onMscStartStop(uint8_t, bool start, bool load_eject) {
  sampleUsbd();
  if (!start && load_eject) {
    sHostEjected.store(true);
    sHostOwned.store(false);
    sMsc.mediaPresent(false);
  }
  return true;
}
#endif

static DSTATUS diskInit(BYTE) { return sImgFd >= 0 && !sHostOwned.load() ? 0 : STA_NOINIT; }
static DSTATUS diskStatus(BYTE) { return sImgFd >= 0 && !sHostOwned.load() ? 0 : STA_NOINIT; }
static DRESULT diskRead(BYTE, BYTE *buff, DWORD sector, UINT count) {
  if (sHostOwned.load()) return RES_NOTRDY;
  uint32_t n = uint32_t(count) * SectorSize;
  return imgRead(sector, 0, buff, n) == int32_t(n) ? RES_OK : RES_ERROR;
}
static DRESULT diskWrite(BYTE, const BYTE *buff, DWORD sector, UINT count) {
  if (sHostOwned.load()) return RES_NOTRDY;
  uint32_t n = uint32_t(count) * SectorSize;
  return imgWrite(sector, 0, buff, n) == int32_t(n) ? RES_OK : RES_ERROR;
}
static DRESULT diskIoctl(BYTE, BYTE cmd, void *buff) {
  switch (cmd) {
    case CTRL_SYNC:
      if (sImgFd >= 0) { std::lock_guard<std::mutex> lk(sIoMu); fsync(sImgFd); }
      return RES_OK;
    case GET_SECTOR_COUNT: *static_cast<DWORD *>(buff) = sImgBlocks; return RES_OK;
    case GET_SECTOR_SIZE: *static_cast<WORD *>(buff) = SectorSize; return RES_OK;
    case GET_BLOCK_SIZE: *static_cast<DWORD *>(buff) = 1; return RES_OK;
    default: return RES_PARERR;
  }
}

static void unmountLocal() {
  if (!sLocalMounted) return;
  char drv[4] = {char('0' + sPdrv), ':', 0, 0};
  f_mount(nullptr, drv, 0);
  esp_vfs_fat_unregister_path(MountPt);
  sFs = nullptr;
  ff_diskio_unregister(sPdrv);
  sPdrv = FF_DRV_NOT_USED;
  sLocalMounted = false;
  if (sImgFd >= 0) { std::lock_guard<std::mutex> lk(sIoMu); fsync(sImgFd); }
}

static bool mountLocal(bool allowFormat) {
  if (sLocalMounted) return true;
  if (sImgFd < 0 || !sImgBlocks || sHostOwned.load()) return false;
  if (ff_diskio_get_drive(&sPdrv) != ESP_OK) return false;
  static const ff_diskio_impl_t impl = {
    .init = diskInit, .status = diskStatus,
    .read = diskRead, .write = diskWrite, .ioctl = diskIoctl
  };
  ff_diskio_register(sPdrv, &impl);
  char drv[4] = {char('0' + sPdrv), ':', 0, 0};
  esp_vfs_fat_conf_t conf = { .base_path = MountPt, .fat_drive = drv, .max_files = 4 };
  if (esp_vfs_fat_register_cfg(&conf, &sFs) != ESP_OK) {
    ff_diskio_unregister(sPdrv);
    sPdrv = FF_DRV_NOT_USED;
    return false;
  }
  FRESULT fr = f_mount(sFs, drv, 1);
  if (fr != FR_OK && allowFormat) {
    uint8_t *work = static_cast<uint8_t *>(heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!work) work = static_cast<uint8_t *>(malloc(4096));
    MKFS_PARM opt = { FM_FAT32 | FM_SFD, 0, 0, 0, 0 };
    if (work) {
      fr = f_mkfs(drv, &opt, work, 4096);
      free(work);
      if (fr == FR_OK) {
        fr = f_mount(sFs, drv, 1);
        if (fr == FR_OK) {
          char lbl[24];
          snprintf(lbl, sizeof lbl, "%sCYBERTERM", drv);
          f_setlabel(lbl);
        }
      }
    }
  }
  if (fr != FR_OK) {
    esp_vfs_fat_unregister_path(MountPt);
    sFs = nullptr;
    ff_diskio_unregister(sPdrv);
    sPdrv = FF_DRV_NOT_USED;
    return false;
  }
  sLocalMounted = true;
  return true;
}

static void initImageTask(void *) {
  bool ok = false;
  uint64_t wantBytes = uint64_t(DefaultSizeMB) * 1024ULL * 1024ULL;
  Storage::SpaceInfo sp{};
  if (Storage::statFs(sp) == Storage::Error::Ok && sp.free >= wantBytes + 32ULL * 1024 * 1024) {
    unlink(ImgTmpPath);
    int fd = open(ImgTmpPath, O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (fd >= 0) {
      constexpr size_t ZBuf = 32768;
      uint8_t *zeros = static_cast<uint8_t *>(heap_caps_calloc(1, ZBuf, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (zeros) {
        uint64_t done = 0;
        bool writeOk = true;
        while (done < wantBytes) {
          if (!Storage::isMounted()) { writeOk = false; break; }
          size_t chunk = (wantBytes - done > ZBuf) ? ZBuf : size_t(wantBytes - done);
          if (write(fd, zeros, chunk) != ssize_t(chunk)) { writeOk = false; break; }
          done += chunk;
          sInitPct.store(uint8_t((done * 95ULL) / wantBytes));
          if ((done & 0xFFFFF) == 0) vTaskDelay(1);
        }
        free(zeros);
        if (writeOk && fsync(fd) == 0) {
          // Format FAT32 directly inside the temp image before atomic rename.
          sImgFd = fd;
          sImgBlocks = uint32_t(wantBytes / SectorSize);
          sSdGen = Storage::generation;
          if (mountLocal(true)) {
            unmountLocal();
            sInitPct.store(99);
            close(fd);
            sImgFd = -1;
            sImgBlocks = 0;
            if (rename(ImgTmpPath, ImgPath) == 0) {
              ok = true;
              sInitPct.store(100);
            }
          } else {
            sImgFd = -1;
            sImgBlocks = 0;
            close(fd);
          }
        } else {
          close(fd);
        }
      } else {
        close(fd);
      }
      if (!ok) unlink(ImgTmpPath);
    }
  }
  if (!ok) sInitFailed.store(true);
  sInitRunning.store(false);
  vTaskDelete(nullptr);
}

static bool openExistingImage() {
  if (Storage::ensureMounted() != Storage::Error::Ok) return false;
  if (sImgFd >= 0 && sSdGen == Storage::generation) return true;
  unmountAll();
  struct stat st {};
  if (stat(ImgPath, &st) != 0 || st.st_size < off_t(64ULL * 1024 * 1024) || (st.st_size % SectorSize) != 0)
    return false;
  int fd = open(ImgPath, O_RDWR);
  if (fd < 0) return false;
  sImgFd = fd;
  sImgBlocks = uint32_t(uint64_t(st.st_size) / SectorSize);
  sSdGen = Storage::generation;
  return true;
}

static void withdrawHost() {
  if (!sHostOwned.load()) return;
  sHostOwned.store(false);
#if SOC_USB_OTG_SUPPORTED && CONFIG_TINYUSB_MSC_ENABLED
  sMsc.mediaPresent(false);
#endif
  if (sImgFd >= 0) { std::lock_guard<std::mutex> lk(sIoMu); fsync(sImgFd); }
}

void unmountAll() {
  withdrawHost();
  unmountLocal();
  if (sImgFd >= 0) {
    std::lock_guard<std::mutex> lk(sIoMu);
    close(sImgFd);
    sImgFd = -1;
  }
  sImgBlocks = 0;
  sState = State::Off;
}

void begin() {
#if SOC_USB_OTG_SUPPORTED && CONFIG_TINYUSB_MSC_ENABLED
  USB.onEvent(usbEventCb);
  sMsc.vendorID("CyberTrm");
  sMsc.productID("Exchange Drive");
  sMsc.productRevision("1.0");
  sMsc.onRead(onMscRead);
  sMsc.onWrite(onMscWrite);
  sMsc.onStartStop(onMscStartStop);
  sMsc.isWritable(true);
  sMsc.mediaPresent(false);
#endif
}

void poll(bool locked, bool localBusy) {
  static uint32_t lastCheck = 0;
  uint32_t now = millis();
  if (now - lastCheck < 200) return;
  lastCheck = now;

  // Detect SD card removal / generation change.
  if (sImgFd >= 0 && (!Storage::isMounted() || Storage::generation != sSdGen)) {
    unmountAll();
  }

  if (sInitRunning.load()) {
    sState = State::Initializing;
    return;
  }

  if (locked) {
    if (sHostOwned.load()) withdrawHost();
    sState = State::Locked;
    return;
  }
  if (sState == State::Locked || sState == State::Initializing) {
    sState = sLocalMounted ? State::LocalOwned : State::Off;
  }

  bool enumerated = sUsbEnumerated.load();
#if SOC_USB_OTG_SUPPORTED && CONFIG_TINYUSB_MSC_ENABLED
  enumerated = enumerated || bool(USB);
#endif
  bool hostWant = enumerated && !sHostEjected.load();
  if (sHostOwned.load()) {
    if (!hostWant) {
      withdrawHost();
      sState = mountLocal(false) ? State::LocalOwned : State::Faulted;
    }
    return;
  }

  if (hostWant && !localBusy) {
    if (openExistingImage()) {
      unmountLocal();
      sHostOwned.store(true);
#if SOC_USB_OTG_SUPPORTED && CONFIG_TINYUSB_MSC_ENABLED
      sMsc.begin(sImgBlocks, SectorSize);
      sMsc.mediaPresent(true);
#endif
      sState = State::HostOwned;
    } else if (Storage::ensureMounted() == Storage::Error::Ok &&
               sInitTriedGen != Storage::generation && !sInitFailed.load()) {
      // Auto-initialize isolated FAT32 exchange image in background on fresh SD card.
      struct stat st {};
      if (stat(ImgPath, &st) != 0) {
        sInitTriedGen = Storage::generation;
        sInitPct.store(0);
        sInitRunning.store(true);
        if (xTaskCreatePinnedToCore(initImageTask, "ct-usb-init", 8192, nullptr, 1, nullptr, 1) == pdPASS) {
          sState = State::Initializing;
        } else {
          sInitRunning.store(false);
        }
      }
    }
  } else if (!hostWant && sImgFd >= 0 && !sLocalMounted && sState != State::Faulted) {
    sState = mountLocal(false) ? State::LocalOwned : State::Faulted;
  }
}

Storage::Error ensureLocal() {
  if (sState == State::Locked || sState == State::HostOwned) return Storage::Error::IoError;
  if (!openExistingImage()) return Storage::Error::NoCard;
  if (!mountLocal(false)) { sState = State::Faulted; return Storage::Error::IoError; }
  sState = State::LocalOwned;
  return Storage::Error::Ok;
}

State state() { return sState; }
bool hostOwned() { return sHostOwned.load(); }
bool localReady() { return sState == State::LocalOwned && sLocalMounted; }
bool busyIo() {
  if (!sHostOwned.load()) return false;
  uint32_t last = sLastIoMs.load();
  return last != 0 && uint32_t(millis() - last) < 10000u;
}
uint32_t boundsRejected() { return sBoundsRejected.load(); }
uint32_t usbdStackSpare() { uint32_t v = sUsbdHwm.load(); return v == UINT32_MAX ? 0 : v; }
const char *statusText() {
  static char initBuf[20];
  switch (sState) {
    case State::Initializing:
      snprintf(initBuf, sizeof initBuf, "init %u%%", unsigned(sInitPct.load()));
      return initBuf;
    case State::LocalOwned: return "local";
    case State::HostOwned: return "host";
    case State::Locked: return "locked";
    case State::Faulted: return "fault";
    default: return "off";
  }
}

} // namespace CT::UsbExchange

#else // Desktop simulation

namespace CT::UsbExchange {
static State sState = State::Off;
void begin() {}
void poll(bool locked, bool) { sState = locked ? State::Locked : State::Off; }
State state() { return sState; }
const char *statusText() { return sState == State::Locked ? "locked" : "off"; }
bool hostOwned() { return false; }
bool localReady() { return false; }
bool busyIo() { return false; }
Storage::Error ensureLocal() { return Storage::Error::NoCard; }
void unmountAll() { sState = State::Off; }
uint32_t boundsRejected() { return 0; }
uint32_t usbdStackSpare() { return 0; }
} // namespace CT::UsbExchange

#endif
