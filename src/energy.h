// Estimated energy used by the heating system: on-time times each load's current.
// Rules: docs/DESIGN.md, "Power estimate". Hold StateLock to use these.
#pragma once
#include <Arduino.h>

#include "drain_limit.h"

namespace energy {

enum Load : uint8_t { ZONE_1, ZONE_2, ZONE_3, ZONE_4, FANS, BASE, LOAD_COUNT };
const char* loadName(uint8_t load);

struct Use {
  float ah[LOAD_COUNT] = {};
  float wh[LOAD_COUNT] = {};
};
// One hour or one day. `key` is the local hour or day number since 1970, 0 if unused.
struct Record {
  uint32_t key = 0;
  Use use;
};

void begin();
void tick(float volts, uint32_t elapsedMs, uint32_t now);
void save();  // hourly, and before a planned restart
// Only the last 24 hours of heater use, which the drain limit needs. For erasing the history.
void save24h();

float ampsNow(uint8_t load);
float voltsNow();
float heaterAh24();  // all zones, last 24 hours

// The last `days` days including today. 1 is today.
Use lastDays(uint16_t days);
Use yesterday();
void lifetime(double ah[LOAD_COUNT], double wh[LOAD_COUNT]);
void resetLifetime();

// For the history graph: calls back oldest first.
void eachHour(uint16_t hours, std::function<void(const Record&)> fn);  // the last 1 to 48, oldest first
void eachDay(uint16_t days, std::function<void(const Record&)> fn);  // up to 366 days

}  // namespace energy
