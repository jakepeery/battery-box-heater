#include "config.h"

#include <Preferences.h>

namespace config {

namespace {

constexpr uint32_t SAVE_DELAY_MS = 3000;
const char* const MODE_NAMES[] = {"all-off", "heat-off", "auto"};

Settings current;
Mode currentMode = Mode::AllOff;
bool autoZones[ZONE_COUNT] = {true, true, true, true};
char names[ZONE_COUNT][NAME_SIZE];
bool dirty = false;
uint32_t changedAt = 0;

void changed() {
  dirty = true;
  changedAt = millis();
}

void zoneKey(char* out, const char* prefix, uint8_t z) { snprintf(out, 8, "%s%u", prefix, z + 1); }

}  // namespace

void begin() {
  for (uint8_t z = 0; z < ZONE_COUNT; z++) snprintf(names[z], NAME_SIZE, "Zone %u", z + 1);
  Preferences prefs;
  if (!prefs.begin("cfg", false)) {
    Serial.println("[Config] can't open saved settings, using the defaults");
    return;
  }
  Settings loaded;
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    const Setting s = static_cast<Setting>(i);
    if (!prefs.isKey(SETTINGS[i].key)) continue;
    Settings trial = loaded;
    trial.put(s, prefs.getFloat(SETTINGS[i].key, SETTINGS[i].def));
    const float v = trial[s];
    if (!(SETTINGS[i].zeroIsOff && v == 0) && !(v >= SETTINGS[i].min - 0.001f && v <= SETTINGS[i].max + 0.001f)) {
      Serial.printf("[Config] saved %s is out of range, using its default\n", SETTINGS[i].key);
      continue;
    }
    loaded = trial;
  }
  Setting which;
  if (const char* why = loaded.problem(which)) {
    Serial.printf("[Config] saved settings conflict (%s %s), using all defaults\n", SETTINGS[which].key, why);
    loaded.reset();
  }
  current = loaded;
  const uint8_t m = prefs.getUChar("mode", 0);
  currentMode = m <= static_cast<uint8_t>(Mode::Auto) ? static_cast<Mode>(m) : Mode::AllOff;
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    char key[8];
    zoneKey(key, "zAuto", z);
    autoZones[z] = prefs.getBool(key, true);
    zoneKey(key, "zName", z);
    if (prefs.isKey(key)) prefs.getString(key, names[z], NAME_SIZE);
  }
  prefs.end();
  Serial.printf("[Config] mode: %s\n", modeName(currentMode));
}

void saveNow() {
  if (!dirty) return;
  dirty = false;
  Preferences prefs;
  if (!prefs.begin("cfg", false)) {
    Serial.println("[Config] could not save the settings");
    return;
  }
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    const float v = current[static_cast<Setting>(i)];
    const char* key = SETTINGS[i].key;
    if (v == SETTINGS[i].def) {
      if (prefs.isKey(key)) prefs.remove(key);
    } else if (!prefs.isKey(key) || prefs.getFloat(key) != v) {
      prefs.putFloat(key, v);
    }
  }
  prefs.putUChar("mode", static_cast<uint8_t>(currentMode));
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    char key[8];
    zoneKey(key, "zAuto", z);
    prefs.putBool(key, autoZones[z]);
    zoneKey(key, "zName", z);
    prefs.putString(key, names[z]);
  }
  prefs.end();
  Serial.println("[Config] settings saved");
}

void poll(uint32_t now) {
  if (dirty && now - changedAt >= SAVE_DELAY_MS) saveNow();
}

const Settings& settings() { return current; }
void apply(const Settings& s) {
  current = s;
  changed();
}

Mode mode() { return currentMode; }
void setMode(Mode m) {
  currentMode = m;
  changed();
}
const char* modeName(Mode m) { return MODE_NAMES[static_cast<uint8_t>(m)]; }
bool modeFromName(const char* name, Mode& out) {
  for (uint8_t i = 0; name && i < 3; i++) {
    if (strcmp(name, MODE_NAMES[i]) == 0) {
      out = static_cast<Mode>(i);
      return true;
    }
  }
  return false;
}

bool zoneAuto(uint8_t z) { return autoZones[z]; }
void setZoneAuto(uint8_t z, bool on) {
  autoZones[z] = on;
  changed();
}
const char* zoneName(uint8_t z) { return names[z]; }
bool setZoneName(uint8_t z, const char* name) {
  if (!name || !*name || strlen(name) >= NAME_SIZE) return false;
  for (const char* p = name; *p; p++) {
    if (static_cast<unsigned char>(*p) < ' ') return false;
  }
  strlcpy(names[z], name, NAME_SIZE);
  changed();
  return true;
}

}  // namespace config
