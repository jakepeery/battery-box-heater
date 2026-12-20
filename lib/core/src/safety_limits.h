// Safety limits and timings, with the reason for each. No Arduino code here, so
// the logic that uses them can be tested on a PC.
#pragma once
#include <stdint.h>

constexpr float fToC(float f) { return (f - 32.0f) / 1.8f; }
constexpr float cToF(float c) { return c * 1.8f + 32.0f; }
constexpr float fDeltaToC(float f) { return f / 1.8f; }

// The batteries sit directly on the plate, so this stays close to the LiFePO4
// charging limit (113 F).
constexpr float PLATE_MAX_C = fToC(115.0f);
// LiFePO4 charging limit.
constexpr float BATT_HIGH_C = fToC(113.0f);

// Believable range for a probe in this bench. A reading outside it is bad data.
constexpr float PROBE_MIN_C = -40.0f;
constexpr float PROBE_MAX_C = 85.0f;
// A DS18B20 reports exactly this after losing power, before its first conversion.
constexpr float PROBE_POWER_ON_C = 85.0f;

// The largest correction allowed for a probe that reads high or low. Corrected readings
// feed the limits above, so a mistyped offset can't hide a really hot plate.
constexpr float PROBE_OFFSET_MAX_C = fDeltaToC(10.0f);

// A bigger jump than this in one reading needs a second reading to confirm it.
constexpr float SPIKE_SLOW_C = fDeltaToC(10.0f);   // batteries and air
constexpr float SPIKE_PLATE_C = fDeltaToC(20.0f);  // plates change faster

// How long the last good reading may still be used.
constexpr uint32_t STALE_SLOW_MS = 30000;
constexpr uint32_t STALE_PLATE_MS = 15000;

// Good readings in a row needed before a probe is trusted.
constexpr uint8_t GOOD_READS_TO_TRUST = 3;

// Manual output tests. Long enough to record a warm-up curve, and always timed.
constexpr uint32_t TEST_DEFAULT_S = 300;
constexpr uint32_t TEST_MAX_S = 7200;

// A heated plate must rise this much in this time. If it doesn't, its probe is
// loose or assigned to the wrong zone, and the over-temperature check is blind.
// Estimates, to be replaced with measured values.
constexpr float RISE_MIN_C = fDeltaToC(3.0f);
constexpr uint32_t RISE_WINDOW_MS = 15UL * 60UL * 1000UL;
