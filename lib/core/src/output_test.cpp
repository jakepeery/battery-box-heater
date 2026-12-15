#include "output_test.h"

const char* OutputTest::unsafe(const ZoneTemps& z, float maxPlateC) {
  if (!z.plateUsable) return "no trusted reading from this zone's plate probe";
  // Written so that NaN counts as unsafe.
  if (!(z.plateC < maxPlateC)) return "plate reached its limit";
  for (uint8_t i = 0; i < 2; i++) {
    if (z.batteryUsable[i] && !(z.batteryC[i] < BATT_HIGH_C)) return "a battery is too hot";
  }
  return nullptr;
}

const char* OutputTest::start(uint8_t out, uint32_t seconds, float maxPlateC, const ZoneTemps zones[ZONE_COUNT],
                              uint32_t now) {
  if (out >= OUT_COUNT) return "no such output";
  if (seconds == 0 || seconds > TEST_MAX_S) return "time must be 1 to 7200 seconds";

  Test next;
  if (isZone(out)) {
    // Written so that NaN falls back to the safe limit.
    next.maxPlateC = maxPlateC < PLATE_MAX_C ? maxPlateC : PLATE_MAX_C;
    if (const char* why = unsafe(zones[out], next.maxPlateC)) return why;
    for (uint8_t z = 0; z < ZONE_COUNT; z++) {
      if (z != out && tests_[z].on) return "another zone is on; test one zone at a time";
    }
    next.startPlateC = zones[out].plateC;
  }
  next.on = true;
  next.startedAt = now;
  next.durationMs = seconds * 1000UL;
  tests_[out] = next;
  return nullptr;
}

void OutputTest::stop(uint8_t out, const char* reason) {
  if (out >= OUT_COUNT || !tests_[out].on) return;
  tests_[out].on = false;
  tests_[out].stopReason = reason;
}

void OutputTest::stopAll(const char* reason) {
  for (uint8_t i = 0; i < OUT_COUNT; i++) stop(i, reason);
}

void OutputTest::tick(const ZoneTemps zones[ZONE_COUNT], uint32_t now) {
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    Test& t = tests_[i];
    if (!t.on) continue;
    const uint32_t elapsed = now - t.startedAt;
    if (isZone(i)) {
      if (const char* why = unsafe(zones[i], t.maxPlateC)) {
        stop(i, why);
        continue;
      }
      if (zones[i].plateC - t.startPlateC >= RISE_MIN_C) t.riseSeen = true;
      if (!t.riseSeen && elapsed >= RISE_WINDOW_MS) {
        stop(i, "plate isn't warming: check its probe, its assignment, and the pads");
        continue;
      }
    }
    if (elapsed >= t.durationMs) stop(i, "time is up");
  }
}

bool OutputTest::anyZoneOn() const {
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    if (tests_[z].on) return true;
  }
  return false;
}

uint32_t OutputTest::secondsLeft(uint8_t out, uint32_t now) const {
  if (!on(out)) return 0;
  const uint32_t elapsed = now - tests_[out].startedAt;
  return elapsed >= tests_[out].durationMs ? 0 : (tests_[out].durationMs - elapsed + 999) / 1000;
}

const char* OutputTest::takeStopReason(uint8_t out) {
  if (out >= OUT_COUNT) return nullptr;
  const char* r = tests_[out].stopReason;
  tests_[out].stopReason = nullptr;
  return r;
}
