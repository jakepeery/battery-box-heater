// The ESP32's BOOT button. A short press stops tests and silences alerts. Holding it
// for 10 s and then pressing it again erases the settings.
#pragma once
#include <Arduino.h>

namespace button {

void begin();
void poll(uint32_t now);  // hold StateLock
// What the display should show instead of its usual pages, or nullptr.
const char* message(uint32_t now);

}  // namespace button
