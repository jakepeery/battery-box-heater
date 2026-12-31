// Battery bench temperature controller. Design: docs/DESIGN.md.
#include <Arduino.h>
#include <esp_system.h>
#include <esp_task_wdt.h>

#include <ArduinoOTA.h>

#include "button.h"
#include "config.h"
#include "console.h"
#include "control.h"
#include "diag.h"
#include "display.h"
#include "energy.h"
#include "events.h"
#include "firmware.h"
#include "heap_memory.h"
#include "lock.h"
#include "net.h"
#include "peers.h"
#include "outputs.h"
#include "sensors.h"
#include "templog.h"
#include "version.h"
#include "wall_clock.h"
#include "web.h"

constexpr uint32_t WATCHDOG_S = 30;

static const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on, or the EN button";
    case ESP_RST_SW: return net::wasWifiReboot() ? "planned, after a long WiFi outage" : "planned";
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
  Serial.printf("[Boot] %s rev %u, %u cores, %u MHz\n", ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(),
                ESP.getCpuFreqMHz());
  Serial.printf("[Boot] flash %u KB, free memory %u bytes, PSRAM %u bytes\n", ESP.getFlashChipSize() / 1024,
                memory::freeNow(), ESP.getPsramSize());
}

// PlatformIO updates are checked against the device password. The PC's copy is in its untracked
// include/secrets.h (scripts/ota_password.py). ArduinoOTA takes a password only once, before it
// starts, so this starts once setup is done, and a later change applies after a restart.
static bool otaStarted = false;

static void beginOta() {
  otaStarted = true;
  firmware::setOtaRunning();
  ArduinoOTA.setHostname(net::HOSTNAME);
  char password[64];
  net::copyPassword(password, sizeof password);
  ArduinoOTA.setPassword(password);  // kept only as its MD5
  memset(password, 0, sizeof password);
  ArduinoOTA.setMdnsEnabled(false);  // the WiFi code announces the name already
  // Rides out lost packets. It may wait this long 4 times in a row, which must stay under WATCHDOG_S.
  ArduinoOTA.setTimeout(5000);
  ArduinoOTA.setRebootOnSuccess(false);  // restartSoon() saves the logs first
  // Stays false if an update through the web page is already running, so that a refused
  // attempt here can't end that one.
  static bool started = false;
  ArduinoOTA.onStart([] {
    StateLock lock;
    started = true;
    const bool ui = ArduinoOTA.getCommand() == U_SPIFFS;
    if (ui) web::stopPages();
    control::setUpdating(true);
    events::add("%s update started over WiFi", ui ? "Web page" : "Firmware");
  });
  ArduinoOTA.onProgress([](unsigned done, unsigned total) {
    esp_task_wdt_reset();
    display::showUpdate(total ? done * 100ULL / total : 0);
  });
  ArduinoOTA.onEnd([] {
    StateLock lock;
    started = false;
    if (ArduinoOTA.getCommand() == U_FLASH) firmware::updateInstalled();
    control::restartSoon("update finished");
  });
  ArduinoOTA.onError([](ota_error_t error) {
    StateLock lock;
    if (!started) return;
    started = false;
    events::add("Update over WiFi failed, code %u", error);
    control::setUpdating(false);
    web::startPages();
  });
  ArduinoOTA.begin();
}

void setup() {
  outputs::begin();  // first, so nothing can be on while the rest starts
  Serial.setRxBufferSize(2048);  // a busy moment mustn't lose part of a "load" line
  Serial.begin(115200);
  button::begin();
  logBoot();

  esp_task_wdt_init(WATCHDOG_S, true);
  esp_task_wdt_add(nullptr);

  StateLock::begin();
  StateLock lock;  // the other tasks wait until everything is ready
  wallclock::begin();
  events::begin();
  firmware::begin();
  config::begin();
  display::begin();
  sensors::begin();
  energy::begin();
  templog::begin();
  net::begin();
  peers::begin();
  control::begin();
  web::begin();
  events::add("Started %s: %s", FIRMWARE_VERSION, resetReason());
  Serial.println("[Boot] ready. Type: help");
}

void loop() {
  esp_task_wdt_reset();
  {
    StateLock lock;
    const uint32_t started = micros();  // after the lock, so waiting for the web server isn't counted
    // Each call gets the current time, because reading the probes takes a while.
    button::poll(millis());
    sensors::poll(millis());
    control::poll(millis());
    outputs::update(millis());
    console::poll(millis());
    config::poll(millis());
    firmware::poll(millis());
    char note[120];
    while (net::takeNote(note, sizeof note)) events::add("%s", note);
    while (peers::takeNote(note, sizeof note)) events::add("%s", note);
    display::poll(millis());
    diag::loopPass(micros() - started);
  }
  // Holds up this loop during an update, with every output off. Not while a new firmware is on
  // trial: the restart after the update would undo the trial, and the fallback slot would be
  // overwritten before the new firmware has proved itself.
  if (net::setupDone() && !firmware::onTrial()) {
    if (!otaStarted) beginOta();
    ArduinoOTA.handle();
  }
  delay(2);  // lets the web server have its turn
}
