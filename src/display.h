// The OLED. Everything else works without it.
#pragma once
#include <Arduino.h>

namespace display {

void begin();
void poll(uint32_t now);

}  // namespace display
