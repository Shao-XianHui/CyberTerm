#pragma once
#include "FeaturesConfig.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

namespace CT::Features {
enum class Level : uint8_t {
  L0_Core,
  L1_BuiltIn,
  L2_Standard,
  L3_Optional
};

struct Spec {
  const char *name;
  Level level;
  bool enabled;
};

// Single source of truth for compiled feature visibility (:version).
// Fixed order; 3 columns per row fits comfortably within the 50-column display.
inline constexpr Spec list[] = {
  {"tty",      Level::L0_Core,     true},
  {"ssh",      Level::L0_Core,     true},
  {"multissh", Level::L0_Core,     true},
  {"utf8",     Level::L0_Core,     true},
  {"vimode",   Level::L0_Core,     true},
  {"shell",    Level::L1_BuiltIn,  true},
  {"ctfs",     Level::L1_BuiltIn,  true},
  {"sd",       Level::L1_BuiltIn,  true},
  {"backup",   Level::L1_BuiltIn,  true},
  {"ble",      Level::L0_Core,     true},
  {"wifi",     Level::L0_Core,     true},
  {"sntp",     Level::L1_BuiltIn,  true},
  {"ed25519",  Level::L1_BuiltIn,  true},
  {"ping",     Level::L2_Standard, CT_FEATURE_PING != 0},
  {"scp",      Level::L3_Optional, CT_FEATURE_SCP != 0},
  {"sshd",     Level::L3_Optional, CT_FEATURE_SSHD != 0},
  {"tunnel",   Level::L3_Optional, CT_FEATURE_TUNNEL != 0},
};

inline constexpr size_t count = sizeof(list) / sizeof(list[0]);
inline constexpr size_t columns = 3;
inline constexpr size_t rowCount = (count + columns - 1) / columns;

inline void formatRow(size_t row, char *out, size_t outLen) {
  if (!out || !outLen) return;
  out[0] = 0;
  size_t pos = 0;
  for (size_t c = 0; c < columns; ++c) {
    size_t idx = row * columns + c;
    if (idx >= count) break;
    const auto &f = list[idx];
    const char sign = f.enabled ? '+' : '-';
    int n = 0;
    if (c + 1 < columns && idx + 1 < count) {
      n = snprintf(out + pos, outLen - pos, "%c%-10s", sign, f.name);
    } else {
      n = snprintf(out + pos, outLen - pos, "%c%s", sign, f.name);
    }
    if (n <= 0) break;
    size_t adv = size_t(n);
    if (adv >= outLen - pos) {
      pos = outLen - 1;
      break;
    }
    pos += adv;
  }
}
} // namespace CT::Features
