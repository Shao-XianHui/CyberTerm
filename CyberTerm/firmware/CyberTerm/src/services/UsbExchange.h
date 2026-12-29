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

// Expose image I/O stats for diagnostics / info.
uint32_t boundsRejected();
uint32_t usbdStackSpare();
} // namespace CT::UsbExchange
