#pragma once
#include "Storage.h"
#include <stddef.h>
#include <stdint.h>

namespace CT::UsbExchange {
enum class State : uint8_t {
  Off,          // SD absent or insufficient free space
  Initializing, // Background creation & FAT32 format of isolated image
  LocalOwned,   // Mounted locally at /usb (/mnt/usb/), MSC media not present
  HostOwned,    // Unmounted locally, MSC media exposed to USB Host
  Locked,       // PIN locked: MSC withdrawn, local access blocked
  Faulted       // Unrecoverable I/O or mount error; never auto-formats
};

void begin();
void poll(bool locked, bool localBusy);
State state();
const char *statusText();
bool hostOwned();
bool localReady();
bool busyIo();
Storage::Error ensureLocal();
void unmountAll();

// Read-only VFS helpers for /mnt/usb (requires LocalOwned; fails while HostOwned or Locked).
Storage::Error listDir(const char *relDir, Storage::Entry *entries, size_t maxEntries,
                       size_t &outCount, bool &truncated, bool includeHidden = false);
Storage::Error statPath(const char *relPath, bool &isDir, size_t &fileSize);
Storage::Error readBytes(const char *relPath, uint8_t *buf, size_t maxLen, size_t &outRead);

#ifndef ARDUINO_ARCH_ESP32
struct SimState {
  bool ready = false;
  bool hostOwned = false;
  std::map<std::string, std::string> files;
  std::set<std::string> dirs;
};
SimState &sim();
void simReset();
void simPut(const char *relPath, const char *content);
void simMkdir(const char *relDir);
#endif

// Expose image I/O stats for diagnostics / info.
uint32_t boundsRejected();
uint32_t usbdStackSpare();
} // namespace CT::UsbExchange
