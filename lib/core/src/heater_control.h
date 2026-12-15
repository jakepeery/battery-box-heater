// Automatic heating for the 4 zones: when to heat, how hot to hold each plate, and
// what to do when a probe can't be trusted. Rules: docs/DESIGN.md, "Control".
#pragma once
#include <stdint.h>

#include "night.h"
#include "output_test.h"
#include "settings.h"

enum class ZoneState : uint8_t { Off, Idle, Heating, Resting, Following, Stopped };

struct HeaterInputs {
  ZoneTemps zones[ZONE_COUNT];
  bool zoneAuto[ZONE_COUNT] = {};
  bool heatMode = false;             // the global mode allows heating
  Night night;
  const char* stopAll = nullptr;     // set while a drain limit or an update stops all heating
  bool padsOn[ZONE_COUNT] = {};      // what the pins are really doing, tests included
  bool airUsable[2] = {};            // box A, box B
  float airC[2] = {};
};

class HeaterControl {
 public:
  struct Zone {
    ZoneState state = ZoneState::Off;
    const char* why = "";   // one line for the owner
    bool on = false;        // pads wanted on
    float targetF = 0;      // plate target, 0 when there isn't one
    bool following = false;
    bool waiting = false;    // cooler than the day limit, left that way until morning
    bool warmingUp = false;  // getting ready for the morning

    // Found problems. The first three stay set until the owner clears the alert.
    bool looseProbe = false;
    uint8_t looseBattery = 0;  // 0 or 1: which one is more likely loose
    bool notHeating = false;
    bool stuckOn = false;
    bool plateHigh = false;
    bool stayingCold = false;
  };

  // Call about once a second.
  void tick(const HeaterInputs& in, const Settings& set, uint32_t now);
  const Zone& zone(uint8_t z) const { return zones_[z]; }

  // Also used at startup to put back problems that hadn't been cleared.
  void setLoose(uint8_t z, bool loose, uint8_t battery = 0);
  void setNotHeating(uint8_t z, bool v) { zones_[z].notHeating = v; }
  void setStuckOn(uint8_t z, bool v);

 private:
  struct Run {
    uint32_t startedAt = 0;
    uint32_t steppedAt = 0;
    uint32_t restStartedAt = 0;
    float startPlateF = 0;
    bool riseChecked = false;
    uint32_t padOnMs = 0;

    bool differing = false;
    uint32_t differSince = 0;

    bool cold = false;
    uint32_t coldSince = 0;

    bool offKnown = false;
    uint32_t offSince = 0;
    bool offWatching = false;
    float offLowF = 0;
    uint32_t offLowAt = 0;

    bool onWatching = false;
    uint32_t onSince = 0;
    float onHighF = 0;
  };

  void checkProbes(uint8_t z, const HeaterInputs& in, const Settings& set, uint32_t now);
  void checkStuckOn(uint8_t z, const HeaterInputs& in, const Settings& set, uint32_t now);
  void checkFalling(uint8_t z, const HeaterInputs& in, uint32_t now, uint32_t elapsed);
  bool ownSensorsOk(uint8_t z, const HeaterInputs& in) const;
  void runOnOwn(uint8_t z, const HeaterInputs& in, const Settings& set, uint32_t now, uint32_t elapsed);
  void follow(uint8_t z, const HeaterInputs& in, const Settings& set);
  void holdPlate(Zone& z, float plateF, const Settings& set);
  static void off(Zone& z, ZoneState s, const char* why);

  Zone zones_[ZONE_COUNT];
  Run runs_[ZONE_COUNT];
  uint32_t lastTickAt_ = 0;
  bool ticked_ = false;
};

const char* zoneStateName(ZoneState s);
