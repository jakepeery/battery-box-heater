#include "control.h"

#include <Preferences.h>

#include "config.h"
#include "energy.h"
#include "events.h"
#include "firmware.h"
#include "net.h"
#include "outputs.h"
#include "sensors.h"
#include "templog.h"
#include "wall_clock.h"

namespace control {

namespace {

constexpr uint32_t TICK_MS = 1000;
constexpr uint32_t FAULT_AFTER_MS = 120000;        // a probe silent this long is a fault, not a dropout
constexpr uint32_t FOLLOW_ALERT_AFTER_MS = 60000;  // ignores brief dropouts and startup
constexpr uint32_t STUCK_AFTER_MS = 6UL * 3600000UL;
constexpr uint32_t RESTART_DELAY_MS = 1500;

HeaterControl heaterControl;
FanControl fanControl;
DrainLimit drainLimit;
AlertList alertList;
BuzzerPattern buzzer;

uint32_t lastTickAt = 0;
bool isUpdating = false;
bool restartWanted = false;
bool passwordRestartWanted = false;  // after a password change, once no update is running
bool wipeWanted = false;
bool eraseWanted = false;
uint32_t restartAt = 0;
uint32_t followingSince[ZONE_COUNT] = {};

// For noticing a probe whose reading never changes.
struct Steady {
  uint8_t crc = 0;
  float raw = NAN;
  uint32_t since = 0;
};
Steady steady[sensors::ROLE_COUNT];

void saveAlerts() {
  Alert list[AlertList::MAX];
  for (uint8_t i = 0; i < AlertList::MAX; i++) list[i] = alertList.at(i);
  Preferences prefs;
  if (!prefs.begin("alerts", false)) return;
  prefs.putBytes("list", list, sizeof list);
  prefs.end();
}

void loadAlerts() {
  Alert list[AlertList::MAX];
  Preferences prefs;
  if (!prefs.begin("alerts", false)) return;
  const bool ok = prefs.isKey("list") && prefs.getBytes("list", list, sizeof list) == sizeof list;
  prefs.end();
  if (!ok) return;
  for (const Alert& a : list) {
    alertList.restore(a);
    // These stay in force until they're cleared, so they have to survive a restart.
    if (a.kind == AlertKind::LooseProbe && a.index < 8) heaterControl.setLoose(a.index / 2, true, a.index % 2);
    if (a.index >= ZONE_COUNT) continue;
    if (a.kind == AlertKind::NotHeating) heaterControl.setNotHeating(a.index, true);
    if (a.kind == AlertKind::StuckOn) heaterControl.setStuckOn(a.index, true);
  }
}

void report(AlertKind kind, uint8_t index, bool active) {
  if (alertList.set(kind, index, active, wallclock::now()) != AlertList::Change::Raised) return;
  char text[120];
  alertText(*alertList.find(kind, index), text, sizeof text);
  events::add("%s: %s", isUrgent(kind) ? "URGENT" : "Warning", text);
  saveAlerts();
}

bool usable(const sensors::Probe* p, uint32_t now) { return p && p->filter.usable(now); }

bool silentTooLong(const sensors::Probe* p, uint32_t now) {
  return !p->filter.usable(now) && (p->filter.everRead() ? p->filter.ageMs(now) : now) >= FAULT_AFTER_MS;
}

void checkProbeAlerts(uint32_t now) {
  uint8_t assigned[2] = {}, silent[2] = {};
  for (uint8_t r = 0; r < sensors::ROLE_COUNT; r++) {
    if (const sensors::Probe* p = sensors::forRole(r)) {
      assigned[p->bus]++;
      silent[p->bus] += silentTooLong(p, now);
    }
  }
  bool busLost[2];
  for (uint8_t b = 0; b < 2; b++) {
    busLost[b] = assigned[b] >= 2 && silent[b] == assigned[b];  // one probe alone is just a probe fault
    report(AlertKind::BusLost, b, busLost[b]);
  }
  for (uint8_t r = 0; r < sensors::ROLE_COUNT; r++) {
    const sensors::Probe* p = sensors::forRole(r);
    report(AlertKind::ProbeFault, r, p && silentTooLong(p, now) && !busLost[p->bus]);

    Steady& s = steady[r];
    if (!usable(p, now) || p->rawC != s.raw || p->rom[7] != s.crc) {
      s.since = now;
      s.raw = p ? p->rawC : NAN;
      s.crc = p ? p->rom[7] : 0;
    }
    report(AlertKind::ProbeStuck, r, usable(p, now) && now - s.since >= STUCK_AFTER_MS);
  }
}

void checkAlerts(uint32_t now, const Settings& set) {
  checkProbeAlerts(now);
  for (uint8_t b = 0; b < 8; b++) {
    const sensors::Probe* p = sensors::forRole(sensors::BATT1 + b);
    report(AlertKind::BatteryHot, b, usable(p, now) && cToF(p->filter.value()) > set[BATT_HIGH]);
    const HeaterControl::Zone& z = heaterControl.zone(b / 2);
    report(AlertKind::LooseProbe, b, z.looseProbe && z.looseBattery == b % 2);
  }
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    const HeaterControl::Zone& z = heaterControl.zone(i);
    const sensors::Probe* p = sensors::forRole(sensors::PLATE1 + i);
    report(AlertKind::PlateHot, i, usable(p, now) && (z.plateHigh || !(cToF(p->filter.value()) < set[PLATE_MAX])));
    report(AlertKind::StuckOn, i, z.stuckOn);
    report(AlertKind::NotHeating, i, z.notHeating);
    report(AlertKind::LongRun, i, z.state == ZoneState::Resting);
    report(AlertKind::StayingCold, i, z.stayingCold);
    if (!z.following) followingSince[i] = now;
    report(AlertKind::Following, i, z.following && now - followingSince[i] >= FOLLOW_ALERT_AFTER_MS);
  }
  report(AlertKind::CoolingWeak, 0, fanControl.coolingWeak());
  for (uint8_t r = 0; r < DrainLimit::REASON_COUNT; r++) {
    report(AlertKind::DrainLimit, r, drainLimit.active(static_cast<DrainLimit::Reason>(r)));
  }
}

void tick(uint32_t now, uint32_t elapsed) {
  const Settings& set = config::settings();
  const config::Mode mode = config::mode();

  // Battery voltage and charge aren't known yet: they'll come from the trailer power monitor
  // over WiFi (TODO.md). Unknown means the voltage and charge stops are skipped.
  const BatteryLevel level;
  energy::tick(set[BUS_VOLTS], elapsed, now);
  drainLimit.tick(energy::heaterAh24(), level, set);

  HeaterInputs h;
  FanInputs f;
  sensors::fillZoneTemps(h.zones, now);
  h.heatMode = mode == config::Mode::Auto;
  h.night = nightAt(wallclock::minuteOfDay(), set);
  h.stopAll = isUpdating ? "Stopped for an update" : drainLimit.stopReason();
  f.allowed = mode != config::Mode::AllOff && !isUpdating;
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    h.zoneAuto[z] = config::zoneAuto(z);
    h.padsOn[z] = outputs::on(z);
    for (uint8_t i = 0; i < 2; i++) {
      f.batteryUsable[z * 2 + i] = h.zones[z].batteryUsable[i];
      f.batteryF[z * 2 + i] = cToF(h.zones[z].batteryC[i]);
    }
  }
  for (uint8_t i = 0; i < 2; i++) {
    const sensors::Probe* p = sensors::forRole(sensors::AIR_A + i);
    if (!usable(p, now)) continue;
    h.airUsable[i] = f.airUsable[i] = true;
    h.airC[i] = p->filter.value();
    f.airF[i] = cToF(p->filter.value());
  }
  heaterControl.tick(h, set, now);
  fanControl.tick(f, set, now);
  for (uint8_t z = 0; z < ZONE_COUNT; z++) outputs::setAuto(z, heaterControl.zone(z).on);
  for (uint8_t i = 0; i < 2; i++) outputs::setAuto(OUT_FAN1 + i, fanControl.on(i));

  checkAlerts(now, set);
  templog::tick(now);
}

void finishRestart() {
  outputs::setLockout(true);
  if (wipeWanted) {
    // The temperature log, event log, and energy totals are kept on purpose. "shunt" holds
    // what firmware before 0.2.19 saved.
    for (const char* space : {"cfg", "net", "probes", "shunt", "alerts", "clock", "peers"}) {
      Preferences prefs;
      if (prefs.begin(space, false)) prefs.clear();
      prefs.end();
    }
  } else {
    config::saveNow();
  }
  if (eraseWanted) {
    // Nothing is saved first, so nothing comes back after the erase.
    events::eraseAll();
    // The last 24 hours of heating stays: the drain limit counts it.
    Preferences prefs;
    if (prefs.begin("energy", false) && prefs.isKey("total")) prefs.remove("total");
    prefs.end();
    energy::save24h();
    events::add("History, energy, and events were erased");
  } else {
    energy::save();
    templog::save();
  }
  Serial.println("[Boot] restarting");
  Serial.flush();
  ESP.restart();
}

}  // namespace

void begin() {
  loadAlerts();
  // Nothing has been switched on yet on a controller left in all-off mode, so stay quiet too.
  if (config::mode() != config::Mode::AllOff && !net::wasWifiReboot()) buzzer.chirp(millis());
  lastTickAt = millis();
}

void poll(uint32_t now) {
  if (now - lastTickAt >= TICK_MS) {
    const uint32_t elapsed = now - lastTickAt;
    lastTickAt = now;
    tick(now, elapsed);
  }
  outputs::setAuto(OUT_BUZZER, buzzer.tick(alertList.urgentSounding(), alertList.warningSounding(), now));
  if (passwordRestartWanted && !updating()) {
    passwordRestartWanted = false;
    restartSoon("the device password changed, so PlatformIO updates take the new one");
  }
  if (restartWanted && static_cast<int32_t>(now - restartAt) >= 0) finishRestart();
}

const HeaterControl& heaters() { return heaterControl; }
const FanControl& fans() { return fanControl; }
const DrainLimit& drain() { return drainLimit; }
const AlertList& alerts() { return alertList; }

// Batteries are named by zone and position: 1-1 and 1-2 are on zone 1's plate.
static void batteryName(uint8_t battery, char* out, size_t size) {
  snprintf(out, size, "Battery %u-%u", battery / 2u + 1u, battery % 2u + 1u);
}

void alertText(const Alert& a, char* out, size_t size) {
  const Settings& set = config::settings();
  const uint8_t n = a.index + 1;
  const char* zone = a.index < ZONE_COUNT ? config::zoneName(a.index) : "?";
  char battery[16];
  batteryName(a.index, battery, sizeof battery);
  char probe[16] = "?";
  if (a.index < 4) snprintf(probe, sizeof probe, "Plate %u", n);
  else if (a.index < sensors::AIR_A) batteryName(a.index - sensors::BATT1, probe, sizeof probe);
  else if (a.index < sensors::ROLE_COUNT) snprintf(probe, sizeof probe, "Box %c air", a.index == sensors::AIR_A ? 'A' : 'B');
  switch (a.kind) {
    case AlertKind::BatteryHot: snprintf(out, size, "%s is above %.0f F", battery, set[BATT_HIGH]); break;
    case AlertKind::PlateHot: snprintf(out, size, "%s: the plate reached %.0f F", zone, set[PLATE_MAX]); break;
    case AlertKind::StuckOn:
      snprintf(out, size, "%s: the plate is warming with its heater off. Pull fuse F1%c", zone, a.index < 2 ? 'A' : 'B');
      break;
    case AlertKind::BusLost: snprintf(out, size, "Every probe in box %c stopped answering. Check its cable", 'A' + a.index); break;
    case AlertKind::CoolingWeak: snprintf(out, size, "Box air is still above %.0f F with both fans on", set[AIR_HIGH]); break;
    case AlertKind::ProbeFault: snprintf(out, size, "%s probe stopped answering", probe); break;
    case AlertKind::ProbeStuck: snprintf(out, size, "%s probe hasn't changed in 6 hours", probe); break;
    case AlertKind::LooseProbe: snprintf(out, size, "%s's probe looks loose: it doesn't match the battery beside it", battery); break;
    case AlertKind::NotHeating: snprintf(out, size, "%s: the plate isn't warming. Check its probe, pads, and fuse", zone); break;
    case AlertKind::Following: snprintf(out, size, "%s is following the zone beside it", zone); break;
    case AlertKind::LongRun: snprintf(out, size, "%s is resting after %.0f hours of heating", zone, set[MAX_RUN]); break;
    case AlertKind::DrainLimit:
      if (a.index == DrainLimit::AmpHours) snprintf(out, size, "Heating stopped: %.0f Ah used in 24 hours", set[AH_LIMIT]);
      else if (a.index == DrainLimit::LowVolts) snprintf(out, size, "Heating stopped: batteries below %.1f V", set[LOW_VOLTS]);
      else snprintf(out, size, "Heating stopped: charge below %.0f%%", set[MIN_SOC]);
      break;
    case AlertKind::StayingCold: snprintf(out, size, "%s: a battery is still below %.0f F after heating", zone, set[BATT_LOW]); break;
    case AlertKind::Count: snprintf(out, size, "?"); break;
  }
}

bool silence(const char* id) {
  AlertKind kind;
  uint8_t index;
  if (!alertFromId(id, kind, index) || !alertList.silence(kind, index)) return false;
  saveAlerts();
  events::add("Alert silenced: %s", id);
  return true;
}

bool clear(const char* id) {
  AlertKind kind;
  uint8_t index;
  if (!alertFromId(id, kind, index) || !alertList.clear(kind, index)) return false;
  if (kind == AlertKind::LooseProbe) heaterControl.setLoose(index / 2, false);
  if (kind == AlertKind::NotHeating) heaterControl.setNotHeating(index, false);
  if (kind == AlertKind::StuckOn) heaterControl.setStuckOn(index, false);
  if (kind == AlertKind::ProbeStuck) steady[index].since = millis();
  saveAlerts();
  events::add("Alert cleared: %s", id);
  return true;
}

uint8_t silenceAll() {
  const uint8_t n = alertList.silenceActive();
  if (n) {
    saveAlerts();
    events::add("%u alert(s) silenced", n);
  }
  return n;
}

void setUpdating(bool updating) {
  if (isUpdating == updating) return;
  isUpdating = updating;
  outputs::setLockout(updating);
  net::holdReboot(updating);
  if (updating) {
    config::saveNow();
    energy::save();
    templog::save();
  }
}

bool updating() { return isUpdating; }

void restartSoon(const char* reason) {
  if (restartWanted) return;
  events::add("Restarting: %s", reason);
  restartWanted = true;
  restartAt = millis() + RESTART_DELAY_MS;
}

void passwordChanged(const char* where) {
  events::add("Device password changed %s", where);
  if (!firmware::otaRunning()) return;  // not started yet (first setup, or on trial): it takes the new one
  passwordRestartWanted = true;         // poll() restarts once no update is running
}

void factoryReset(const char* from) {
  outputs::setLockout(true);
  wipeWanted = true;
  restartSoon(from);
}

void eraseHistory(const char* from) {
  eraseWanted = true;
  restartSoon(from);
}

}  // namespace control
