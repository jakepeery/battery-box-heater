// Firmware trial after an update. Design: docs/DESIGN.md, "Firmware rollback".
//
// A new firmware starts on trial. It passes once WiFi is up and its own web server answers a
// request, after at least TRIAL_MIN_RUN_S of running. Until then, a restart for any reason
// (a crash, the watchdog, a power cut, or running out of time) makes the bootloader start the
// previous firmware instead. This uses the framework's app rollback, which is on in the
// Arduino ESP32 2.x build (CONFIG_APP_ROLLBACK_ENABLE).
#pragma once
#include <Arduino.h>

namespace firmware {

constexpr uint32_t TRIAL_MIN_RUN_S = 120;  // runs at least this long before it can pass
// Longer than WiFi's 3 min allowance for a network that has worked before (see net.cpp), plus
// time for the web server check to run.
constexpr uint32_t TRIAL_LIMIT_S = 360;

struct Info {
  bool onTrial = false;
  uint16_t secondsLeft = 0;  // only while on trial
  const char* waitingFor = "";  // what the trial is still waiting for, empty once it's all working
  char previous[16] = "";  // the fallback firmware's version, empty if not known
  char failed[16] = "";  // the last firmware that failed its trial, empty if none since
};

// Early in setup(), after events::begin(). Logs a rollback that just happened.
void begin();
// From the main loop, with the state lock held. Passes or fails the trial.
void poll(uint32_t now);
// A firmware update was written, so the running version becomes the fallback.
void updateInstalled();
bool onTrial();
// PlatformIO updates (ArduinoOTA) have started. They take the device password only then.
void setOtaRunning();
bool otaRunning();
Info info();

}  // namespace firmware
