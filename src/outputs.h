// The switched outputs. The only file that drives their pins.
#pragma once
#include <Arduino.h>

#include "output_test.h"

namespace outputs {

// Call first thing at boot. Everything starts off.
void begin();
// Call every loop: checks safety, then drives the pins.
void update(uint32_t now);

// Returns nullptr on success, or the reason it was refused.
const char* start(uint8_t out, uint32_t seconds, float maxPlateC, uint32_t now);
void stop(uint8_t out);
void stopAll(const char* reason);

bool on(uint8_t out);
bool anyZoneOn();
uint32_t secondsLeft(uint8_t out, uint32_t now);
const char* name(uint8_t out);
uint8_t fromName(const char* name);  // OUT_COUNT if unknown

}  // namespace outputs
