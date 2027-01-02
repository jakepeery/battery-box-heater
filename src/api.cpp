#include "api.h"

#include <memory>
#include <new>

#include "config.h"
#include "control.h"
#include "diag.h"
#include "energy.h"
#include "events.h"
#include "firmware.h"
#include "heap_memory.h"
#include "net.h"
#include "peers.h"
#include "outputs.h"
#include "sensors.h"
#include "templog.h"
#include "version.h"
#include "wall_clock.h"

namespace api {

namespace {

constexpr size_t REPLY_SPARE = 8192;     // left free beside a reply, for headers and WiFi
constexpr char NOT_FOUND[] = "There's nothing at that address";

// A template, because turning object["key"] into a JsonVariant doesn't create the key.
template <typename T>
void put(T&& to, float value, uint8_t decimals) {
  if (isnan(value) || isinf(value)) to.set(nullptr);
  else to.set(serialized(String(value, static_cast<unsigned int>(decimals))));
}

void done(AsyncWebServerRequest* r) {
  JsonDocument doc;
  doc["ok"] = true;
  send(r, 200, doc);
}

// ---- status ----

float roleF(uint8_t role, uint32_t now) {
  const sensors::Probe* p = sensors::forRole(role);
  return p && p->filter.usable(now) ? cToF(p->filter.value()) : NAN;
}

const char* wifiStateName(WifiState s) {
  switch (s) {
    case WifiState::Connected: return "connected";
    case WifiState::Connecting: return "connecting";
    case WifiState::ApSetup: return "own";
    case WifiState::ApOnly: return "own-only";
  }
  return "?";
}

void addWifi(JsonObject o) {
  const net::Info w = net::info();
  o["state"] = wifiStateName(w.state);
  o["ip"] = String(w.ip);
  o["network"] = String(w.network);
  o["ownName"] = String(w.apName);
  o["apOnly"] = w.apOnly;
  if (w.state == WifiState::Connected) o["signal"] = w.signal;
  if (w.trying[0]) {
    o["trying"] = String(w.trying);
    o["tryLeft"] = w.tryLeft;
  }
  if (w.lastChange[0]) o["lastChange"] = String(w.lastChange);
  if (w.previous[0]) o["previous"] = String(w.previous);
}

void addAlerts(JsonArray list) {
  for (uint8_t i = 0; i < AlertList::MAX; i++) {
    const Alert& a = control::alerts().at(i);
    if (a.kind >= AlertKind::Count) continue;
    char id[32], text[120];
    alertId(a.kind, a.index, id, sizeof id);
    control::alertText(a, text, sizeof text);
    JsonObject o = list.add<JsonObject>();
    o["id"] = String(id);
    o["text"] = String(text);
    o["urgent"] = isUrgent(a.kind);
    o["active"] = a.active;
    o["silenced"] = a.silenced;
    o["since"] = a.since;
  }
}

void addPowerNow(JsonObject o) {
  float total = 0;
  put(o["volts"], energy::voltsNow(), 2);
  JsonObject amps = o["amps"].to<JsonObject>();
  for (uint8_t i = 0; i < energy::LOAD_COUNT; i++) {
    put(amps[energy::loadName(i)], energy::ampsNow(i), 2);
    total += energy::ampsNow(i);
  }
  put(o["totalAmps"], total, 2);
  put(o["totalWatts"], total * energy::voltsNow(), 1);
  put(o["heaterAh24"], energy::heaterAh24(), 1);
  put(o["ahLimit"], config::settings()[AH_LIMIT], 0);
}

// The fallback firmware and the new firmware's trial. See firmware.h.
void addFirmware(JsonObject o) {
  // String() copies: ArduinoJson keeps a const char array by reference, and f is gone before
  // the reply is sent.
  const firmware::Info f = firmware::info();
  o["previous"] = String(f.previous);  // empty if not known, or if the last update failed
  o["onTrial"] = f.onTrial;
  if (f.onTrial) {
    o["trialSecondsLeft"] = f.secondsLeft;
    o["waitingFor"] = f.waitingFor;
  }
  if (f.failed[0]) o["failed"] = String(f.failed);
}

void getStatus(AsyncWebServerRequest* r) {
  const uint32_t now = millis();
  JsonDocument doc;
  doc["version"] = FIRMWARE_VERSION;
  addFirmware(doc["firmware"].to<JsonObject>());
  doc["uptime"] = now / 1000;
  doc["time"] = wallclock::now();
  doc["mode"] = config::modeName(config::mode());
  doc["updating"] = control::updating();
  addWifi(doc["wifi"].to<JsonObject>());
  peers::addStatus(doc["peers"].to<JsonObject>());

  JsonArray zones = doc["zones"].to<JsonArray>();
  for (uint8_t i = 0; i < ZONE_COUNT; i++) {
    const HeaterControl::Zone& z = control::heaters().zone(i);
    JsonObject o = zones.add<JsonObject>();
    o["name"] = String(config::zoneName(i));
    o["auto"] = config::zoneAuto(i);
    o["state"] = zoneStateName(z.state);
    o["why"] = String(z.why);
    o["on"] = outputs::on(i);
    o["following"] = z.following;
    o["waiting"] = z.waiting;
    o["warmingUp"] = z.warmingUp;
    put(o["targetF"], z.targetF > 0 ? z.targetF : NAN, 0);
    put(o["plateF"], roleF(sensors::PLATE1 + i, now), 1);
    JsonArray b = o["batteriesF"].to<JsonArray>();
    for (uint8_t k = 0; k < 2; k++) put(b.add<JsonVariant>(), roleF(sensors::BATT1 + i * 2 + k, now), 1);
  }
  JsonArray air = doc["airF"].to<JsonArray>();
  put(air.add<JsonVariant>(), roleF(sensors::AIR_A, now), 1);
  put(air.add<JsonVariant>(), roleF(sensors::AIR_B, now), 1);
  doc["fans"]["why"] = String(control::fans().why());
  if (const char* why = control::drain().stopReason()) doc["drainStop"] = String(why);
  addPowerNow(doc["power"].to<JsonObject>());
  addAlerts(doc["alerts"].to<JsonArray>());

  JsonArray outs = doc["outputs"].to<JsonArray>();
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    JsonObject o = outs.add<JsonObject>();
    o["name"] = outputs::name(i);
    o["on"] = outputs::on(i);
    o["testing"] = outputs::testing(i);
    if (outputs::testing(i)) o["secondsLeft"] = outputs::secondsLeft(i, now);
  }
  uint8_t unassigned = 0, empty = 0;
  for (uint8_t i = 0; i < sensors::count(); i++) unassigned += sensors::at(i).role == sensors::UNASSIGNED;
  for (uint8_t i = 0; i < sensors::ROLE_COUNT; i++) empty += sensors::forRole(i) == nullptr;
  doc["probes"]["unassigned"] = unassigned;
  doc["probes"]["emptyPlaces"] = empty;
  doc["freeMemory"] = memory::freeNow();
  doc["lowestMemory"] = memory::lowest();
  doc["logUsedKB"] = events::storageUsed() / 1024;
  doc["logTotalKB"] = events::storageTotal() / 1024;
  send(r, 200, doc);
}

void getDiagnostics(AsyncWebServerRequest* r) {
  const diag::Report d = diag::report();
  JsonDocument doc;
  doc["loopBusy"] = d.loopBusy;
  doc["loopSlowestMs"] = d.loopSlowestMs;
  doc["requests"] = d.requests;
  doc["refused"] = d.refused;
  put(doc["requestMs"], d.requestMs, 1);
  doc["requestSlowestMs"] = d.requestSlowestMs;
  doc["loopStackFree"] = d.loopStackFree;
  doc["webStackFree"] = d.webStackFree;
  doc["memoryTotal"] = memory::total();
  doc["memoryFree"] = memory::freeNow();
  doc["memoryLowest"] = memory::lowest();
  doc["memoryLargestBlock"] = memory::largestBlock();
  const net::Info w = net::info();
  doc["wifiDrops"] = w.drops;
  doc["wifiMoves"] = w.moves;
  doc["accessPoint"] = w.accessPoint;
  send(r, 200, doc);
}

// ---- probes ----

void getSensors(AsyncWebServerRequest* r) {
  const uint32_t now = millis();
  JsonDocument doc;
  JsonArray list = doc["probes"].to<JsonArray>();
  for (uint8_t i = 0; i < sensors::count(); i++) {
    const sensors::Probe& p = sensors::at(i);
    const ProbeFilter::Counts& n = p.filter.counts();
    char rom[17];
    sensors::romToText(p.rom, rom);
    JsonObject o = list.add<JsonObject>();
    o["rom"] = String(rom);
    o["bus"] = p.bus == 0 ? "A" : "B";
    o["role"] = p.role < sensors::ROLE_COUNT ? sensors::roleName(p.role) : "";
    put(o["rawF"], p.hasRaw ? cToF(p.rawC) : NAN, 2);
    put(o["usedF"], p.filter.usable(now) ? cToF(p.filter.value()) : NAN, 1);
    put(o["offsetF"], p.filter.offset() * 1.8f, 1);
    if (p.filter.everRead()) o["age"] = p.filter.ageMs(now) / 1000;
    o["found"] = p.found;
    o["missingPower"] = p.missingPower;
    o["accepted"] = n.accepted;
    o["noReply"] = p.noReply;
    o["corrupt"] = p.corrupt;
    o["jumps"] = n.spikes;
    o["stale"] = n.staleEvents;
    o["lastProblem"] = String(p.lastProblem);
  }
  send(r, 200, doc);
}

// Offsets are kept to a tenth of a degree F.
constexpr float OFFSET_MAX_F = 10;
bool offsetAllowed(float f) { return fabsf(f) <= OFFSET_MAX_F; }  // false for NaN too
float offsetToC(float f) {
  return constrain(fDeltaToC(roundf(f * 10) / 10), -PROBE_OFFSET_MAX_C, PROBE_OFFSET_MAX_C);
}

void putSensor(AsyncWebServerRequest* r, const String& romText, JsonObject body) {
  uint8_t rom[8];
  if (!sensors::romFromText(romText.c_str(), rom)) return fail(r, 404, "That isn't a probe address");
  if (!body["role"].is<const char*>()) return fail(r, 400, "Say which place: {\"role\": \"p1\"}");
  const char* name = body["role"];
  const uint8_t role = *name ? sensors::roleFromName(name) : static_cast<uint8_t>(sensors::UNASSIGNED);
  if (*name && role == sensors::UNASSIGNED) return fail(r, 400, "There's no place with that name");
  if (outputs::anyZoneOn()) return fail(r, 409, "A heater is on. Turn heating off before moving probes");
  for (uint8_t i = 0; i < sensors::count(); i++) {
    if (memcmp(sensors::at(i).rom, rom, 8) != 0) continue;
    if (!sensors::assign(i, role)) return fail(r, 500, "Could not save that");
    events::add("Probe %s is now %s", romText.c_str(), *name ? name : "unassigned");
    return done(r);
  }
  fail(r, 404, "That probe hasn't been found");
}

void putSensorOffset(AsyncWebServerRequest* r, const String& romText, JsonVariant value) {
  uint8_t rom[8];
  if (!sensors::romFromText(romText.c_str(), rom)) return fail(r, 404, "That isn't a probe address");
  const float f = value.is<float>() ? value.as<float>() : NAN;
  if (!offsetAllowed(f)) return fail(r, 400, "The offset must be from -10 to 10 F");
  if (outputs::anyZoneOn()) return fail(r, 409, "A heater is on. Turn heating off before changing an offset");
  for (uint8_t i = 0; i < sensors::count(); i++) {
    if (memcmp(sensors::at(i).rom, rom, 8) != 0) continue;
    if (!sensors::setOffset(rom, offsetToC(f))) return fail(r, 500, "Could not save that");
    events::add("Probe %s offset is now %.1f F", romText.c_str(), f);
    return done(r);
  }
  fail(r, 404, "That probe hasn't been found");
}

void removeSensor(AsyncWebServerRequest* r, const String& romText) {
  uint8_t rom[8];
  if (!sensors::romFromText(romText.c_str(), rom)) return fail(r, 404, "That isn't a probe address");
  if (outputs::anyZoneOn()) return fail(r, 409, "A heater is on. Turn heating off before removing probes");
  for (uint8_t i = 0; i < sensors::count(); i++) {
    const sensors::Probe& p = sensors::at(i);
    if (memcmp(p.rom, rom, 8) != 0) continue;
    if (p.filter.usable(millis())) {
      return fail(r, 409, "That probe is still answering. Unplug it, wait 30 seconds, then remove it");
    }
    const uint8_t role = p.role;
    if (!sensors::remove(i)) return fail(r, 500, "Could not save that");
    events::add("Probe %s removed (was %s)", romText.c_str(),
                role == sensors::UNASSIGNED ? "unassigned" : sensors::roleName(role));
    return done(r);
  }
  fail(r, 404, "That probe hasn't been found");
}

// ---- settings ----

void addZones(JsonArray zones) {
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    JsonObject o = zones.add<JsonObject>();
    o["name"] = String(config::zoneName(z));
    o["auto"] = config::zoneAuto(z);
  }
}

void getConfig(AsyncWebServerRequest* r) {
  JsonDocument doc;
  doc["mode"] = config::modeName(config::mode());
  addZones(doc["zones"].to<JsonArray>());
  JsonArray list = doc["settings"].to<JsonArray>();
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    const SettingInfo& s = SETTINGS[i];
    JsonObject o = list.add<JsonObject>();
    o["key"] = s.key;
    o["group"] = s.group;
    o["label"] = s.label;
    o["help"] = s.help;
    o["unit"] = s.unit;
    put(o["value"], config::settings()[static_cast<Setting>(i)], 2);
    put(o["default"], s.def, 2);
    put(o["min"], s.min, 2);
    put(o["max"], s.max, 2);
    put(o["step"], s.step, 2);
    if (s.zeroIsOff) o["zeroIsOff"] = true;
  }
  send(r, 200, doc);
}

void note(JsonArray list, const char* what, const String& text) {
  JsonObject o = list.add<JsonObject>();
  o["key"] = String(what);
  o["text"] = text;
}

String settingText(const SettingInfo& s, float v) {
  if (strcmp(s.unit, "onoff") == 0) return v < 0.5f ? "off" : "on";
  if (strcmp(s.unit, "time") == 0) {
    const unsigned m = lroundf(v * 60);
    char text[16];
    snprintf(text, sizeof text, "%u:%02u", m / 60, m % 60);
    return text;
  }
  return String(v, 2);
}

// Works out the new settings. Values that can't be used are listed and left as they were.
Settings readSettings(JsonObject from, JsonArray changes, JsonArray problems) {
  Settings next = config::settings();
  for (JsonPair kv : from) {
    const char* key = kv.key().c_str();
    const Setting s = settingFromKey(key);
    if (s == SETTING_COUNT) {
      if (strcmp(key, "chargeDir") == 0) continue;  // the shunt's setting, removed in 0.2.19
      note(problems, key, "isn't a setting in this version");
      continue;
    }
    const SettingInfo& info = SETTINGS[s];
    const float v = kv.value().is<float>() ? kv.value().as<float>() : NAN;
    if (!((info.zeroIsOff && v == 0) || (v >= info.min - 0.001f && v <= info.max + 0.001f))) {
      note(problems, key, String("must be ") + String(info.min, 1) + " to " + String(info.max, 1) + " " + info.unit +
                              (info.zeroIsOff ? ", or 0 for off" : ""));
      continue;
    }
    const float old = config::settings()[s];
    if (fabsf(old - v) < 0.001f) continue;
    next.put(s, v);
    const bool plain = strcmp(info.unit, "onoff") == 0 || strcmp(info.unit, "time") == 0;
    note(changes, key, settingText(info, old) + " to " + settingText(info, v) + (plain ? "" : String(" ") + info.unit));
  }
  Setting which;
  if (const char* why = next.problem(which)) note(problems, SETTINGS[which].key, why);
  return next;
}

void putConfig(AsyncWebServerRequest* r, JsonObject body) {
  JsonDocument result;
  JsonArray changes = result["changes"].to<JsonArray>();
  JsonArray problems = result["problems"].to<JsonArray>();
  const Settings next = readSettings(body["settings"], changes, problems);
  JsonArray names = body["zoneNames"];
  if (!names.isNull()) {
    if (names.size() != ZONE_COUNT) note(problems, "zoneNames", "needs one name for each zone");
    for (JsonVariant n : names) {
      const char* name = n | "";
      if (!*name || strlen(name) >= config::NAME_SIZE) note(problems, "zoneNames", "must be 1 to 24 characters each");
    }
  }
  // All or nothing, so a typo can't leave half a change behind.
  if (problems.size()) {
    result["error"] = "Nothing was changed, because some values can't be used";
    return send(r, 400, result);
  }
  if (changes.size()) config::apply(next);
  for (JsonObject c : changes) {
    events::add("Setting %s changed from %s", c["key"].as<const char*>(), c["text"].as<const char*>());
  }
  uint8_t i = 0;
  for (JsonVariant n : names) {
    const char* name = n.as<const char*>();
    if (strcmp(name, config::zoneName(i)) != 0) config::setZoneName(i, name);
    i++;
  }
  send(r, 200, result);
}

void getBackup(AsyncWebServerRequest* r) {
  JsonDocument doc;
  doc["type"] = "battery-heater-backup";
  doc["version"] = FIRMWARE_VERSION;
  doc["time"] = wallclock::now();
  JsonObject set = doc["settings"].to<JsonObject>();
  for (uint8_t i = 0; i < SETTING_COUNT; i++) {
    put(set[SETTINGS[i].key], config::settings()[static_cast<Setting>(i)], 2);
  }
  addZones(doc["zones"].to<JsonArray>());
  JsonObject places = doc["sensors"].to<JsonObject>();
  for (uint8_t i = 0; i < sensors::ROLE_COUNT; i++) {
    const sensors::Probe* p = sensors::forRole(i);
    if (!p) continue;
    char rom[17];
    sensors::romToText(p->rom, rom);
    places[sensors::roleName(i)] = String(rom);
  }
  JsonObject offsets = doc["probeOffsets"].to<JsonObject>();
  for (uint8_t i = 0; i < sensors::count(); i++) {
    char rom[17];
    sensors::romToText(sensors::at(i).rom, rom);
    put(offsets[String(rom)], sensors::at(i).filter.offset() * 1.8f, 1);
  }
  JsonObject devices = doc["peers"].to<JsonObject>();
  devices["power"] = String(peers::read(peers::Power).address);
  devices["solar"] = String(peers::read(peers::Solar).address);
  send(r, 200, doc);
}

void restoreZones(JsonArray zones, bool apply, JsonArray changes, JsonArray problems) {
  uint8_t i = 0;
  for (JsonObject z : zones) {
    if (i >= ZONE_COUNT) break;
    const char* name = z["name"] | "";
    const bool isAuto = z["auto"] | true;
    const String old = config::zoneName(i);
    if (!*name || strlen(name) >= config::NAME_SIZE) {
      note(problems, "zones", "a zone name must be 1 to 24 characters");
    } else if (old != name) {
      note(changes, "zones", old + " renamed to " + name);
      if (apply) config::setZoneName(i, name);
    }
    if (isAuto != config::zoneAuto(i)) {
      note(changes, "zones", old + (isAuto ? " set to automatic" : " turned off"));
      if (apply) config::setZoneAuto(i, isAuto);
    }
    i++;
  }
}

void restoreOffsets(JsonObject offsets, bool apply, JsonArray changes, JsonArray problems) {
  for (JsonPair kv : offsets) {
    const char* address = kv.key().c_str();
    uint8_t rom[8];
    const float f = kv.value().is<float>() ? kv.value().as<float>() : NAN;
    if (!sensors::romFromText(address, rom) || !offsetAllowed(f)) {
      note(problems, address, "isn't a valid probe offset");
      continue;
    }
    if (fabsf(sensors::savedOffset(rom) - offsetToC(f)) < 0.01f) continue;
    note(changes, address, String("offset set to ") + String(f, 1) + " F");
    if (apply && !sensors::setOffset(rom, offsetToC(f))) note(problems, address, "offset could not be saved");
  }
}

void restoreSensors(JsonObject places, bool apply, JsonArray changes, JsonArray problems) {
  for (JsonPair kv : places) {
    const char* place = kv.key().c_str();
    const uint8_t role = sensors::roleFromName(place);
    uint8_t rom[8];
    if (role == sensors::UNASSIGNED || !sensors::romFromText(kv.value() | "", rom)) {
      note(problems, place, "isn't a valid probe entry");
      continue;
    }
    const sensors::Probe* p = sensors::forRole(role);
    if (p && memcmp(p->rom, rom, 8) == 0) continue;
    note(changes, place, String("set to probe ") + kv.value().as<const char*>());
    if (apply && !sensors::assignRom(rom, role)) note(problems, place, "could not be saved");
  }
}

void postRestore(AsyncWebServerRequest* r, JsonObject body) {
  JsonDocument result;
  const int code = restore(body["backup"], body["apply"] | false, result);
  send(r, code, result);
}

void postMode(AsyncWebServerRequest* r, JsonObject body) {
  config::Mode m;
  if (!config::modeFromName(body["mode"], m)) return fail(r, 400, "The mode must be auto, heat-off, or all-off");
  if (m != config::mode()) {
    config::setMode(m);
    events::add("Mode changed to %s", config::modeName(m));
  }
  done(r);
}

void postZoneMode(AsyncWebServerRequest* r, const String& number, JsonObject body) {
  const int z = number.toInt() - 1;
  const char* mode = body["mode"] | "";
  const bool isAuto = strcmp(mode, "auto") == 0;
  if (z < 0 || z >= ZONE_COUNT) return fail(r, 404, "There's no zone with that number");
  if (!isAuto && strcmp(mode, "off") != 0) return fail(r, 400, "The mode must be auto or off");
  if (isAuto != config::zoneAuto(z)) {
    config::setZoneAuto(z, isAuto);
    events::add("%s set to %s", config::zoneName(z), isAuto ? "automatic" : "off");
  }
  done(r);
}

void postTest(AsyncWebServerRequest* r, const String& name, JsonObject body) {
  const uint8_t out = outputs::fromName(name.c_str());
  if (out == OUT_COUNT) return fail(r, 404, "There's no output with that name");
  if (!body["on"].is<bool>()) return fail(r, 400, "Say whether to turn it on: {\"on\": true}");
  if (!body["on"].as<bool>()) {
    outputs::stop(out);
    return done(r);
  }
  uint32_t seconds = static_cast<uint32_t>(config::settings()[TEST_TIME] * 60);
  if (!body["seconds"].isNull()) seconds = body["seconds"] | 0u;  // a bad value becomes 0, which is refused
  const float maxPlateF = body["maxPlateF"].isNull() ? 115.0f : body["maxPlateF"] | 0.0f;
  if (!(maxPlateF >= 40 && maxPlateF <= 115)) return fail(r, 400, "The plate limit must be 40 to 115 F");
  if (const char* why = outputs::start(out, seconds, fToC(maxPlateF), millis())) {
    char text[120];
    snprintf(text, sizeof text, "Not started: %s", why);
    return fail(r, 409, text);
  }
  done(r);
}

// ---- power and history ----

void addUse(JsonObject o, const energy::Use& u) {
  JsonObject ah = o["ah"].to<JsonObject>(), wh = o["wh"].to<JsonObject>();
  for (uint8_t i = 0; i < energy::LOAD_COUNT; i++) {
    put(ah[energy::loadName(i)], u.ah[i], 2);
    put(wh[energy::loadName(i)], u.wh[i], 1);
  }
}

// A short answer for other boards, such as a solar monitor that stops charging when the batteries
// are cold. Only probes giving good readings right now count.
void getBatteries(AsyncWebServerRequest* r) {
  const uint32_t now = millis();
  JsonDocument doc;
  float coldest = NAN;
  uint8_t probes = 0;
  JsonArray all = doc["batteriesF"].to<JsonArray>();
  for (uint8_t i = 0; i < 8; i++) {
    const float f = roleF(sensors::BATT1 + i, now);
    put(all.add<JsonVariant>(), f, 1);
    if (isnan(f)) continue;
    probes++;
    if (isnan(coldest) || f < coldest) coldest = f;
  }
  put(doc["coldestF"], coldest, 1);
  doc["probes"] = probes;
  send(r, 200, doc);
}

void getPower(AsyncWebServerRequest* r) {
  JsonDocument doc;
  addPowerNow(doc["now"].to<JsonObject>());
  doc["clockSet"] = wallclock::valid();
  addUse(doc["today"].to<JsonObject>(), energy::lastDays(1));
  addUse(doc["yesterday"].to<JsonObject>(), energy::yesterday());
  addUse(doc["week"].to<JsonObject>(), energy::lastDays(7));
  addUse(doc["month"].to<JsonObject>(), energy::lastDays(30));
  double ah[energy::LOAD_COUNT], wh[energy::LOAD_COUNT];
  energy::lifetime(ah, wh);
  energy::Use total;
  for (uint8_t i = 0; i < energy::LOAD_COUNT; i++) {
    total.ah[i] = ah[i];
    total.wh[i] = wh[i];
  }
  addUse(doc["sinceReset"].to<JsonObject>(), total);
  send(r, 200, doc);
}

String param(AsyncWebServerRequest* r, const char* name, const char* otherwise) {
  return r->hasParam(name) ? r->getParam(name)->value() : String(otherwise);
}

void getPowerHistory(AsyncWebServerRequest* r) {
  const String range = param(r, "range", "24h");
  const uint16_t hourly = range == "6h" ? 6 : range == "12h" ? 12 : range == "24h" ? 24 : range == "48h" ? 48 : 0;
  const uint16_t days = range == "7d" ? 7 : range == "30d" ? 30 : range == "1y" ? 365 : 0;
  if (!hourly && !days) return fail(r, 400, "The range must be 6h, 12h, 24h, 48h, 7d, 30d, or 1y");
  std::unique_ptr<AsyncResponseStream> out(
      r->beginResponseStream("text/csv", hourly || days < 31 ? 8192 : 32768));
  out->addHeader("Cache-Control", "no-store");
  out->print("time");
  for (const char* unit : {"ah", "wh"}) {
    for (uint8_t i = 0; i < energy::LOAD_COUNT; i++) out->printf(",%s_%s", energy::loadName(i), unit);
  }
  out->print("\n");
  const uint32_t unitSeconds = hourly ? 3600 : 86400;
  const auto line = [&](const energy::Record& rec) {
    if (!rec.key) return;
    out->printf("%u", rec.key * unitSeconds - wallclock::utcOffset());
    for (float v : rec.use.ah) out->printf(",%.3g", v);
    for (float v : rec.use.wh) out->printf(",%.4g", v);
    out->print("\n");
  };
  if (hourly) energy::eachHour(hourly, line);
  else energy::eachDay(days, line);
  r->send(out.release());
}

void getTempHistory(AsyncWebServerRequest* r) {
  const String range = param(r, "range", "24h");
  struct Range {
    const char* name;
    uint32_t minutes;
    uint16_t step;  // minutes averaged into one line
  };
  static const Range RANGES[] = {{"30m", 30, 1},   {"1h", 60, 1},     {"3h", 180, 1},     {"6h", 360, 2},    {"12h", 720, 3},
                                 {"24h", 1440, 5}, {"48h", 2880, 10}, {"7d", 10080, 30}, {"14d", 20160, 60}};
  const Range* found = nullptr;
  for (const Range& x : RANGES) {
    if (range == x.name) found = &x;
  }
  if (!found) return fail(r, 400, "The range must be 30m, 1h, 3h, 6h, 12h, 24h, 48h, 7d, or 14d");
  const bool full = param(r, "format", "") == "csv";
  const uint32_t now = wallclock::now();
  const uint32_t seconds = found->minutes * 60;
  auto reader = std::make_shared<templog::CsvReader>(now > seconds ? now - seconds : 0, full ? 1 : found->step);
  AsyncWebServerResponse* res = r->beginChunkedResponse(
      "text/csv", [reader](uint8_t* buf, size_t size, size_t) -> size_t { return reader->read(buf, size); });
  res->addHeader("Cache-Control", "no-store");
  if (full) res->addHeader("Content-Disposition", "attachment; filename=battery-temperatures-" + range + ".csv");
  r->send(res);
}

// The older file and then the newer one, as plain text.
void getEvents(AsyncWebServerRequest* r) {
  struct Files {
    File f[2];
  };
  auto files = std::make_shared<Files>();
  if (events::storageOk()) {
    fs::FS& fs = events::storage();
    if (fs.exists(events::FILE_OLD)) files->f[0] = fs.open(events::FILE_OLD);
    if (fs.exists(events::FILE_NOW)) files->f[1] = fs.open(events::FILE_NOW);
  }
  AsyncWebServerResponse* res =
      r->beginChunkedResponse("text/tab-separated-values", [files](uint8_t* buf, size_t size, size_t) -> size_t {
        for (File& f : files->f) {
          if (!f) continue;
          if (const size_t n = f.read(buf, size)) return n;
          f.close();
        }
        return 0;
      });
  res->addHeader("Cache-Control", "no-store");
  r->send(res);
}

// ---- WiFi and monitoring ----

// These return nullptr, or why the change was refused.
const char* changeWifi(JsonObject body) {
  const int changes = !body["network"].isNull() + !body["ownName"].isNull() + !body["apOnly"].isNull() +
                      !body["forget"].isNull();
  if (changes > 1) return "Change one thing at a time";
  if (body["network"].is<const char*>()) return net::setTrailerNetwork(body["network"], body["password"] | "");
  if (body["ownName"].is<const char*>()) {
    const char* password = body["ownPassword"] | "";
    char old[64];
    net::copyPassword(old, sizeof old);
    const bool changing = *password && strcmp(old, password) != 0;
    memset(old, 0, sizeof old);
    const char* why = net::setOwnNetwork(body["ownName"], *password ? password : nullptr);
    if (!why && changing) control::passwordChanged("on the web page");
    return why;
  }
  if (body["apOnly"].is<bool>()) return net::setApOnly(body["apOnly"]);
  if (body["forget"] | false) return net::forgetTrailerNetwork();
  return "Nothing to change";
}

void getNetworks(AsyncWebServerRequest* r) {
  net::Found found[20];
  const int8_t n = net::scanResults(found, 20);
  JsonDocument doc;
  doc["scanning"] = n < 0;
  JsonArray list = doc["networks"].to<JsonArray>();
  for (int8_t i = 0; i < n; i++) {
    JsonObject o = list.add<JsonObject>();
    o["name"] = String(found[i].name);
    o["signal"] = found[i].signal;
    o["open"] = found[i].open;
  }
  send(r, 200, doc);
}

void getMetrics(AsyncWebServerRequest* r) {
  const uint32_t now = millis();
  std::unique_ptr<AsyncResponseStream> out(r->beginResponseStream("text/plain; version=0.0.4", 8192));
  out->print("# TYPE battery_heater_temperature_fahrenheit gauge\n");
  for (uint8_t i = 0; i < sensors::ROLE_COUNT; i++) {
    const float f = roleF(i, now);
    if (!isnan(f)) out->printf("battery_heater_temperature_fahrenheit{place=\"%s\"} %.2f\n", sensors::roleName(i), f);
  }
  out->print("# TYPE battery_heater_output_on gauge\n");
  for (uint8_t i = 0; i < OUT_COUNT; i++) {
    out->printf("battery_heater_output_on{output=\"%s\"} %u\n", outputs::name(i), outputs::on(i) ? 1 : 0);
  }
  out->print("# TYPE battery_heater_probe_errors_total counter\n");
  for (uint8_t i = 0; i < sensors::ROLE_COUNT; i++) {
    const sensors::Probe* p = sensors::forRole(i);
    if (!p) continue;
    const ProbeFilter::Counts& n = p->filter.counts();
    const struct {
      const char* kind;
      uint32_t count;
    } errors[] = {{"no_reply", p->noReply}, {"corrupt", p->corrupt}, {"jump", n.spikes}, {"stale", n.staleEvents}};
    for (const auto& e : errors) {
      out->printf("battery_heater_probe_errors_total{place=\"%s\",kind=\"%s\"} %u\n", sensors::roleName(i), e.kind,
                  e.count);
    }
  }
  uint8_t urgent = 0, warning = 0;
  for (uint8_t i = 0; i < AlertList::MAX; i++) {
    const Alert& a = control::alerts().at(i);
    if (a.kind < AlertKind::Count && a.active) (isUrgent(a.kind) ? urgent : warning)++;
  }
  out->print("# TYPE battery_heater_alerts_active gauge\n");
  out->printf("battery_heater_alerts_active{level=\"urgent\"} %u\n", urgent);
  out->printf("battery_heater_alerts_active{level=\"warning\"} %u\n", warning);
  double ah[energy::LOAD_COUNT], wh[energy::LOAD_COUNT];
  energy::lifetime(ah, wh);
  out->print("# TYPE battery_heater_amp_hours_total counter\n");
  for (uint8_t i = 0; i < energy::LOAD_COUNT; i++) {
    out->printf("battery_heater_amp_hours_total{load=\"%s\"} %.4f\n", energy::loadName(i), ah[i]);
  }
  out->print("# TYPE battery_heater_watt_hours_total counter\n");
  for (uint8_t i = 0; i < energy::LOAD_COUNT; i++) {
    out->printf("battery_heater_watt_hours_total{load=\"%s\"} %.3f\n", energy::loadName(i), wh[i]);
  }
  out->printf("# TYPE battery_heater_uptime_seconds gauge\nbattery_heater_uptime_seconds %u\n", now / 1000);
  r->send(out.release());
}

// The part of the path between a prefix and a suffix, or empty if it doesn't match.
String between(const String& path, const char* prefix, const char* suffix) {
  const size_t a = strlen(prefix), b = strlen(suffix);
  if (path.length() <= a + b || !path.startsWith(prefix) || !path.endsWith(suffix)) return "";
  return path.substring(a, path.length() - b);
}

}  // namespace

// ---- shared with the server ----

void send(AsyncWebServerRequest* r, int code, const JsonDocument& doc) {
  if (doc.overflowed()) {
    refuse(r);
    return;
  }
  // The right size up front, so it doesn't grow piece by piece.
  const size_t size = measureJson(doc) + 1;
  if (memory::largestBlock() < size + REPLY_SPARE) {
    refuse(r);
    return;
  }
  // Held here until it's handed over, so it's freed if memory runs out part way.
  std::unique_ptr<AsyncResponseStream> out(r->beginResponseStream(JSON_TYPE, size));
  out->setCode(code);
  out->addHeader("Cache-Control", "no-store");
  serializeJson(doc, *out);
  r->send(out.release());
}

void refuse(AsyncWebServerRequest* r) {
  diag::refused();
  // Replaces any reply that ran out of memory part way.
  try {
    r->send(503);
  } catch (const std::bad_alloc&) {
    r->abort();  // not even room for that, so drop the connection
  }
}

void fail(AsyncWebServerRequest* r, int code, const char* why) {
  JsonDocument doc;
  doc["error"] = String(why);
  send(r, code, doc);
}

void answer(AsyncWebServerRequest* r, const char* why) {
  if (why) fail(r, 400, why);
  else done(r);
}

void restorePeers(JsonObject from, bool apply, JsonArray changes, JsonArray problems) {
  if (from.isNull()) return;
  const char* keys[] = {"power", "solar"};
  for (uint8_t i = 0; i < peers::COUNT; i++) {
    const peers::Which w = static_cast<peers::Which>(i);
    if (!from[keys[i]].is<const char*>()) continue;
    const char* want = from[keys[i]];
    const String now = peers::read(w).address;
    if (now == want) continue;
    if (apply) {
      if (const char* why = peers::setAddress(w, want)) {
        note(problems, keys[i], why);
        continue;
      }
    }
    note(changes, keys[i], (now.length() ? now : String("none")) + " to " + (*want ? want : "none"));
  }
}

int restore(JsonObject b, bool apply, JsonDocument& result) {
  if (b.isNull() || strcmp(b["type"] | "", "battery-heater-backup") != 0) {
    result["error"] = "That file isn't a battery heater backup";
    return 400;
  }
  if (apply && outputs::anyZoneOn()) {
    result["error"] = "A heater is on. Turn heating off before restoring";
    return 409;
  }
  JsonArray changes = result["changes"].to<JsonArray>();
  JsonArray problems = result["problems"].to<JsonArray>();
  const Settings next = readSettings(b["settings"], changes, problems);
  Setting which;
  if (next.problem(which)) {
    result["error"] = "The settings in this file conflict with each other, so it can't be used";
    return 400;
  }
  if (apply && changes.size()) config::apply(next);
  restoreZones(b["zones"], apply, changes, problems);
  restoreSensors(b["sensors"], apply, changes, problems);
  restoreOffsets(b["probeOffsets"], apply, changes, problems);
  restorePeers(b["peers"], apply, changes, problems);
  result["applied"] = apply;
  if (apply) events::add("Settings backup restored: %u changes, %u problems", changes.size(), problems.size());
  return 200;
}

void handleGet(AsyncWebServerRequest* r, const String& path) {
  if (path == "/api/status") return getStatus(r);
  if (path == "/api/diagnostics") return getDiagnostics(r);
  if (path == "/api/login") return done(r);  // the password was checked before this
  if (path == "/api/sensors") return getSensors(r);
  if (path == "/api/config") return getConfig(r);
  if (path == "/api/backup") return getBackup(r);
  if (path == "/api/power") return getPower(r);
  if (path == "/api/batteries") return getBatteries(r);
  if (path == "/api/power/history") return getPowerHistory(r);
  if (path == "/api/temps/history") return getTempHistory(r);
  if (path == "/api/events") return getEvents(r);
  if (path == "/api/wifi/networks") return getNetworks(r);
  if (path == "/metrics") return getMetrics(r);
  JsonDocument doc;
  if (path == "/api/alerts") addAlerts(doc["alerts"].to<JsonArray>());
  else if (path == "/api/wifi") addWifi(doc.to<JsonObject>());
  else return fail(r, 404, NOT_FOUND);
  send(r, 200, doc);
}

// {"power": "<address>"} and/or {"solar": "<address>"}. Empty turns that one off.
void putPeers(AsyncWebServerRequest* r, JsonObject body) {
  const char* keys[] = {"power", "solar"};
  bool any = false;
  for (uint8_t i = 0; i < peers::COUNT; i++) {
    if (!body[keys[i]].is<const char*>()) continue;
    any = true;
    if (const char* why = peers::setAddress(static_cast<peers::Which>(i), body[keys[i]])) return fail(r, 400, why);
  }
  if (!any) return fail(r, 400, "Give power or solar");
  done(r);
}

void handlePut(AsyncWebServerRequest* r, const String& path, JsonObject body) {
  if (path == "/api/config") return putConfig(r, body);
  if (path == "/api/wifi") return answer(r, changeWifi(body));
  if (path == "/api/peers") return putPeers(r, body);
  const String rom = between(path, "/api/sensors/", "");
  if (rom.length() && !body["offsetF"].isNull()) return putSensorOffset(r, rom, body["offsetF"]);
  if (rom.length()) return putSensor(r, rom, body);
  fail(r, 404, NOT_FOUND);
}

bool mayNeedPassword(const String& path) {
  // Always open, whatever the body says.
  return !(path == "/api/outputs/stop" || path == "/api/alerts/silence" || path == "/api/time" ||
           path == "/api/wifi/scan" || path == "/api/sensors/scan" || path == "/api/sensors/reset-counts" ||
           path.startsWith("/api/alerts/"));
}

bool needsPassword(WebRequestMethodComposite method, const String& path, JsonObjectConst body) {
  if (method == HTTP_GET) return path == "/api/login" || path == "/api/backup";
  if (method != HTTP_POST && method != HTTP_PUT) return true;
  // Stopping, silencing, and looking never wait for a password.
  if (path == "/api/outputs/stop" || path == "/api/alerts/silence" || path == "/api/time" ||
      path == "/api/wifi/scan" || path == "/api/sensors/scan" || path == "/api/sensors/reset-counts") {
    return false;
  }
  if (path.startsWith("/api/alerts/")) return false;  // silence or clear one
  if (path == "/api/mode") return strcmp(body["mode"] | "", "auto") == 0;  // heat-off and all-off stop things
  if (between(path, "/api/zones/", "/mode").length()) return strcmp(body["mode"] | "", "off") != 0;
  if (between(path, "/api/outputs/", "/test").length()) return body["on"] | true;
  return true;
}

void handlePost(AsyncWebServerRequest* r, const String& path, JsonObject body) {
  String part;
  if (path == "/api/mode") return postMode(r, body);
  if (path == "/api/restore") return postRestore(r, body);
  if ((part = between(path, "/api/outputs/", "/test")).length()) return postTest(r, part, body);
  if ((part = between(path, "/api/zones/", "/mode")).length()) return postZoneMode(r, part, body);
  if ((part = between(path, "/api/sensors/", "/remove")).length()) return removeSensor(r, part);
  if ((part = between(path, "/api/alerts/", "/silence")).length()) {
    return control::silence(part.c_str()) ? done(r) : fail(r, 404, "That alert isn't listed");
  }
  if ((part = between(path, "/api/alerts/", "/clear")).length()) {
    return control::clear(part.c_str()) ? done(r) : fail(r, 404, "That alert isn't listed");
  }

  if (path == "/api/time") {
    if (!wallclock::setFromBrowser(body["time"] | 0u, body["utcOffset"] | 0)) {
      return fail(r, 400, "That time isn't believable");
    }
  } else if (path == "/api/sensors/scan") {
    if (outputs::anyZoneOn()) return fail(r, 409, "A heater is on. Turn heating off before looking for probes");
    sensors::scan();
  } else if (path == "/api/sensors/reset-counts") {
    sensors::resetCounts();
    events::add("Probe reading counts reset");
  } else if (path == "/api/outputs/stop") {
    outputs::stopAll("stopped by hand");
  } else if (path == "/api/alerts/silence") {
    control::silenceAll();
  } else if (path == "/api/wifi/scan") {
    net::requestScan();
  } else if (path == "/api/power/reset") {
    energy::resetLifetime();
    events::add("Energy totals reset");
  } else if (path == "/api/restart") {
    control::restartSoon("asked for on the web page");
  } else if (path == "/api/factory-reset") {
    if (strcmp(body["confirm"] | "", "ERASE") != 0) {
      return fail(r, 400, "Send {\"confirm\": \"ERASE\"} to erase the settings");
    }
    control::factoryReset("factory reset from the web page");
  } else if (path == "/api/recordings/erase") {
    if (strcmp(body["confirm"] | "", "ERASE") != 0) {
      return fail(r, 400, "Send {\"confirm\": \"ERASE\"} to erase the history");
    }
    control::eraseHistory("erasing the history, from the web page");
  } else {
    return fail(r, 404, NOT_FOUND);
  }
  done(r);
}

}  // namespace api
