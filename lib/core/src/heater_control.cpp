#include "heater_control.h"

#include <math.h>

namespace {

// After a zone switches off, its plate needs time to settle before a rise means anything.
constexpr uint32_t OFF_SETTLE_MS = 10UL * 60UL * 1000UL;
// The warming check means nothing if the pads were mostly off because the plate was already warm.
constexpr float RISE_CHECK_MIN_DUTY = 0.8f;
// 3D printers call this thermal runaway protection. If a plate reading falls fast while its pads
// are on, the probe has come loose or the pads have lost power. The plate is heavy, so even a
// sudden 70 F drop in box air cools it too slowly to count (simulated in test_control).
constexpr float FALL_F = 5;             // beyond what FALL_SLOW_F_PER_MIN allows
constexpr float FALL_SLOW_F_PER_MIN = 0.5f;
constexpr uint32_t FALL_MIN_ON_MS = 5UL * 60UL * 1000UL;  // the probe lags behind the plate
// At night, heating stops this far above the night limit.
constexpr float NIGHT_BAND_F = 5;

struct Batteries {
  uint8_t usable = 0;
  float coldestF = NAN;
  float hottestF = NAN;
};

Batteries batteriesOf(const ZoneTemps& t) {
  Batteries b;
  for (uint8_t i = 0; i < 2; i++) {
    if (!t.batteryUsable[i]) continue;
    const float f = cToF(t.batteryC[i]);
    if (!b.usable || f < b.coldestF) b.coldestF = f;
    if (!b.usable || f > b.hottestF) b.hottestF = f;
    b.usable++;
  }
  return b;
}

uint8_t neighborOf(uint8_t z) { return z ^ 1; }  // the other plate in the same box
uint8_t boxOf(uint8_t z) { return z / 2; }

}  // namespace

const char* zoneStateName(ZoneState s) {
  switch (s) {
    case ZoneState::Off: return "off";
    case ZoneState::Idle: return "idle";
    case ZoneState::Heating: return "heating";
    case ZoneState::Resting: return "resting";
    case ZoneState::Following: return "following";
    case ZoneState::Stopped: return "stopped";
  }
  return "?";
}

void HeaterControl::off(Zone& z, ZoneState s, const char* why) {
  z.state = s;
  z.why = why;
  z.on = false;
  z.targetF = 0;
  z.following = false;
}

void HeaterControl::setLoose(uint8_t z, bool loose, uint8_t battery) {
  zones_[z].looseProbe = loose;
  zones_[z].looseBattery = battery;
  runs_[z].differing = false;
}

void HeaterControl::setStuckOn(uint8_t z, bool v) {
  zones_[z].stuckOn = v;
  runs_[z].offWatching = false;
}

bool HeaterControl::ownSensorsOk(uint8_t z, const HeaterInputs& in) const {
  const ZoneTemps& t = in.zones[z];
  return t.plateUsable && (t.batteryUsable[0] || t.batteryUsable[1]) && !zones_[z].looseProbe && !zones_[z].notHeating;
}

// A probe that came off its battery reads closer to the air than its neighbor does.
void HeaterControl::checkProbes(uint8_t z, const HeaterInputs& in, const Settings& set, uint32_t now) {
  const ZoneTemps& t = in.zones[z];
  Run& r = runs_[z];
  const bool apart = t.batteryUsable[0] && t.batteryUsable[1] &&
                     fabsf(cToF(t.batteryC[0]) - cToF(t.batteryC[1])) > set[PROBE_DIFF];
  if (!apart) {
    r.differing = false;
    return;
  }
  if (!r.differing) {
    r.differing = true;
    r.differSince = now;
  }
  if (zones_[z].looseProbe || now - r.differSince < set.minutesMs(PROBE_DIFF_TIME)) return;
  zones_[z].looseProbe = true;
  const uint8_t box = boxOf(z);
  if (in.airUsable[box]) {
    zones_[z].looseBattery =
        fabsf(t.batteryC[1] - in.airC[box]) < fabsf(t.batteryC[0] - in.airC[box]) ? 1 : 0;
  } else {
    // Without an air reading, suspect the colder one.
    zones_[z].looseBattery = t.batteryC[1] < t.batteryC[0] ? 1 : 0;
  }
}

void HeaterControl::checkStuckOn(uint8_t z, const HeaterInputs& in, const Settings& set, uint32_t now) {
  Run& r = runs_[z];
  if (in.padsOn[z]) {
    r.offKnown = r.offWatching = false;
    return;
  }
  if (!r.offKnown) {
    r.offKnown = true;
    r.offSince = now;
  }
  if (!in.zones[z].plateUsable || now - r.offSince < OFF_SETTLE_MS) {
    r.offWatching = false;
    return;
  }
  const float plateF = cToF(in.zones[z].plateC);
  if (!r.offWatching || plateF <= r.offLowF || now - r.offLowAt > set.minutesMs(OFF_WINDOW)) {
    // Check the rise before moving the starting point, so a slow tick can't skip it.
    if (r.offWatching && plateF - r.offLowF > set[OFF_RISE]) zones_[z].stuckOn = true;
    r.offWatching = true;
    r.offLowF = plateF;
    r.offLowAt = now;
  } else if (plateF - r.offLowF > set[OFF_RISE]) {
    zones_[z].stuckOn = true;
  }
}

void HeaterControl::checkFalling(uint8_t z, const HeaterInputs& in, uint32_t now, uint32_t elapsed) {
  Run& r = runs_[z];
  if (!in.padsOn[z] || !in.zones[z].plateUsable || zones_[z].notHeating || !(zones_[z].targetF > 0)) {
    r.onWatching = false;
    return;
  }
  const float plateF = cToF(in.zones[z].plateC);
  if (!r.onWatching) {
    r.onWatching = true;
    r.onSince = now;
    r.onHighF = plateF;
    return;
  }
  r.onHighF = fmaxf(plateF, r.onHighF - FALL_SLOW_F_PER_MIN * elapsed / 60000.0f);
  if (now - r.onSince >= FALL_MIN_ON_MS && r.onHighF - plateF >= FALL_F) zones_[z].notHeating = true;
}

// On below the target, off at the target plus the band, and unchanged in between.
void HeaterControl::holdPlate(Zone& z, float plateF, const Settings& set) {
  if (plateF < z.targetF) {
    z.on = true;
  } else if (!(plateF < z.targetF + set[PLATE_BAND])) {
    z.on = false;
  }
}

void HeaterControl::runOnOwn(uint8_t i, const HeaterInputs& in, const Settings& set, uint32_t now, uint32_t elapsed) {
  Zone& z = zones_[i];
  Run& r = runs_[i];
  const Batteries b = batteriesOf(in.zones[i]);
  const float plateF = cToF(in.zones[i].plateC);

  // Once the warm-up starts it lasts until morning. Otherwise a zone that warms faster than
  // expected would keep stopping and starting.
  if (!in.night.active) {
    z.warmingUp = false;
  } else if (!z.warmingUp && b.coldestF < set[HEAT_ON]) {
    z.warmingUp = (set[HEAT_ON] - b.coldestF) / set[WARM_RATE] * 60 >= in.night.minutesLeft;
  }
  const bool cool = in.night.active && !z.warmingUp;
  const float heatOn = cool ? set[NIGHT_ON] : set[HEAT_ON];
  const float heatOff = cool ? fminf(set[NIGHT_ON] + NIGHT_BAND_F, set[HEAT_OFF]) : set[HEAT_OFF];
  z.waiting = cool && b.coldestF < set[HEAT_ON];
  const char* enough = z.waiting ? "Waiting for morning to warm up" : "Batteries are warm enough";

  if (z.state == ZoneState::Resting) {
    if (now - r.restStartedAt < set.minutesMs(MAX_REST)) return;
    off(z, ZoneState::Idle, "");
  }
  if (z.state != ZoneState::Heating) {
    if (!(b.coldestF < heatOn)) {
      off(z, ZoneState::Idle, enough);
      return;
    }
    off(z, ZoneState::Heating, "");
    z.targetF = set[PLATE_START];
    r.startedAt = r.steppedAt = now;
    r.startPlateF = plateF;
    r.riseChecked = false;
    r.padOnMs = 0;
  }

  if (!(b.coldestF < heatOff)) {
    off(z, ZoneState::Idle, enough);
    return;
  }
  if (now - r.startedAt >= static_cast<uint32_t>(set[MAX_RUN] * 3600000.0f)) {
    off(z, ZoneState::Resting, "Resting after the longest allowed run");
    r.restStartedAt = now;
    return;
  }

  if (in.padsOn[i]) r.padOnMs += elapsed;
  if (!r.riseChecked) {
    const uint32_t window = set.minutesMs(RISE_WINDOW);
    if (plateF - r.startPlateF >= set[RISE_MIN]) {
      r.riseChecked = true;
    } else if (now - r.startedAt >= window) {
      r.riseChecked = true;
      if (r.padOnMs >= window * RISE_CHECK_MIN_DUTY) {
        z.notHeating = true;
        off(z, ZoneState::Stopped, "The plate isn't warming");
        return;
      }
    }
  }

  if (now - r.steppedAt >= set.minutesMs(STEP_INTERVAL)) {
    r.steppedAt = now;
    z.targetF += set[PLATE_STEP];
  }
  if (z.targetF > set[PLATE_CAP]) z.targetF = set[PLATE_CAP];
  holdPlate(z, plateF, set);
  z.why = z.on ? "Warming the plate" : "Plate is at its target";
}

void HeaterControl::follow(uint8_t i, const HeaterInputs& in, const Settings& set) {
  Zone& z = zones_[i];
  const uint8_t n = neighborOf(i);
  const Zone& other = zones_[n];
  const Batteries b = batteriesOf(in.zones[i]);

  if (!in.zoneAuto[n] || !ownSensorsOk(n, in)) {
    off(z, ZoneState::Stopped, "Its probes can't be trusted, and the zone beside it can't be followed");
    return;
  }
  const bool ownPlateOk = in.zones[i].plateUsable && !z.notHeating;
  if (!ownPlateOk && !b.usable) {
    off(z, ZoneState::Stopped, "No working probes on this plate");
    return;
  }
  z.state = ZoneState::Following;
  z.following = true;
  if (other.state != ZoneState::Heating) {
    z.on = false;
    z.targetF = 0;
    z.why = "Following the zone beside it, which isn't heating";
    return;
  }
  z.targetF = other.targetF;
  if (ownPlateOk) {
    holdPlate(z, cToF(in.zones[i].plateC), set);
    z.why = "Following the zone beside it";
  } else {
    // Only the thermal switches limit this plate. Deliberate: docs/DESIGN.md, "follow mode".
    z.on = other.on;
    z.why = "Copying the zone beside it, because the plate probe can't be trusted";
  }
}

void HeaterControl::tick(const HeaterInputs& in, const Settings& set, uint32_t now) {
  const uint32_t elapsed = ticked_ ? now - lastTickAt_ : 0;
  lastTickAt_ = now;
  ticked_ = true;

  bool mayHeat[ZONE_COUNT];
  // Cold batteries are expected at night, until they reach the night limit.
  const float coldF = in.night.active ? fminf(set[BATT_LOW], set[NIGHT_ON] - NIGHT_BAND_F) : set[BATT_LOW];
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    Zone& z = zones_[i];
    const ZoneTemps& t = in.zones[i];
    const Batteries b = batteriesOf(t);
    checkProbes(i, in, set, now);
    checkStuckOn(i, in, set, now);
    checkFalling(i, in, now, elapsed);

    // Too hot stays in force until the plate has cooled below where heating starts.
    const float plateF = cToF(t.plateC);
    if (t.plateUsable) {
      if (!(plateF < set[PLATE_MAX])) z.plateHigh = true;
      else if (plateF < (z.targetF > 0 ? z.targetF : set[PLATE_START]) || plateF < set[PLATE_MAX] - 10) z.plateHigh = false;
    }

    mayHeat[i] = false;
    if (!in.heatMode) {
      off(z, ZoneState::Off, "Heating is turned off");
    } else if (!in.zoneAuto[i]) {
      off(z, ZoneState::Off, "This zone is turned off");
    } else if (in.stopAll) {
      off(z, ZoneState::Stopped, in.stopAll);
    } else if (z.plateHigh) {
      off(z, ZoneState::Stopped, "The plate is too hot");
    } else if (b.usable && !(b.hottestF < set[BATT_STOP])) {
      off(z, ZoneState::Idle, "A battery is at the warm limit");
    } else {
      mayHeat[i] = true;
    }
  }

  // Zones on their own probes go first, so followers copy this tick's decision.
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    if (!mayHeat[i] || !ownSensorsOk(i, in)) continue;
    if (zones_[i].state == ZoneState::Following || zones_[i].state == ZoneState::Stopped) {
      off(zones_[i], ZoneState::Idle, "");
    }
    runOnOwn(i, in, set, now, elapsed);
  }
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    if (mayHeat[i] && ownSensorsOk(i, in)) continue;
    zones_[i].waiting = zones_[i].warmingUp = false;
    if (mayHeat[i]) follow(i, in, set);
  }

  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    Zone& z = zones_[i];
    Run& r = runs_[i];
    const Batteries b = batteriesOf(in.zones[i]);
    const bool heating = z.state == ZoneState::Heating || (z.state == ZoneState::Following && z.targetF > 0);
    if (!heating || !b.usable || !(b.coldestF < coldF)) {
      r.cold = z.stayingCold = false;
      continue;
    }
    if (!r.cold) {
      r.cold = true;
      r.coldSince = now;
    }
    z.stayingCold = now - r.coldSince >= set.minutesMs(BATT_LOW_TIME);
  }
}
