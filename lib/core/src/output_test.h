// Decides which outputs may be on during manual testing. Every test is timed, and
// a heater runs only while its plate probe proves the plate is safe.
#pragma once
#include <stdint.h>

#include "safety_limits.h"

enum Output : uint8_t { OUT_ZONE1, OUT_ZONE2, OUT_ZONE3, OUT_ZONE4, OUT_FAN1, OUT_FAN2, OUT_BUZZER, OUT_SPARE, OUT_COUNT };
constexpr uint8_t ZONE_COUNT = 4;
constexpr bool isZone(uint8_t out) { return out < ZONE_COUNT; }

struct ZoneTemps {
  bool plateUsable = false;
  float plateC = 0;
  bool batteryUsable[2] = {false, false};
  float batteryC[2] = {0, 0};
};

class OutputTest {
 public:
  // Returns nullptr on success, or the reason it was refused.
  // maxPlateC can lower the plate limit for this test, never raise it.
  const char* start(uint8_t out, uint32_t seconds, float maxPlateC, const ZoneTemps zones[ZONE_COUNT], uint32_t now);
  void stop(uint8_t out, const char* reason = "stopped by hand");
  void stopAll(const char* reason);
  // Call every loop. Turns off anything that is finished or no longer safe.
  void tick(const ZoneTemps zones[ZONE_COUNT], uint32_t now);

  bool on(uint8_t out) const { return out < OUT_COUNT && tests_[out].on; }
  bool anyZoneOn() const;
  uint32_t secondsLeft(uint8_t out, uint32_t now) const;
  // Why an output last turned off, reported once. nullptr when nothing is new.
  const char* takeStopReason(uint8_t out);

 private:
  struct Test {
    bool on = false;
    uint32_t startedAt = 0;
    uint32_t durationMs = 0;
    float maxPlateC = PLATE_MAX_C;
    float startPlateC = 0;
    bool riseSeen = false;
    const char* stopReason = nullptr;
  };
  static const char* unsafe(const ZoneTemps& z, float maxPlateC);
  Test tests_[OUT_COUNT];
};
