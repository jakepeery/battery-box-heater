#include "outputs.h"

#include "pins.h"
#include "sensors.h"

namespace outputs {

namespace {

const uint8_t PINS[OUT_COUNT] = {PIN_ZONE1, PIN_ZONE2, PIN_ZONE3, PIN_ZONE4, PIN_FAN1, PIN_FAN2, PIN_BUZZER, PIN_SPARE};
const char* const NAMES[OUT_COUNT] = {"z1", "z2", "z3", "z4", "fan1", "fan2", "buzzer", "spare"};
OutputTest tests;

void drivePins() {
  for (uint8_t i = 0; i < OUT_COUNT; i++) digitalWrite(PINS[i], tests.on(i) ? HIGH : LOW);
}

}  // namespace

void begin() {
  for (uint8_t pin : PINS) {
    digitalWrite(pin, LOW);  // set the level before enabling the output, so it can't pulse on
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

void update(uint32_t now) {
  ZoneTemps zones[ZONE_COUNT];
  sensors::fillZoneTemps(zones, now);
  tests.tick(zones, now);
  drivePins();
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    if (const char* why = tests.takeStopReason(i)) Serial.printf("[Outputs] %s OFF: %s\n", NAMES[i], why);
  }
}

const char* start(uint8_t out, uint32_t seconds, float maxPlateC, uint32_t now) {
  ZoneTemps zones[ZONE_COUNT];
  sensors::fillZoneTemps(zones, now);
  const char* refused = tests.start(out, seconds, maxPlateC, zones, now);
  drivePins();
  return refused;
}

void stop(uint8_t out) {
  tests.stop(out);
  drivePins();
}

void stopAll(const char* reason) {
  tests.stopAll(reason);
  drivePins();
}

bool on(uint8_t out) { return tests.on(out); }
bool anyZoneOn() { return tests.anyZoneOn(); }
uint32_t secondsLeft(uint8_t out, uint32_t now) { return tests.secondsLeft(out, now); }
const char* name(uint8_t out) { return out < OUT_COUNT ? NAMES[out] : "?"; }

uint8_t fromName(const char* n) {
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    if (strcasecmp(n, NAMES[i]) == 0) return i;
  }
  return OUT_COUNT;
}

}  // namespace outputs
