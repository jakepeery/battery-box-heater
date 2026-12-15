// The OLED. Everything else works without it.
#pragma once
#include <Arduino.h>

namespace display {

void begin();
void poll(uint32_t now);

// How far an update has got. Safe to call from any task.
void setUpdatePercent(uint8_t percent);
// The same, drawn right away, for an update that holds up the main loop. Main loop only.
void showUpdate(uint8_t percent);

}  // namespace display
