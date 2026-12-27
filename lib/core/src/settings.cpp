#include "settings.h"

#include <math.h>
#include <string.h>

const SettingInfo SETTINGS[SETTING_COUNT] = {
    {"heatOn", "Heating", "Start heating below", "Heating starts when the colder battery on a plate drops below this.", "F", 40, 34, 55, 1, false},
    {"heatOff", "Heating", "Stop heating at", "Heating stops when the colder battery reaches this.", "F", 50, 36, 65, 1, false},
    {"battStop", "Heating", "Warm battery stop", "A zone turns off if either of its batteries reaches this.", "F", 70, 41, 80, 1, false},
    {"plateStart", "Heating", "First plate temperature", "Each heating run starts by holding the plate here.", "F", 75, 60, 90, 1, false},
    {"plateStep", "Heating", "Plate step", "How much to raise the plate each time the batteries need more.", "F", 5, 1, 15, 1, false},
    {"stepInterval", "Heating", "Time between steps", "How long to hold each plate temperature before raising it.", "min", 15, 5, 120, 5, false},
    {"plateCap", "Heating", "Hottest plate target", "The plate target never goes above this.", "F", 105, 60, 108, 1, false},
    {"plateMax", "Heating", "Plate safety limit", "A zone turns off and the alarm sounds if its plate reaches this.", "F", 115, 65, 118, 1, false},
    {"plateBand", "Heating", "Plate hold range", "Pads turn off this far above the target, and back on at the target.", "F", 2, 1, 10, 0.5, false},
    {"maxRun", "Heating", "Longest run", "A zone rests after heating this long without finishing.", "h", 12, 1, 48, 1, false},
    {"maxRest", "Heating", "Rest time", "How long a zone rests after its longest run.", "min", 30, 10, 240, 5, false},

    {"nightHeat", "Night heating", "Let batteries cool at night", "Saves power by keeping the batteries only above the night limit, then warming them for the morning.", "onoff", 0, 0, 1, 1, false},
    {"nightOn", "Night heating", "Night limit", "At night, heating starts below this and stops 5 F above it. Check your battery's lowest discharge temperature.", "F", 20, 10, 40, 1, false},
    {"nightStart", "Night heating", "Night starts at", "About when the sun stops charging the batteries.", "time", 17, 0, 23.99, 0.25, false},
    {"readyBy", "Night heating", "Warm again by", "About when the sun starts charging them. Night ends here.", "time", 8, 0, 23.99, 0.25, false},
    {"warmRate", "Night heating", "Warming speed", "How fast the heaters warm the batteries in an hour. Decides how early the morning warm-up starts. Lower starts earlier.", "F", 4, 1, 15, 0.5, false},

    {"ahLimit", "Drain limit", "Heater use limit", "Heating stops after using this much in 24 hours. 0 turns the limit off.", "Ah", 150, 10, 500, 5, true},
    {"lowVolts", "Drain limit", "Low voltage stop", "Heating stops below this battery voltage. Needs the trailer power monitor, which isn't connected yet, so this is skipped for now.", "V", 12.4, 11.5, 13.4, 0.1, false},
    {"lowVoltsOk", "Drain limit", "Low voltage resume", "Heating may start again above this battery voltage.", "V", 13.0, 11.5, 13.4, 0.1, false},
    {"minSoc", "Drain limit", "Low charge stop", "Heating stops below this state of charge, and resumes 5% above it. 0 turns it off. Needs the trailer power monitor, which isn't connected yet, so this is skipped for now.", "%", 30, 5, 90, 5, true},

    {"fan1On", "Fans", "Fan 1 on above", "Box air temperature that starts the first fan.", "F", 88, 80, 110, 1, false},
    {"fan2On", "Fans", "Fan 2 on above", "Box air temperature that adds the second fan.", "F", 95, 80, 110, 1, false},
    {"fanOff", "Fans", "Fans off below", "Both fans stop once the box air is below this.", "F", 84, 70, 107, 1, false},
    {"fanMinRun", "Fans", "Shortest fan run", "A fan stays on at least this long once it starts.", "min", 2, 0, 30, 1, false},
    {"battFan", "Fans", "Hot battery fans", "Both fans run if any battery is above this.", "F", 100, 85, 110, 1, false},
    {"fanNoAir", "Fans", "Fans without air probes", "If both air probes fail, the fans run while any battery is above this.", "F", 80, 70, 100, 1, false},

    {"battHigh", "Alarms", "Battery too hot", "Urgent alarm. 113 F is the LiFePO4 charging limit.", "F", 113, 100, 113, 1, false},
    {"battLow", "Alarms", "Battery staying cold", "Warns if a battery is still below this while its zone heats.", "F", 35, 25, 50, 1, false},
    {"battLowTime", "Alarms", "Staying cold for", "How long before that warning.", "min", 60, 10, 360, 10, false},
    {"airHigh", "Alarms", "Box air too hot", "Urgent alarm if the air is above this with both fans running.", "F", 110, 100, 130, 1, false},
    {"airHighTime", "Alarms", "Box air hot for", "How long before that alarm.", "min", 10, 2, 60, 1, false},
    {"offRise", "Alarms", "Plate rise while off", "Urgent alarm if a plate warms this much with its pads off: the heater may be stuck on.", "F", 5, 2, 20, 1, false},
    {"offWindow", "Alarms", "Plate rise time", "The time that rise has to happen in.", "min", 15, 5, 60, 5, false},

    {"probeDiff", "Probe checks", "Battery difference", "Two batteries on one plate further apart than this suggests a loose probe.", "F", 10, 5, 30, 1, false},
    {"probeDiffTime", "Probe checks", "Difference lasting", "How long they must differ before it counts.", "min", 30, 5, 240, 5, false},
    {"riseMin", "Probe checks", "Plate must warm by", "A plate that warms less than this at the start of a run isn't heating, or its probe is loose.", "F", 3, 1, 20, 1, false},
    {"riseWindow", "Probe checks", "Plate warming time", "The time that warming has to happen in.", "min", 15, 5, 60, 5, false},

    {"busVolts", "Power estimate", "Assumed voltage", "The battery voltage used to work out power. The heater doesn't measure it.", "V", 13.2, 10, 15, 0.1, false},
    {"z1Ohms", "Power estimate", "Zone 1 resistance", "Both pads together, measured cold.", "ohm", 2.88, 1, 50, 0.01, false},
    {"z2Ohms", "Power estimate", "Zone 2 resistance", "Both pads together, measured cold.", "ohm", 2.88, 1, 50, 0.01, false},
    {"z3Ohms", "Power estimate", "Zone 3 resistance", "Both pads together, measured cold.", "ohm", 2.88, 1, 50, 0.01, false},
    {"z4Ohms", "Power estimate", "Zone 4 resistance", "Both pads together, measured cold.", "ohm", 2.88, 1, 50, 0.01, false},
    {"fan1Amps", "Power estimate", "Fan 1 current", "From the fan's label.", "A", 0.15, 0, 5, 0.01, false},
    {"fan2Amps", "Power estimate", "Fan 2 current", "From the fan's label.", "A", 0.15, 0, 5, 0.01, false},
    {"baseMa", "Power estimate", "Controller current", "What the controller itself uses, all the time.", "mA", 80, 0, 1000, 5, false},

    {"testTime", "Testing", "Manual test time", "How long a test runs unless you choose another time.", "min", 5, 0.5, 30, 0.5, false},
};

void Settings::reset() {
  for (uint8_t i = 0; i < SETTING_COUNT; i++) v_[i] = SETTINGS[i].def;
}

const char* Settings::problem(Setting& which) const {
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    const SettingInfo& s = SETTINGS[i];
    which = static_cast<Setting>(i);
    if (s.zeroIsOff && v_[i] == 0) continue;
    // Written so that NaN fails. The margin allows for rounding in stored values.
    if (!(v_[i] >= s.min - 0.001f && v_[i] <= s.max + 0.001f)) return "is outside the allowed range";
  }
  struct Gap {
    Setting high, low;
    float atLeast;
    const char* why;
  };
  static const Gap GAPS[] = {
      {HEAT_OFF, HEAT_ON, 2, "must be at least 2 F above the start heating temperature"},
      {HEAT_ON, NIGHT_ON, 0, "can't be below the night limit"},
      {BATT_STOP, HEAT_OFF, 5, "must be at least 5 F above the stop heating temperature"},
      {PLATE_CAP, PLATE_START, 0, "can't be below the first plate temperature"},
      {PLATE_MAX, PLATE_CAP, 5, "must be at least 5 F above the hottest plate target"},
      {LOW_VOLTS_OK, LOW_VOLTS, 0.3f, "must be at least 0.3 V above the low voltage stop"},
      {FAN1_ON, FAN_OFF, 3, "must be at least 3 F above the fans off temperature"},
      {FAN2_ON, FAN1_ON, 0, "can't be below the fan 1 temperature"},
  };
  for (const Gap& g : GAPS) {
    which = g.high;
    if (!(v_[g.high] - v_[g.low] >= g.atLeast - 0.001f)) return g.why;
  }
  return nullptr;
}

Setting settingFromKey(const char* key) {
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    if (strcmp(key, SETTINGS[i].key) == 0) return static_cast<Setting>(i);
  }
  return SETTING_COUNT;
}
