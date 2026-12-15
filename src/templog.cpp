#include "templog.h"

#include "control.h"
#include "events.h"
#include "outputs.h"
#include "sensors.h"
#include "shunt.h"
#include "wall_clock.h"

namespace templog {

namespace {

constexpr uint8_t KEEP_DAYS = 14;
constexpr uint32_t SAVE_EVERY_MS = 600000;
constexpr uint8_t PENDING_MAX = 15;
constexpr int16_t NO_TEMP = INT16_MIN;
constexpr uint32_t DAY_S = 86400;

// Changing this makes old log files unreadable, so change the file prefix with it.
struct __attribute__((packed)) Entry {
  uint32_t time;
  int16_t tempF10[sensors::ROLE_COUNT];  // tenths of a degree F
  uint8_t targetF[ZONE_COUNT];           // 0 = none
  uint8_t zoneSeconds[ZONE_COUNT];       // on-time within the minute
  uint8_t fanSeconds[2];
  uint16_t voltsX100;  // 0 = unknown
  int16_t ampsX10;     // positive = charging
  uint8_t soc;         // 255 = unknown
};

Entry pending[PENDING_MAX];
uint8_t pendingCount = 0;
uint32_t lastSaveAt = 0;
uint32_t minute = 0;
uint8_t zoneSeconds[ZONE_COUNT] = {};
uint8_t fanSeconds[2] = {};

void dayPath(char out[16], uint32_t day) { snprintf(out, 16, "/t%u.bin", day); }

// The oldest day recorded, or 0 if there are none.
uint32_t oldestDay(uint32_t& newest) {
  uint32_t oldest = 0;
  newest = 0;
  File root = events::storage().open("/");
  for (String name = root.getNextFileName(); name.length(); name = root.getNextFileName()) {
    unsigned day;
    if (sscanf(name.c_str(), "/t%u.bin", &day) != 1) continue;
    if (!oldest || day < oldest) oldest = day;
    if (day > newest) newest = day;
  }
  return oldest;
}

// Looks at the files themselves, so nothing is left behind by months without power or
// by a wrong clock.
void removeOldDays(uint32_t today) {
  for (uint8_t i = 0; i < 40; i++) {
    uint32_t newest;
    const uint32_t oldest = oldestDay(newest);
    if (!oldest) break;
    uint32_t remove = 0;
    if (newest > today + 1) remove = newest;
    else if (oldest < today - KEEP_DAYS) remove = oldest;
    // If space runs short, the oldest goes first.
    else if (oldest < today && events::measureStorage() > events::storageTotal() / 10 * 9) remove = oldest;
    if (!remove) break;
    char path[16];
    dayPath(path, remove);
    if (!events::storage().remove(path)) break;
  }
}

}  // namespace

void begin() {
  if (events::storageOk()) {
    Serial.printf("[Log] %u of %u KB used\n", events::storageUsed() / 1024, events::storageTotal() / 1024);
  }
}

void save() {
  lastSaveAt = millis();
  if (!pendingCount || !events::storageOk()) return;
  removeOldDays(pending[0].time / DAY_S);
  for (uint8_t i = 0; i < pendingCount;) {
    const uint32_t day = pending[i].time / DAY_S;
    uint8_t n = 1;
    while (i + n < pendingCount && pending[i + n].time / DAY_S == day) n++;
    char path[16];
    dayPath(path, day);
    File f = events::storage().open(path, FILE_APPEND, true);
    if (!f || f.write(reinterpret_cast<const uint8_t*>(&pending[i]), n * sizeof(Entry)) != n * sizeof(Entry)) {
      Serial.println("[Log] could not write the temperature log");
    }
    f.close();
    i += n;
  }
  pendingCount = 0;
  events::measureStorage();
}

void tick(uint32_t now) {
  for (uint8_t z = 0; z < ZONE_COUNT; z++) zoneSeconds[z] += outputs::on(z) && zoneSeconds[z] < 60;
  for (uint8_t i = 0; i < 2; i++) fanSeconds[i] += outputs::on(OUT_FAN1 + i) && fanSeconds[i] < 60;

  const uint32_t clock = wallclock::now();
  if (now - lastSaveAt >= SAVE_EVERY_MS || pendingCount >= PENDING_MAX) save();
  if (!clock || clock / 60 == minute) return;
  minute = clock / 60;

  Entry e = {};
  e.time = clock;
  for (uint8_t r = 0; r < sensors::ROLE_COUNT; r++) {
    const sensors::Probe* p = sensors::forRole(r);
    e.tempF10[r] = p && p->filter.usable(now) ? static_cast<int16_t>(lroundf(cToF(p->filter.value()) * 10)) : NO_TEMP;
  }
  for (uint8_t z = 0; z < ZONE_COUNT; z++) e.targetF[z] = lroundf(control::heaters().zone(z).targetF);
  memcpy(e.zoneSeconds, zoneSeconds, sizeof zoneSeconds);
  memcpy(e.fanSeconds, fanSeconds, sizeof fanSeconds);
  memset(zoneSeconds, 0, sizeof zoneSeconds);
  memset(fanSeconds, 0, sizeof fanSeconds);
  e.soc = 255;
  if (shunt::fresh(now)) {
    e.voltsX100 = lroundf(shunt::live().volts * 100);
    e.ampsX10 = lroundf(control::bankAmps() * 10);
    const float soc = shunt::stateOfCharge(now);
    if (!isnan(soc)) e.soc = lroundf(constrain(soc, 0.0f, 100.0f));
  }
  if (pendingCount < PENDING_MAX) pending[pendingCount++] = e;
}

struct CsvReader::State {
  uint32_t from;
  uint32_t step;  // seconds
  uint32_t day, lastDay;
  File file;
  bool fileOpen = false;
  Entry tail[PENDING_MAX];
  uint8_t tailCount, tailNext = 0;
  Entry held;
  bool haveHeld = false;
  bool headerSent = false;
  char line[256];
  size_t length = 0, sent = 0;

  uint32_t lastTime = 0;

  // Skips anything already sent, in case the log was saved while this was being read.
  bool next(Entry& e) {
    while (nextStored(e)) {
      if (e.time <= lastTime) continue;
      lastTime = e.time;
      return true;
    }
    return false;
  }

  bool nextStored(Entry& e) {
    while (day <= lastDay) {
      if (!fileOpen) {
        char path[16];
        dayPath(path, day);
        if (!events::storageOk() || !events::storage().exists(path)) {
          day++;
          continue;
        }
        file = events::storage().open(path);
        fileOpen = true;
        // Skip most of a day that starts before the range.
        if (from / DAY_S == day && file.size() > sizeof(Entry)) skipTo();
      }
      if (file.read(reinterpret_cast<uint8_t*>(&e), sizeof e) == sizeof e) {
        if (e.time >= from) return true;
        continue;
      }
      file.close();
      fileOpen = false;
      day++;
    }
    while (tailNext < tailCount) {
      e = tail[tailNext++];
      if (e.time >= from) return true;
    }
    return false;
  }

  // Binary search for the first entry at or after `from`.
  void skipTo() {
    size_t low = 0, high = file.size() / sizeof(Entry);
    while (low < high) {
      const size_t mid = (low + high) / 2;
      Entry e;
      file.seek(mid * sizeof(Entry));
      if (file.read(reinterpret_cast<uint8_t*>(&e), sizeof e) != sizeof e) break;
      if (e.time < from) low = mid + 1;
      else high = mid;
    }
    file.seek(low * sizeof(Entry));
  }

  void put(const char* format, ...) __attribute__((format(printf, 2, 3))) {
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(line + length, sizeof line - length, format, args);
    va_end(args);
    if (n > 0) length = min(length + n, sizeof line - 1);
  }

  bool makeLine() {
    length = sent = 0;
    if (!headerSent) {
      headerSent = true;
      put("time");
      for (uint8_t r = 0; r < sensors::ROLE_COUNT; r++) put(",%s", sensors::roleName(r));
      put(",target1,target2,target3,target4,z1,z2,z3,z4,fan1,fan2,volts,amps,soc\n");
      return true;
    }
    if (!haveHeld && !next(held)) return false;
    haveHeld = false;

    const uint32_t bucket = held.time / step;
    const uint32_t firstTime = held.time;
    int32_t temps[sensors::ROLE_COUNT] = {};
    uint16_t tempCount[sensors::ROLE_COUNT] = {};
    uint32_t on[6] = {}, voltsSum = 0, socSum = 0;
    int32_t ampsSum = 0;
    uint16_t count = 0, voltsCount = 0, socCount = 0;
    uint8_t target[ZONE_COUNT] = {};
    Entry e = held;
    for (;;) {
      count++;
      for (uint8_t r = 0; r < sensors::ROLE_COUNT; r++) {
        if (e.tempF10[r] == NO_TEMP) continue;
        temps[r] += e.tempF10[r];
        tempCount[r]++;
      }
      for (uint8_t z = 0; z < ZONE_COUNT; z++) {
        on[z] += e.zoneSeconds[z];
        if (e.targetF[z]) target[z] = e.targetF[z];
      }
      on[4] += e.fanSeconds[0];
      on[5] += e.fanSeconds[1];
      if (e.voltsX100) {
        voltsSum += e.voltsX100;
        ampsSum += e.ampsX10;
        voltsCount++;
      }
      if (e.soc != 255) {
        socSum += e.soc;
        socCount++;
      }
      if (!next(e)) break;
      if (e.time / step != bucket) {
        held = e;
        haveHeld = true;
        break;
      }
    }
    put("%u", step > 60 ? bucket * step + step / 2 : firstTime);
    for (uint8_t r = 0; r < sensors::ROLE_COUNT; r++) {
      if (tempCount[r]) put(",%.1f", temps[r] / 10.0f / tempCount[r]);
      else put(",");
    }
    for (uint8_t z = 0; z < ZONE_COUNT; z++) {
      if (target[z]) put(",%u", target[z]);
      else put(",");
    }
    for (uint32_t s : on) put(",%u", (s * 100 + count * 30) / (count * 60));  // percent of the time
    if (voltsCount) put(",%.2f,%.1f", voltsSum / 100.0f / voltsCount, ampsSum / 10.0f / voltsCount);
    else put(",,");
    if (socCount) put(",%u", (socSum + socCount / 2) / socCount);
    else put(",");
    put("\n");
    return true;
  }
};

CsvReader::CsvReader(uint32_t fromClock, uint16_t stepMinutes) : s_(new State) {
  const uint32_t clock = wallclock::now();
  s_->from = fromClock;
  s_->step = stepMinutes * 60u;
  s_->day = fromClock / DAY_S;
  s_->lastDay = clock / DAY_S;
  if (s_->lastDay > s_->day + KEEP_DAYS + 1) s_->day = s_->lastDay - KEEP_DAYS - 1;
  s_->tailCount = pendingCount;
  memcpy(s_->tail, pending, pendingCount * sizeof(Entry));
}

CsvReader::~CsvReader() {
  if (s_->fileOpen) s_->file.close();
}

size_t CsvReader::read(uint8_t* buf, size_t size) {
  size_t n = 0;
  while (n < size) {
    if (s_->sent == s_->length && !s_->makeLine()) break;
    const size_t part = min(size - n, s_->length - s_->sent);
    memcpy(buf + n, s_->line + s_->sent, part);
    s_->sent += part;
    n += part;
  }
  return n;
}

}  // namespace templog
