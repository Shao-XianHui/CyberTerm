#pragma once
#include "Storage.h"
#include <stddef.h>
#include <stdint.h>

namespace CT::RemoteAuth {

static constexpr const char *OwnerPubPath = "ct-owner.pub";
static constexpr const char *RemoteUser = "ct";
static constexpr size_t MaxPubKeyFileBytes = 1024;
static constexpr uint32_t RecordVersion = 1;

struct HostKey {
  uint32_t version = RecordVersion;
  uint32_t generation = 0;
  char pem[512]{};
  char pub[128]{};
  char finger[56]{};
  bool valid() const;
  ~HostKey();
};

struct UserKey {
  uint32_t version = RecordVersion;
  uint32_t generation = 0;
  char user[16]{};
  char pubB64[128]{};
  char finger[56]{};
  uint8_t active = 0;
  bool valid() const;
  ~UserKey();
};

struct UserKeyPreview {
  bool valid = false;
  bool fromUsb = false;
  char algo[16]{};
  char pubB64[128]{};
  char finger[56]{};
  char sourcePath[Storage::MaxPath]{};
  uint32_t mountGen = 0;
  uint32_t cardSerial = 0;
  uint8_t fileSha256[32]{};
};

// Initialize / reload identity state from dedicated NVS namespace ("ctsshd").
void begin();
bool ready();
bool damaged();

// Host key management (never auto-rebuilt on read error).
bool hasHostKey();
bool hostKeyFingerprint(char *out, size_t cap);
bool readHostKey(HostKey &out);
bool saveHostKey(const char *pem, const char *pub, const char *finger);
bool generateHostKey();
bool eraseHostKey();

// Authorized remote user public key management.
bool hasUserKey();
bool userKeyFingerprint(char *out, size_t cap);
bool readUserKey(UserKey &out);
uint32_t authGeneration();

// Parse a single-line Ed25519 public key file (<= 1 KiB).
bool parseOwnerPubKey(const char *raw, size_t len, UserKeyPreview &out);

// Preview /mnt/sd/ct-owner.pub or any user-specified VFS path (/mnt/sd/..., /home/..., /mnt/usb/...)
// for local user confirmation.
Storage::Error previewUserKeyFromSd(UserKeyPreview &out);
Storage::Error previewUserKeyFromPath(const char *vfsPath, UserKeyPreview &out);

// Commit a previewed key after re-verifying SD medium and file digest.
bool commitUserKey(const UserKeyPreview &preview);

// Direct save (for unit tests / internal staging).
bool saveUserKey(const char *pubB64, const char *finger);

// Revoke user authorization immediately and verify removal from NVS.
bool revokeUserKey();

// Verify exact username, Ed25519 base64 key, and generation.
bool verifyUserKey(const char *user, const char *pubB64, uint32_t expectedGen);

// Clear entire "ctsshd" NVS namespace (called during factory reset).
bool clearAll();

} // namespace CT::RemoteAuth
