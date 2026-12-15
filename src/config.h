// Saved settings, modes, and zone names. Hold StateLock to use these.
#pragma once
#include <Arduino.h>

#include "output_test.h"
#include "settings.h"

namespace config {

enum class Mode : uint8_t { AllOff, HeatOff, Auto };
constexpr size_t NAME_SIZE = 25;  // 24 characters

void begin();
// Saves changes a few seconds after the last one, so dragging a value writes flash once.
void poll(uint32_t now);
void saveNow();

const Settings& settings();
void apply(const Settings& s);  // check with problem() first

// A new controller starts in AllOff, so nothing runs until the owner turns it on.
Mode mode();
void setMode(Mode m);
const char* modeName(Mode m);
bool modeFromName(const char* name, Mode& out);

bool zoneAuto(uint8_t z);
void setZoneAuto(uint8_t z, bool on);
const char* zoneName(uint8_t z);
bool setZoneName(uint8_t z, const char* name);  // false if it's empty or too long

}  // namespace config
