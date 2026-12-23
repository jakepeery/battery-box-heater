#include "energy.h"

#include <Preferences.h>

#include "config.h"
#include "events.h"
#include "outputs.h"
#include "wall_clock.h"

namespace energy {

namespace {

constexpr uint32_t SAVE_EVERY_MS = 3600000;
constexpr uint16_t HOUR_SLOTS = 48;
constexpr uint16_t DAY_SLOTS = 366;
constexpr char HOUR_FILE[] = "/hours.bin";
constexpr char DAY_FILE[] = "/days.bin";
const char* const NAMES[LOAD_COUNT] = {"zone1", "zone2", "zone3", "zone4", "fans", "controller"};

struct Lifetime {
  double ah[LOAD_COUNT] = {};
  double wh[LOAD_COUNT] = {};
};

float amps[LOAD_COUNT] = {};
float volts = 0;
RollingAh rolling;
Lifetime total;
Record hour, day;
uint32_t lastSaveAt = 0;

uint32_t localHour() {
  const uint32_t t = wallclock::now();
  return t ? (t + wallclock::utcOffset()) / 3600 : 0;
}

// Each record has a fixed place in the file, so old ones are replaced in turn.
bool readSlot(File& f, uint32_t key, uint16_t slots, Record& out) {
  return key && f && f.seek((key % slots) * sizeof(Record)) &&
         f.read(reinterpret_cast<uint8_t*>(&out), sizeof out) == sizeof out && out.key == key;
}

void writeSlot(const char* path, uint16_t slots, const Record& r) {
  if (!r.key || !events::storageOk()) return;
  fs::FS& fs = events::storage();
  if (!fs.exists(path)) {
    File f = fs.open(path, FILE_WRITE, true);
    const Record empty;
    for (uint16_t i = 0; i < slots; i++) f.write(reinterpret_cast<const uint8_t*>(&empty), sizeof empty);
    f.close();
  }
  File f = fs.open(path, "r+");
  if (f && f.seek((r.key % slots) * sizeof(Record))) f.write(reinterpret_cast<const uint8_t*>(&r), sizeof r);
  f.close();
}

// Moves to a new hour or day. What was counted before the clock was known joins it.
void moveTo(Record& current, uint32_t key, const char* path, uint16_t slots) {
  if (!key || current.key == key) return;
  Record next;
  if (current.key) {
    writeSlot(path, slots, current);
  } else {
    next = current;
  }
  Record saved;
  File f = events::storageOk() && events::storage().exists(path) ? events::storage().open(path) : File();
  if (readSlot(f, key, slots, saved)) {
    for (uint8_t i = 0; i < LOAD_COUNT; i++) {
      next.use.ah[i] += saved.use.ah[i];
      next.use.wh[i] += saved.use.wh[i];
    }
  }
  f.close();
  next.key = key;
  current = next;
}

void addUse(Use& to, const Use& from) {
  for (uint8_t i = 0; i < LOAD_COUNT; i++) {
    to.ah[i] += from.ah[i];
    to.wh[i] += from.wh[i];
  }
}

void each(const char* path, uint16_t slots, const Record& current, uint16_t count,
          std::function<void(const Record&)> fn) {
  if (current.key) {
    File f = events::storageOk() && events::storage().exists(path) ? events::storage().open(path) : File();
    for (uint32_t key = current.key - count + 1; key < current.key; key++) {
      Record r;
      if (!readSlot(f, key, slots, r)) r = Record();
      r.key = key;
      fn(r);
    }
    f.close();
  }
  fn(current);
}

}  // namespace

const char* loadName(uint8_t load) { return NAMES[load]; }

void begin() {
  Preferences prefs;
  if (!prefs.begin("energy", false)) return;
  RollingAh::Saved s;
  if (prefs.isKey("rolling") && prefs.getBytes("rolling", &s, sizeof s) == sizeof s) rolling.restore(s);
  Lifetime t;
  if (prefs.isKey("total") && prefs.getBytes("total", &t, sizeof t) == sizeof t) {
    bool ok = true;
    for (uint8_t i = 0; i < LOAD_COUNT; i++) ok = ok && t.ah[i] >= 0 && t.wh[i] >= 0;
    if (ok) total = t;
  }
  prefs.end();
}

void tick(float v, uint32_t elapsedMs, uint32_t now) {
  const Settings& set = config::settings();
  volts = v;
  for (uint8_t z = 0; z < ZONE_COUNT; z++) {
    amps[z] = outputs::on(z) ? v / set[static_cast<Setting>(ZONE1_OHMS + z)] : 0;
  }
  amps[FANS] = (outputs::on(OUT_FAN1) ? set[FAN1_AMPS] : 0) + (outputs::on(OUT_FAN2) ? set[FAN2_AMPS] : 0);
  amps[BASE] = set[BASE_MA] / 1000.0f;

  const uint32_t h = localHour();
  moveTo(hour, h, HOUR_FILE, HOUR_SLOTS);
  moveTo(day, h / 24, DAY_FILE, DAY_SLOTS);

  const float hours = elapsedMs / 3600000.0f;
  float heaters = 0;
  for (uint8_t i = 0; i < LOAD_COUNT; i++) {
    const float ah = amps[i] * hours, wh = ah * v;
    hour.use.ah[i] += ah;
    hour.use.wh[i] += wh;
    day.use.ah[i] += ah;
    day.use.wh[i] += wh;
    total.ah[i] += ah;
    total.wh[i] += wh;
    if (i <= ZONE_4) heaters += ah;
  }
  rolling.add(heaters, elapsedMs);
  if (now - lastSaveAt >= SAVE_EVERY_MS) save();
}

void save() {
  lastSaveAt = millis();
  writeSlot(HOUR_FILE, HOUR_SLOTS, hour);
  writeSlot(DAY_FILE, DAY_SLOTS, day);
  Preferences prefs;
  if (!prefs.begin("energy", false)) return;
  prefs.putBytes("rolling", &rolling.saved(), sizeof(RollingAh::Saved));
  prefs.putBytes("total", &total, sizeof total);
  prefs.end();
}

void save24h() {
  Preferences prefs;
  if (!prefs.begin("energy", false)) return;
  prefs.putBytes("rolling", &rolling.saved(), sizeof(RollingAh::Saved));
  prefs.end();
}

float ampsNow(uint8_t load) { return amps[load]; }
float voltsNow() { return volts; }
float heaterAh24() { return rolling.total(); }

Use lastDays(uint16_t days) {
  Use u;
  eachDay(days, [&](const Record& r) { addUse(u, r.use); });
  return u;
}

Use yesterday() {
  Use u;
  if (day.key) eachDay(2, [&](const Record& r) { if (r.key != day.key) u = r.use; });
  return u;
}

void lifetime(double ah[LOAD_COUNT], double wh[LOAD_COUNT]) {
  memcpy(ah, total.ah, sizeof total.ah);
  memcpy(wh, total.wh, sizeof total.wh);
}

void resetLifetime() {
  total = Lifetime();
  save();
}

void eachHour(uint16_t hours, std::function<void(const Record&)> fn) {
  each(HOUR_FILE, HOUR_SLOTS, hour, hours < 1 ? 1 : hours > HOUR_SLOTS ? HOUR_SLOTS : hours, fn);
}
void eachDay(uint16_t days, std::function<void(const Record&)> fn) {
  each(DAY_FILE, DAY_SLOTS, day, days < 1 ? 1 : days > DAY_SLOTS ? DAY_SLOTS : days, fn);
}

}  // namespace energy
