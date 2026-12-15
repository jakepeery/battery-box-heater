// How much the heaters have used in the last 24 hours, and whether that or the battery
// level means they must stop. Rules: docs/DESIGN.md, "Battery drain limit".
#pragma once
#include <stdint.h>

#include "settings.h"

// Amp-hours in 24 hourly buckets. Time with the power off isn't counted, so after an
// outage the total can only be too high, never too low.
class RollingAh {
 public:
  struct Saved {
    float hours[24] = {};
    uint8_t current = 0;
    uint32_t msIntoHour = 0;
  };
  void add(float ah, uint32_t elapsedMs);
  float total() const;
  const Saved& saved() const { return s_; }
  void restore(const Saved& s);

 private:
  Saved s_;
};

struct BatteryLevel {
  bool voltsKnown = false;
  float volts = 0;
  bool socKnown = false;
  float soc = 0;
};

class DrainLimit {
 public:
  enum Reason : uint8_t { AmpHours, LowVolts, LowCharge, REASON_COUNT };
  void tick(float ah24, const BatteryLevel& level, const Settings& set);
  bool active(Reason r) const { return active_[r]; }
  // nullptr when heating may run.
  const char* stopReason() const;

 private:
  bool active_[REASON_COUNT] = {};
  float lastAhLimit_ = 0;
};
