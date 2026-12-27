// Runs everything automatic about once a second: heating, fans, limits, alerts, the
// buzzer, and the logs. Hold StateLock to use these.
#pragma once
#include <Arduino.h>

#include "alerts.h"
#include "drain_limit.h"
#include "fan_control.h"
#include "heater_control.h"

namespace control {

void begin();
void poll(uint32_t now);

const HeaterControl& heaters();
const FanControl& fans();
const DrainLimit& drain();
const AlertList& alerts();

// What the alert says to the owner.
void alertText(const Alert& a, char* out, size_t size);
bool silence(const char* id);
bool clear(const char* id);
uint8_t silenceAll();

// Turns everything off for a firmware update. Ends with a restart, or with false.
void setUpdating(bool updating);
bool updating();
// Saves the logs and restarts a moment later, so a web reply can get out first.
void restartSoon(const char* reason);
// Logs it, and restarts if PlatformIO updates are running: ArduinoOTA takes the password only
// when it starts, so the old one would keep working. Not during an update or a firmware trial.
void passwordChanged(const char* where);
// Erases the settings, probe places, WiFi details, and passwords, then restarts.
void factoryReset(const char* from);
// Erases the temperature log, energy, and events, then restarts. Keeps the settings.
void eraseHistory(const char* from);

}  // namespace control
