#include "outputs.h"

#include "config.h"
#include "events.h"
#include "net.h"
#include "pins.h"
#include "sensors.h"

namespace outputs {

namespace {

const uint8_t PINS[OUT_COUNT] = {PIN_ZONE1, PIN_ZONE2, PIN_ZONE3, PIN_ZONE4, PIN_FAN1, PIN_FAN2, PIN_BUZZER, PIN_SPARE};
const char* const NAMES[OUT_COUNT] = {"z1", "z2", "z3", "z4", "fan1", "fan2", "buzzer", "spare"};
OutputTest tests;
bool autoOn[OUT_COUNT] = {};
bool lockedOut = false;
volatile bool pinOn[OUT_COUNT] = {};

// Nothing may be on until the owner has set a password, or during an update.
bool allowed() { return !lockedOut && net::setupDone(); }

void drivePins() {
  const bool ok = allowed();
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    pinOn[i] = ok && (tests.on(i) || autoOn[i]);
    digitalWrite(PINS[i], pinOn[i] ? HIGH : LOW);
  }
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
    if (const char* why = tests.takeStopReason(i)) events::add("Test of %s ended: %s", NAMES[i], why);
  }
}

const char* start(uint8_t out, uint32_t seconds, float maxPlateC, uint32_t now) {
  if (lockedOut) return "an update is running";
  if (!net::setupDone()) return "set the controller's WiFi password first";
  ZoneTemps zones[ZONE_COUNT];
  sensors::fillZoneTemps(zones, now);
  const float plateMaxC = fToC(config::settings()[PLATE_MAX]);
  const char* refused = tests.start(out, seconds, maxPlateC < plateMaxC ? maxPlateC : plateMaxC, zones, now);
  drivePins();
  if (!refused) events::add("Test of %s started, %u s", NAMES[out], seconds);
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

void setAuto(uint8_t out, bool on) { autoOn[out] = on; }

void setLockout(bool locked) {
  lockedOut = locked;
  if (locked) tests.stopAll("an update started");
  drivePins();
}

bool on(uint8_t out) { return out < OUT_COUNT && pinOn[out]; }

bool anyOn() {
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    if (pinOn[i]) return true;
  }
  return false;
}

bool anyZoneOn() {
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    if (pinOn[z]) return true;
  }
  return false;
}

bool testing(uint8_t out) { return tests.on(out); }

bool anyTest() {
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    if (tests.on(i)) return true;
  }
  return false;
}

uint32_t secondsLeft(uint8_t out, uint32_t now) { return tests.secondsLeft(out, now); }
const char* name(uint8_t out) { return out < OUT_COUNT ? NAMES[out] : "?"; }

uint8_t fromName(const char* n) {
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    if (strcasecmp(n, NAMES[i]) == 0) return i;
  }
  return OUT_COUNT;
}

}  // namespace outputs
