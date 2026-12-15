// Battery bench temperature controller: bring-up firmware.
//
// For checking the wiring and recording warm-up curves. It reads the probes and the
// battery shunt, and switches outputs by hand from the serial console. There is no
// automatic heating and no WiFi yet. Design: docs/DESIGN.md.
#include <Arduino.h>
#include <esp_system.h>
#include <esp_task_wdt.h>

#include "console.h"
#include "display.h"
#include "outputs.h"
#include "pins.h"
#include "sensors.h"
#include "shunt.h"

constexpr char FIRMWARE_VERSION[] = "0.1.0-bringup";
constexpr uint32_t WATCHDOG_S = 30;

static const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on, or the EN button";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "CRASH";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "WATCHDOG (firmware hung)";
    case ESP_RST_BROWNOUT: return "BROWNOUT (supply voltage dipped)";
    default: return "unknown";
  }
}

static void logBoot() {
  Serial.printf("\n[Boot] battery heater %s, built %s %s\n", FIRMWARE_VERSION, __DATE__, __TIME__);
  Serial.printf("[Boot] restart cause: %s\n", resetReason());
  Serial.printf("[Boot] %s rev %u, %u cores, %u MHz\n", ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(),
                ESP.getCpuFreqMHz());
  Serial.printf("[Boot] flash %u KB, free memory %u bytes, PSRAM %u bytes\n", ESP.getFlashChipSize() / 1024,
                ESP.getFreeHeap(), ESP.getPsramSize());
}

// The BOOT button turns everything off.
static void pollButton(uint32_t now) {
  static bool pressed = false;
  static uint32_t lastCheckAt = 0;
  static uint8_t lowCount = 0;
  if (now - lastCheckAt < 10) return;
  lastCheckAt = now;
  if (digitalRead(PIN_BOOT_BUTTON) == LOW) {
    if (lowCount < 3) lowCount++;
  } else {
    lowCount = 0;
    pressed = false;
  }
  if (lowCount == 3 && !pressed) {
    pressed = true;
    outputs::stopAll("BOOT button");
    Serial.println("[Button] BOOT pressed, everything is off");
  }
}

void setup() {
  outputs::begin();  // first, so nothing can be on while the rest starts
  Serial.begin(115200);
  pinMode(PIN_BOOT_BUTTON, INPUT_PULLUP);
  logBoot();

  esp_task_wdt_init(WATCHDOG_S, true);
  esp_task_wdt_add(nullptr);

  display::begin();
  sensors::begin();
  shunt::begin();
  Serial.println("[Boot] ready, all outputs off. Type: help");
}

void loop() {
  esp_task_wdt_reset();
  // Each call gets the current time, because reading the probes takes a while.
  pollButton(millis());
  sensors::poll(millis());
  outputs::update(millis());
  shunt::poll(millis());
  console::poll(millis());
  display::poll(millis());
  delay(1);
}
