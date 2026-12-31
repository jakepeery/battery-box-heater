#include "firmware.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_ota_ops.h>

#include "control.h"
#include "events.h"
#include "net.h"
#include "version.h"

// The framework would otherwise mark a new firmware good as soon as it starts.
extern "C" bool verifyRollbackLater() { return true; }

namespace firmware {
namespace {

constexpr uint32_t CHECK_EVERY_MS = 10000;
constexpr uint32_t CONNECT_TIMEOUT_MS = 3000;
constexpr uint32_t ANSWER_TIMEOUT_S = 5;

// NVS keys, namespace "firmware".
constexpr char KEY_TRYING[] = "trying";  // the version on trial, until it passes
constexpr char KEY_PREVIOUS[] = "previous";
constexpr char KEY_FAILED[] = "failed";

volatile bool trial = false;  // the check task stops once this is false
bool failing = false;
Info saved;  // previous and failed versions
// Written by the check task, read by the main loop.
volatile uint32_t passedAtMs = 0;  // the last check that passed after the minimum run, 0 if none
const char* volatile waitingFor = "the first check";

void store(const char* key, const char* value) {
  Preferences prefs;
  if (!prefs.begin("firmware", false)) return;
  if (value && value[0]) prefs.putString(key, value);
  else if (prefs.isKey(key)) prefs.remove(key);
}

// Asks this controller's own web server for its status, which covers the network stack and the
// web server's task. That request never leaves the chip, so on the trailer's WiFi the router or
// another device must have answered lately too. Returns why it failed, or nullptr.
const char* check() {
  const net::Info w = net::info();
  const bool wantTrailer = w.network[0] && !w.apOnly;
  if (wantTrailer && w.state != WifiState::Connected) return "the trailer's WiFi";
  if (wantTrailer && !w.working) return "an answer from the router or another device";
  IPAddress ip;
  if (!ip.fromString(w.ip) || ip == IPAddress(0, 0, 0, 0)) return "a WiFi address";

  WiFiClient client;
  if (!client.connect(ip, 80, CONNECT_TIMEOUT_MS)) return "the web server";
  client.setTimeout(ANSWER_TIMEOUT_S);
  client.printf("GET /api/status HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", w.ip);
  const String line = client.readStringUntil('\n');
  client.stop();
  if (!line.startsWith("HTTP/1.1 200")) return "an answer from the web server";
  return nullptr;
}

void checkTask(void*) {
  while (trial) {
    vTaskDelay(pdMS_TO_TICKS(CHECK_EVERY_MS));
    const char* why = check();
    waitingFor = why ? why : "";
    if (!why && millis() >= TRIAL_MIN_RUN_S * 1000) passedAtMs = millis();
  }
  vTaskDelete(nullptr);
}

const char* previousName() { return saved.previous[0] ? saved.previous : "the previous firmware"; }

void pass() {
  const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
  trial = false;
  store(KEY_TRYING, nullptr);
  store(KEY_FAILED, nullptr);
  saved.failed[0] = '\0';
  if (err != ESP_OK) {
    events::add("Firmware %s passed its check, but couldn't be marked good (error %d)", FIRMWARE_VERSION, err);
    return;
  }
  if (saved.previous[0]) {
    events::add("Firmware %s passed its check: WiFi and the web server work. %s stays as the fallback",
                FIRMWARE_VERSION, saved.previous);
  } else {
    events::add("Firmware %s passed its check: WiFi and the web server work", FIRMWARE_VERSION);
  }
}

}  // namespace

void begin() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  trial = running && esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;

  char trying[16] = "";
  {
    Preferences prefs;
    if (prefs.begin("firmware", true)) {
      if (prefs.isKey(KEY_TRYING)) prefs.getString(KEY_TRYING, trying, sizeof trying);
      if (prefs.isKey(KEY_PREVIOUS)) prefs.getString(KEY_PREVIOUS, saved.previous, sizeof saved.previous);
      if (prefs.isKey(KEY_FAILED)) prefs.getString(KEY_FAILED, saved.failed, sizeof saved.failed);
    }
  }

  if (trial) {
    store(KEY_TRYING, FIRMWARE_VERSION);
    events::add("Firmware %s is on trial: it must reach WiFi and answer web requests within %u min, or %s comes back",
                FIRMWARE_VERSION, static_cast<unsigned>(TRIAL_LIMIT_S / 60), previousName());
    xTaskCreate(checkTask, "fwcheck", 4096, nullptr, 1, nullptr);
    return;
  }
  if (trying[0] && strcmp(trying, FIRMWARE_VERSION) != 0) {
    // The firmware on trial restarted before it passed, so the bootloader started this one.
    events::add("Firmware %s didn't pass its check, so %s is running again", trying, FIRMWARE_VERSION);
    strlcpy(saved.failed, trying, sizeof saved.failed);
    saved.previous[0] = '\0';  // the other slot holds the one that failed, so there's no fallback now
    store(KEY_FAILED, saved.failed);
    store(KEY_PREVIOUS, nullptr);
  }
  if (trying[0]) store(KEY_TRYING, nullptr);
}

void poll(uint32_t now) {
  if (!trial || failing || control::updating()) return;
  if (passedAtMs) return pass();
  if (now < TRIAL_LIMIT_S * 1000) return;
  failing = true;
  events::add("Firmware %s failed its check: still waiting for %s after %u min. Going back to %s", FIRMWARE_VERSION,
              const_cast<const char*>(waitingFor), static_cast<unsigned>(TRIAL_LIMIT_S / 60), previousName());
  // A restart while on trial is what makes the bootloader go back.
  control::restartSoon("new firmware failed its check");
}

void updateInstalled() {
  strlcpy(saved.previous, FIRMWARE_VERSION, sizeof saved.previous);
  store(KEY_PREVIOUS, saved.previous);
}

bool otaRunningFlag = false;
void setOtaRunning() { otaRunningFlag = true; }
bool otaRunning() { return otaRunningFlag; }

bool onTrial() { return trial; }

Info info() {
  Info out = saved;
  out.onTrial = trial;
  if (trial) {
    const uint32_t up = millis() / 1000;
    out.secondsLeft = up < TRIAL_LIMIT_S ? TRIAL_LIMIT_S - up : 0;
    out.waitingFor = waitingFor[0] || passedAtMs ? waitingFor : "2 min of running";
  }
  return out;
}

}  // namespace firmware
