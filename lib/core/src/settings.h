// Every adjustable setting: name, default, allowed range, and the text shown on the
// Settings page. Temperatures are in F, the way they're shown and typed.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum Setting : uint8_t {
  // Heating
  HEAT_ON, HEAT_OFF, BATT_STOP, PLATE_START, PLATE_STEP, STEP_INTERVAL, PLATE_CAP, PLATE_MAX, PLATE_BAND,
  MAX_RUN, MAX_REST,
  // Night heating
  NIGHT_HEAT, NIGHT_ON, NIGHT_START, READY_BY, WARM_RATE,
  // Drain limit
  AH_LIMIT, LOW_VOLTS, LOW_VOLTS_OK, MIN_SOC,
  // Fans
  FAN1_ON, FAN2_ON, FAN_OFF, FAN_MIN_RUN, BATT_FAN, FAN_NO_AIR,
  // Alarms
  BATT_HIGH, BATT_LOW, BATT_LOW_TIME, AIR_HIGH, AIR_HIGH_TIME, OFF_RISE, OFF_WINDOW,
  // Probe checks
  PROBE_DIFF, PROBE_DIFF_TIME, RISE_MIN, RISE_WINDOW,
  // Power estimate
  BUS_VOLTS, ZONE1_OHMS, ZONE2_OHMS, ZONE3_OHMS, ZONE4_OHMS, FAN1_AMPS, FAN2_AMPS, BASE_MA, CHARGE_DIR,
  // Testing
  TEST_TIME,
  SETTING_COUNT
};

struct SettingInfo {
  const char* key;  // 15 characters at most, because it's also the storage name
  const char* group;
  const char* label;
  const char* help;
  const char* unit;  // "onoff" is 0 or 1, and "time" is hours after midnight
  float def;
  float min;
  float max;
  float step;
  bool zeroIsOff;  // 0 is also allowed, and turns the feature off
};

extern const SettingInfo SETTINGS[SETTING_COUNT];

class Settings {
 public:
  Settings() { reset(); }
  void reset();
  float operator[](Setting s) const { return v_[s]; }
  uint32_t minutesMs(Setting s) const { return static_cast<uint32_t>(v_[s] * 60000.0f); }
  // No checks. Call problem() before using the result.
  void put(Setting s, float value) { v_[s] = value; }
  // Checks the ranges, and the settings that depend on each other.
  // Returns nullptr when everything is fine, or why not, with the setting in `which`.
  const char* problem(Setting& which) const;

 private:
  float v_[SETTING_COUNT];
};

// SETTING_COUNT if there's no such setting.
Setting settingFromKey(const char* key);
