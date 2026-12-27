// Pin assignments. Keep in agreement with docs/WIRING.md section 7.
#pragma once
#include <stdint.h>

constexpr uint8_t PIN_ZONE1 = 27;
constexpr uint8_t PIN_ZONE2 = 26;
constexpr uint8_t PIN_ZONE3 = 25;
constexpr uint8_t PIN_ZONE4 = 33;
constexpr uint8_t PIN_FAN1 = 19;
constexpr uint8_t PIN_FAN2 = 18;
constexpr uint8_t PIN_BUZZER = 13;
constexpr uint8_t PIN_SPARE = 23;

constexpr uint8_t PIN_BUS_A = 4;   // box A probes
constexpr uint8_t PIN_BUS_B = 15;  // box B probes

constexpr uint8_t PIN_SDA = 21;
constexpr uint8_t PIN_SCL = 22;

constexpr uint8_t PIN_SHUNT_RX = 16;
constexpr uint8_t PIN_SHUNT_TX = 17;

constexpr uint8_t PIN_BOOT_BUTTON = 0;  // low when pressed
// The DevKit's own blue LED, for the BOOT button's factory reset steps. GPIO 2 is a startup-setting
// pin, so nothing else is wired to it. Driving it once the firmware runs is safe.
constexpr uint8_t PIN_LED = 2;
