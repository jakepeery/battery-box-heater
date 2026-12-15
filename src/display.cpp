#include "display.h"

#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include "button.h"
#include "config.h"
#include "control.h"
#include "energy.h"
#include "net.h"
#include "outputs.h"
#include "pins.h"
#include "sensors.h"
#include "shunt.h"

namespace display {

namespace {

constexpr uint8_t OLED_ADDRESS = 0x3C;
constexpr uint32_t REDRAW_MS = 1000;
constexpr uint32_t PAGE_MS = 6000;
Adafruit_SSD1306 oled(128, 64, &Wire, -1);
bool connected = false;
uint32_t lastDrawAt = 0;
volatile uint8_t updatePercent = 0;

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

namespace {

void statusPage(uint32_t now) {
  const net::Info wifi = net::info();
  const bool own = wifi.state == WifiState::ApSetup || wifi.state == WifiState::ApOnly;
  if (own) {
    oled.printf("WiFi: %.15s\n", wifi.apName);
  } else {
    oled.println(wifi.state == WifiState::Connected ? "Trailer WiFi" : "Joining WiFi...");
  }
  if (wifi.state != WifiState::Connecting) oled.printf("http://%s\n", wifi.ip);
  else oled.println();
  if (!wifi.passwordSet) {
    oled.print("\nNEEDS A PASSWORD\nJoin that WiFi and\nopen the address above");
    return;
  }
  oled.printf("Mode: %s\n", config::modeName(config::mode()));
  if (shunt::fresh(now)) {
    oled.printf("%.2fV %+.1fA", shunt::live().volts, control::bankAmps());
    const float soc = shunt::stateOfCharge(now);
    if (!isnan(soc)) oled.printf(" %.0f%%", soc);
    oled.println();
  } else {
    oled.println("Shunt --");
  }
  uint8_t answering = 0;
  for (uint8_t i = 0; i < sensors::count(); i++) answering += sensors::at(i).filter.usable(now);
  oled.printf("%u probes  %.0fAh/24h\n", answering, energy::heaterAh24());
  // The worst active alert, if there is one.
  const Alert* worst = nullptr;
  for (uint8_t i = 0; i < AlertList::MAX; i++) {
    const Alert& a = control::alerts().at(i);
    if (a.kind < AlertKind::Count && a.active && (!worst || a.kind < worst->kind)) worst = &a;
  }
  if (worst) {
    char text[120];
    control::alertText(*worst, text, 64);
    oled.printf("%s%s", isUrgent(worst->kind) ? "!! " : "! ", text);
  } else {
    oled.print("No alerts");
  }
}

void zonesPage(uint32_t now) {
  oled.println("     plate  b1  b2");
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    oled.printf("Z%u%s ", z + 1, outputs::on(z) ? "*" : " ");
    printRole(sensors::PLATE1 + z, now);
    const float target = control::heaters().zone(z).targetF;
    if (target > 0) oled.printf(">%.0f", target);
    oled.setCursor(66, oled.getCursorY());
    printRole(sensors::BATT1 + z * 2, now);
    printRole(sensors::BATT1 + z * 2 + 1, now);
    oled.println();
  }
  oled.print("Air ");
  printRole(sensors::AIR_A, now);
  printRole(sensors::AIR_B, now);
  oled.printf("\nFan1 %s Fan2 %s\n", outputs::on(OUT_FAN1) ? "ON " : "off", outputs::on(OUT_FAN2) ? "ON" : "off");
  oled.print("* = heating now");
}

void updatePage() {
  const uint8_t percent = updatePercent;
  oled.printf("UPDATING  %u%%\n\nDon't turn off power", percent);
  oled.drawRect(0, 40, 128, 12, SSD1306_WHITE);
  oled.fillRect(2, 42, 124 * percent / 100, 8, SSD1306_WHITE);
}

}  // namespace

void poll(uint32_t now) {
  if (!connected || now - lastDrawAt < REDRAW_MS) return;
  lastDrawAt = now;
  oled.clearDisplay();
  oled.setCursor(0, 0);
  if (const char* text = button::message(now)) {
    oled.print(text);
  } else if (control::updating()) {
    updatePage();
  } else if (!net::setupDone() || (now / PAGE_MS) % 2 == 0) {
    statusPage(now);
  } else {
    zonesPage(now);
  }
  oled.display();
}

void setUpdatePercent(uint8_t percent) { updatePercent = percent > 100 ? 100 : percent; }

void showUpdate(uint8_t percent) {
  static uint8_t drawn = 255;
  setUpdatePercent(percent);
  if (!connected || percent / 5 == drawn) return;
  drawn = percent / 5;
  oled.clearDisplay();
  oled.setCursor(0, 0);
  updatePage();
  oled.display();
}

}  // namespace display
