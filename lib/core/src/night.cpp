#include "night.h"

#include <math.h>

Night nightAt(int16_t minuteOfDay, const Settings& set) {
  constexpr int16_t DAY = 24 * 60;
  Night n;
  if (set[NIGHT_HEAT] < 0.5f || minuteOfDay < 0 || minuteOfDay >= DAY) return n;
  const int16_t start = lroundf(set[NIGHT_START] * 60) % DAY;
  const int16_t end = lroundf(set[READY_BY] * 60) % DAY;
  const int16_t length = (end - start + DAY) % DAY;
  const int16_t into = (minuteOfDay - start + DAY) % DAY;
  if (into >= length) return n;
  n.active = true;
  n.minutesLeft = length - into;
  return n;
}
