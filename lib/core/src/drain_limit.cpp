#include "drain_limit.h"

#include <math.h>

namespace {
constexpr uint32_t HOUR_MS = 3600000;
constexpr float AH_RESUME_FRACTION = 0.9f;
constexpr float SOC_RESUME_ABOVE = 5.0f;
}  // namespace

void RollingAh::add(float ah, uint32_t elapsedMs) {
  s_.hours[s_.current] += ah;
  s_.msIntoHour += elapsedMs;
  while (s_.msIntoHour >= HOUR_MS) {
    s_.msIntoHour -= HOUR_MS;
    s_.current = (s_.current + 1) % 24;
    s_.hours[s_.current] = 0;
  }
}

float RollingAh::total() const {
  float t = 0;
  for (float h : s_.hours) t += h;
  return t;
}

void RollingAh::restore(const Saved& s) {
  if (s.current >= 24 || s.msIntoHour >= HOUR_MS) return;
  for (float h : s.hours) {
    if (!(h >= 0 && h < 1000)) return;  // also refuses NaN
  }
  s_ = s;
}

void DrainLimit::tick(float ah24, const BatteryLevel& level, const Settings& set) {
  const float limit = set[AH_LIMIT];
  if (limit <= 0) {
    active_[AmpHours] = false;
  } else if (!(ah24 < limit)) {
    active_[AmpHours] = true;
  } else if (ah24 < limit * AH_RESUME_FRACTION || limit > lastAhLimit_) {
    active_[AmpHours] = false;
  }
  lastAhLimit_ = limit;

  // Without a battery reading these two can't be judged, so they don't stop the heat.
  if (!level.voltsKnown) {
    active_[LowVolts] = false;
  } else if (level.volts < set[LOW_VOLTS]) {
    active_[LowVolts] = true;
  } else if (level.volts > set[LOW_VOLTS_OK]) {
    active_[LowVolts] = false;
  }
  if (!level.socKnown || set[MIN_SOC] <= 0) {
    active_[LowCharge] = false;
  } else if (level.soc < set[MIN_SOC]) {
    active_[LowCharge] = true;
  } else if (level.soc >= set[MIN_SOC] + SOC_RESUME_ABOVE) {
    active_[LowCharge] = false;
  }
}

const char* DrainLimit::stopReason() const {
  if (active_[LowVolts]) return "Stopped: battery voltage is low";
  if (active_[LowCharge]) return "Stopped: battery charge is low";
  if (active_[AmpHours]) return "Stopped: the 24 hour heater limit was reached";
  return nullptr;
}
