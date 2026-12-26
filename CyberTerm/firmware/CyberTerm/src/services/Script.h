#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../command/Engine.h"
#include "Storage.h"
#include "../../Profiles.h"

namespace CT::Script {
static constexpr size_t MaxFileBytes = 4096;
static constexpr size_t MaxSteps = 16;

struct Step {
  char name[16]{};
  char arg[32]{};
};

struct Plan {
  char path[Storage::MaxPath]{};
  bool isCtrc = false;
  Step steps[MaxSteps]{};
  size_t stepCount = 0;
  bool hasSound = false;
  bool hasLanguage = false;
  I18n::Language lang = I18n::Language::English;
  bool soundOn = false;
  int8_t idle = -1;
  int8_t standby = -1;
  bool hasSsh = false;
  Profiles::Login target{};
  bool valid = false;

  void clear() {
    Profiles::wipe(&target, sizeof target);
    *this = Plan{};
  }
};

// Parse and validate an entire script without executing any command.
// On failure, returns a non-Ok Result with a static/persistent message and leaves plan invalid.
Result check(const char *relPath, const Context &ctx, bool isOnline,
             size_t freePsram, Plan &plan);
const char *lastDetail();
} // namespace CT::Script
