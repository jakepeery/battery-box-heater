// When it's night, for letting the batteries cool while nothing can charge them.
// Rules: docs/DESIGN.md, "Night heating".
#pragma once
#include <stdint.h>

#include "settings.h"

struct Night {
  bool active = false;
  uint16_t minutesLeft = 0;  // until the batteries should be warm
};

// minuteOfDay is local time, or -1 when the clock isn't set. Then it's never night, so the
// batteries stay warm.
Night nightAt(int16_t minuteOfDay, const Settings& set);
