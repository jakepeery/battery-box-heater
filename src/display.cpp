#include "display.h"

#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include "outputs.h"
#include "pins.h"
#include "sensors.h"
#include "shunt.h"

namespace display {

namespace {

constexpr uint8_t OLED_ADDRESS = 0x3C;
constexpr uint32_t REDRAW_MS = 1000;
Adafruit_SSD1306 oled(128, 64, &Wire, -1);
bool connected = false;
uint32_t lastDrawAt = 0;

void printRole(uint8_t role, uint32_t now) {
  const sensors::Probe* p = sensors::forRole(role);
  if (p && p->filter.usable(now)) {
    oled.printf("%4.0f", cToF(p->filter.value()));
  } else {
    oled.print("  --");
  }
}

}  // namespace

void begin() {
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.beginTransmission(OLED_ADDRESS);
  if (Wire.endTransmission() != 0 || !oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS, true, false)) {
    Serial.println("[Display] no OLED found, carrying on without it");
    return;
  }
  connected = true;
  Serial.println("[Display] OLED found");
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
}

void poll(uint32_t now) {
  if (!connected || now - lastDrawAt < REDRAW_MS) return;
  lastDrawAt = now;
  oled.clearDisplay();
  oled.setCursor(0, 0);
  oled.println("BRING-UP plate batt");
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    oled.printf("Z%u %s ", z + 1, outputs::on(z) ? "ON " : "off");
    printRole(sensors::PLATE1 + z, now);
    printRole(sensors::BATT1 + z * 2, now);
    printRole(sensors::BATT1 + z * 2 + 1, now);
    oled.println();
  }
  oled.print("Air ");
  printRole(sensors::AIR_A, now);
  printRole(sensors::AIR_B, now);
  oled.println();
  if (shunt::fresh(now)) {
    oled.printf("%.2fV %.1fA\n", shunt::live().volts, shunt::live().amps);
  } else {
    oled.println("Shunt --");
  }
  uint8_t answering = 0;
  for (uint8_t i = 0; i < sensors::count(); i++) answering += sensors::at(i).filter.usable(now);
  oled.printf("%u probes", answering);
  oled.display();
}

}  // namespace display
