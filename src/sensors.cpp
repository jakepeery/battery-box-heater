#include "sensors.h"

#include <OneWire.h>
#include <Preferences.h>

#include "pins.h"

namespace sensors {

namespace {

constexpr uint8_t DS18B20_FAMILY = 0x28;
constexpr uint8_t CMD_CONVERT = 0x44;
constexpr uint8_t CMD_READ_SCRATCHPAD = 0xBE;
constexpr uint8_t CMD_READ_POWER = 0xB4;
constexpr uint32_t READ_EVERY_MS = 2000;
constexpr uint32_t CONVERSION_MS = 800;  // 750 ms maximum at 12 bits, plus margin
constexpr uint8_t MAX_PROBES = 24;
constexpr uint8_t MAX_SEARCHES = 40;  // a noisy line could otherwise keep a scan going forever

OneWire buses[2] = {OneWire(PIN_BUS_A), OneWire(PIN_BUS_B)};
Probe probes[MAX_PROBES];
uint8_t probeCount = 0;
// Every probe found, with its bus, is saved under this key, so a silent one stays listed after
// a restart until it's removed. Written only when the list changes.
constexpr char KNOWN_KEY[] = "known";
constexpr uint8_t KNOWN_SIZE = 9;  // address, then bus
bool listChanged = false;

bool converting = false;
uint32_t convertStartedAt = 0;
uint32_t lastCycleAt = 0;

const char* const ROLE_NAMES[ROLE_COUNT] = {"p1", "p2", "p3", "p4", "b1", "b2", "b3",
                                            "b4", "b5", "b6", "b7", "b8", "airA", "airB"};

Probe* findByRom(const uint8_t rom[8]) {
  for (uint8_t i = 0; i < probeCount; i++) {
    if (memcmp(probes[i].rom, rom, 8) == 0) return &probes[i];
  }
  return nullptr;
}

// The family byte is always the same and the last byte is a checksum, so the six between are enough.
void offsetKey(const uint8_t rom[8], char out[13]) {
  for (uint8_t i = 0; i < 6; i++) snprintf(out + i * 2, 3, "%02X", rom[i + 1]);
}

Probe* addProbe(const uint8_t rom[8], uint8_t bus) {
  if (probeCount >= MAX_PROBES) return nullptr;
  Probe& p = probes[probeCount++];
  p = Probe();
  memcpy(p.rom, rom, 8);
  p.bus = bus;
  p.filter.setOffset(savedOffset(rom));
  listChanged = true;
  return &p;
}

bool validRom(const uint8_t rom[8]) { return rom[0] == DS18B20_FAMILY && OneWire::crc8(rom, 7) == rom[7]; }

// Run before the first scan, so the list keeps its order.
void loadKnown() {
  Preferences prefs;
  if (!prefs.begin("probes", false)) return;
  uint8_t data[MAX_PROBES * KNOWN_SIZE];
  const size_t length = prefs.isKey(KNOWN_KEY) ? prefs.getBytes(KNOWN_KEY, data, sizeof data) : 0;
  prefs.end();
  for (size_t at = 0; at + KNOWN_SIZE <= length; at += KNOWN_SIZE) {
    const uint8_t* rom = data + at;
    if (!validRom(rom) || data[at + 8] > 1) {
      Serial.println("[Sensors] a saved probe address is damaged, ignoring it");
      continue;
    }
    if (!findByRom(rom)) addProbe(rom, data[at + 8]);
  }
  listChanged = false;
}

void saveKnownIfChanged() {
  if (!listChanged) return;
  Preferences prefs;
  if (!prefs.begin("probes", false)) return;
  uint8_t data[MAX_PROBES * KNOWN_SIZE];
  for (uint8_t i = 0; i < probeCount; i++) {
    memcpy(data + i * KNOWN_SIZE, probes[i].rom, 8);
    data[i * KNOWN_SIZE + 8] = probes[i].bus;
  }
  const size_t length = probeCount * KNOWN_SIZE;
  const bool ok = length ? prefs.putBytes(KNOWN_KEY, data, length) == length : !prefs.isKey(KNOWN_KEY) || prefs.remove(KNOWN_KEY);
  prefs.end();
  if (ok) listChanged = false;  // otherwise it tries again next time
  else Serial.println("[Sensors] couldn't save the probe list");
}

void setRole(Probe& p, uint8_t role) {
  p.role = role;
  const bool plate = role < ZONE_COUNT;
  p.filter.setLimits(plate ? SPIKE_PLATE_C : SPIKE_SLOW_C, plate ? STALE_PLATE_MS : STALE_SLOW_MS);
}

// Which bus a role is expected on: box A is bus A, box B is bus B.
uint8_t expectedBus(uint8_t role) {
  if (role < BATT1) return role < 2 ? 0 : 1;
  if (role < AIR_A) return role < BATT1 + 4 ? 0 : 1;
  return role == AIR_A ? 0 : 1;
}

void loadAssignments() {
  Preferences prefs;
  // Not read-only, because that logs an error when nothing has been saved yet.
  if (!prefs.begin("probes", false)) return;
  for (uint8_t role = 0; role < ROLE_COUNT; role++) {
    uint8_t rom[8];
    if (!prefs.isKey(ROLE_NAMES[role]) || prefs.getBytes(ROLE_NAMES[role], rom, 8) != 8) continue;
    if (!validRom(rom)) {
      Serial.printf("[Sensors] saved address for %s is damaged, ignoring it\n", ROLE_NAMES[role]);
      continue;
    }
    Probe* p = findByRom(rom);
    // An assigned probe that didn't answer still gets an entry, so it shows as missing.
    if (!p) p = addProbe(rom, expectedBus(role));
    if (p) setRole(*p, role);
  }
  prefs.end();
}

// Reads one probe. Returns false if it didn't answer or the data was damaged.
bool readRaw(Probe& p, float& c) {
  OneWire& bus = buses[p.bus];
  if (!bus.reset()) {
    p.noReply++;
    p.lastProblem = "bus silent";
    return false;
  }
  bus.select(p.rom);
  bus.write(CMD_READ_SCRATCHPAD);
  uint8_t d[9];
  bus.read_bytes(d, sizeof d);

  bool allOnes = true, allZeros = true;
  for (uint8_t b : d) {
    if (b != 0xFF) allOnes = false;
    if (b != 0x00) allZeros = false;
  }
  if (allOnes) {
    p.noReply++;
    p.lastProblem = "no reply";
    return false;
  }
  // All zeros passes the CRC check, but it means the line is stuck low.
  if (allZeros || OneWire::crc8(d, 8) != d[8]) {
    p.corrupt++;
    p.lastProblem = allZeros ? "line stuck low" : "corrupt data";
    return false;
  }
  // Below 12-bit resolution the lowest bits are undefined, so clear them.
  const uint8_t unusedBits = 3 - ((d[4] >> 5) & 0x03);
  const int16_t counts = static_cast<int16_t>((d[1] << 8) | (d[0] & (0xFF << unusedBits)));
  c = counts / 16.0f;
  p.hasRaw = true;
  p.rawC = c;
  return true;
}

void readProbe(Probe& p) {
  float c;
  const bool ok = readRaw(p, c) || readRaw(p, c);  // one immediate retry
  const uint32_t now = millis();
  if (!ok) {
    p.filter.failed(now);
    return;
  }
  switch (p.filter.sample(c, now)) {
    case ReadResult::Accepted: break;
    case ReadResult::HeldAsSpike: p.lastProblem = "sudden jump"; break;
    case ReadResult::OutOfRange: p.lastProblem = "out of range"; break;
    case ReadResult::PowerOnValue: p.lastProblem = "85C power-on value"; break;
    case ReadResult::Failed: break;
  }
}

void scanBus(uint8_t b) {
  OneWire& bus = buses[b];
  const char busName = 'A' + b;
  const bool present = bus.reset();
  uint8_t found = 0;
  bus.reset_search();
  uint8_t rom[8];
  for (uint8_t tries = 0; tries < MAX_SEARCHES && bus.search(rom); tries++) {
    if (OneWire::crc8(rom, 7) != rom[7]) {
      Serial.printf("[Sensors] bus %c: damaged address during scan\n", busName);
      continue;
    }
    if (rom[0] != DS18B20_FAMILY) {
      Serial.printf("[Sensors] bus %c: ignoring a device that isn't a DS18B20 (family %02X)\n", busName, rom[0]);
      continue;
    }
    Probe* p = findByRom(rom);
    if (!p) p = addProbe(rom, b);
    if (!p) {
      Serial.println("[Sensors] too many probes, ignoring the rest");
      break;
    }
    if (p->bus != b) listChanged = true;
    p->bus = b;
    p->found = true;
    found++;
    bus.reset();
    bus.select(rom);
    bus.write(CMD_READ_POWER);
    p->missingPower = bus.read_bit() == 0;
  }
  Serial.printf("[Sensors] bus %c: %u probe(s)%s\n", busName, found,
                present ? "" : ", nothing answered (check the wiring and the 4.7k pull-up)");
}

}  // namespace

void begin() {
  loadKnown();
  scan();
  loadAssignments();
  saveKnownIfChanged();  // covers assigned probes saved before the list existed
}

void scan() {
  converting = false;
  for (uint8_t i = 0; i < probeCount; i++) probes[i].found = false;
  scanBus(0);
  scanBus(1);
  saveKnownIfChanged();
}

void poll(uint32_t now) {
  for (uint8_t i = 0; i < probeCount; i++) probes[i].filter.tick(now);

  if (!converting) {
    if (now - lastCycleAt < READ_EVERY_MS) return;
    lastCycleAt = now;
    for (OneWire& bus : buses) {
      if (!bus.reset()) continue;
      bus.skip();
      bus.write(CMD_CONVERT);
    }
    converting = true;
    convertStartedAt = now;
    return;
  }
  if (now - convertStartedAt < CONVERSION_MS) return;
  converting = false;
  for (uint8_t i = 0; i < probeCount; i++) readProbe(probes[i]);
}

uint8_t count() { return probeCount; }
Probe& at(uint8_t index) { return probes[index]; }

Probe* forRole(uint8_t role) {
  if (role >= ROLE_COUNT) return nullptr;
  for (uint8_t i = 0; i < probeCount; i++) {
    if (probes[i].role == role) return &probes[i];
  }
  return nullptr;
}

bool assign(uint8_t index, uint8_t role) {
  if (index >= probeCount || (role >= ROLE_COUNT && role != UNASSIGNED)) return false;
  Preferences prefs;
  if (!prefs.begin("probes", false)) return false;

  Probe& p = probes[index];
  bool ok = true;
  if (role != UNASSIGNED) ok = prefs.putBytes(ROLE_NAMES[role], p.rom, 8) == 8;
  if (ok) {
    if (p.role != UNASSIGNED && p.role != role) prefs.remove(ROLE_NAMES[p.role]);
    Probe* previous = forRole(role);
    if (previous && previous != &p) setRole(*previous, UNASSIGNED);
    setRole(p, role);
  }
  prefs.end();
  return ok;
}

bool assignRom(const uint8_t rom[8], uint8_t role) {
  if (role >= ROLE_COUNT) return false;
  Probe* p = findByRom(rom);
  if (!p) p = addProbe(rom, expectedBus(role));
  if (!p) return false;
  saveKnownIfChanged();
  return assign(p - probes, role);
}

bool remove(uint8_t index) {
  if (index >= probeCount) return false;
  if (probes[index].role != UNASSIGNED && !assign(index, UNASSIGNED)) return false;
  if (!setOffset(probes[index].rom, 0)) return false;
  for (uint8_t i = index; i + 1 < probeCount; i++) probes[i] = probes[i + 1];
  probeCount--;
  listChanged = true;
  saveKnownIfChanged();
  return true;
}

float savedOffset(const uint8_t rom[8]) {
  Preferences prefs;
  if (!prefs.begin("probes", false)) return 0;
  char key[13];
  offsetKey(rom, key);
  const float c = prefs.isKey(key) ? prefs.getFloat(key, 0) : 0;
  prefs.end();
  return fabsf(c) <= PROBE_OFFSET_MAX_C ? c : 0;  // false for NaN too
}

bool setOffset(const uint8_t rom[8], float c) {
  if (!(fabsf(c) <= PROBE_OFFSET_MAX_C)) return false;
  Preferences prefs;
  if (!prefs.begin("probes", false)) return false;
  char key[13];
  offsetKey(rom, key);
  const bool ok = c != 0 ? prefs.putFloat(key, c) == sizeof c : !prefs.isKey(key) || prefs.remove(key);
  prefs.end();
  if (!ok) return false;
  if (Probe* p = findByRom(rom)) p->filter.setOffset(c);
  return true;
}

void resetCounts() {
  for (uint8_t i = 0; i < probeCount; i++) {
    Probe& p = probes[i];
    p.noReply = 0;
    p.corrupt = 0;
    p.lastProblem = "";
    p.filter.resetCounts();
  }
}

const char* roleName(uint8_t role) { return role < ROLE_COUNT ? ROLE_NAMES[role] : "-"; }

uint8_t roleFromName(const char* name) {
  for (uint8_t i = 0; i < ROLE_COUNT; i++) {
    if (strcasecmp(name, ROLE_NAMES[i]) == 0) return i;
  }
  return UNASSIGNED;
}

void romToText(const uint8_t rom[8], char out[17]) {
  for (uint8_t i = 0; i < 8; i++) snprintf(out + i * 2, 3, "%02X", rom[i]);
}

bool romFromText(const char* text, uint8_t rom[8]) {
  if (!text || strlen(text) != 16) return false;
  for (uint8_t i = 0; i < 8; i++) {
    const char pair[3] = {text[i * 2], text[i * 2 + 1], '\0'};
    if (!isxdigit(pair[0]) || !isxdigit(pair[1])) return false;
    rom[i] = strtoul(pair, nullptr, 16);
  }
  return validRom(rom);
}

void fillZoneTemps(ZoneTemps zones[ZONE_COUNT], uint32_t now) {
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    zones[z] = ZoneTemps();
    if (Probe* p = forRole(PLATE1 + z)) {
      zones[z].plateUsable = p->filter.usable(now);
      zones[z].plateC = p->filter.value();
    }
    for (uint8_t i = 0; i < 2; i++) {
      if (Probe* p = forRole(BATT1 + z * 2 + i)) {
        zones[z].batteryUsable[i] = p->filter.usable(now);
        zones[z].batteryC[i] = p->filter.value();
      }
    }
  }
}

}  // namespace sensors
