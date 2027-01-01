#pragma once
#include "Board.h"
#include <stdint.h>

namespace CT::Board {
// No verified sample revision yet. These masks describe approval, not wiring.
// In particular the 4.2C SD conflict cannot be resolved by selecting Mono.
enum class Port : uint8_t { Input, Output, Transmit, Receive, Snapshot };
struct Approval {
  const char *board;
  const char *revision;
  uint8_t directions;
  constexpr bool allows(Port port) const {
    return revision && *revision && (directions & (1u<<unsigned(port)));
  }
};
#if CT_RLCD_42C
inline constexpr Approval external{"4.2C",nullptr,0};
#else
inline constexpr Approval external{"Mono",nullptr,0};
#endif
static_assert(external.directions==0,"Physical adapter and revision review required");
}

#if defined(CT_DEVICE_FIXTURE)
#if defined(ARDUINO_ARCH_ESP32) || defined(ARDUINO) || !defined(CT_FAKE_TIME)
#error "External device fixture is restricted to the offline command runner"
#endif
#define CT_EXTERNAL_ENDPOINTS 1
#include <device_fixture.h>
#endif
