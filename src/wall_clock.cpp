#include "wall_clock.h"

#include <Preferences.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <time.h>

namespace wallclock {

namespace {
constexpr uint32_t EARLIEST = 1765000000;  // December 2025: anything earlier is an unset clock
constexpr uint32_t LATEST = 4000000000u;
constexpr int32_t MAX_OFFSET = 14 * 3600;
int32_t offset = 0;
volatile bool fromInternet = false;
void onNtp(struct timeval*) { fromInternet = true; }
}  // namespace

void begin() {
  Preferences prefs;
  if (!prefs.begin("clock", false)) return;
  const int32_t saved = prefs.getInt("offset", 0);
  if (saved >= -MAX_OFFSET && saved <= MAX_OFFSET) offset = saved;
  prefs.end();
}

void startNtp() {
  sntp_set_time_sync_notification_cb(onNtp);
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
}

bool valid() { return time(nullptr) > static_cast<time_t>(EARLIEST); }
uint32_t now() { return valid() ? static_cast<uint32_t>(time(nullptr)) : 0; }
int32_t utcOffset() { return offset; }
int16_t minuteOfDay() {
  const uint32_t t = now();
  return t ? (t + offset) % 86400 / 60 : -1;
}

bool setFromBrowser(uint32_t epoch, int32_t utcOffsetSeconds) {
  if (epoch < EARLIEST || epoch > LATEST || utcOffsetSeconds < -MAX_OFFSET || utcOffsetSeconds > MAX_OFFSET) {
    return false;
  }
  if (utcOffsetSeconds != offset) {
    offset = utcOffsetSeconds;
    Preferences prefs;
    if (prefs.begin("clock", false)) {
      prefs.putInt("offset", offset);
      prefs.end();
    }
  }
  if (!fromInternet) {
    const timeval tv = {static_cast<time_t>(epoch), 0};
    settimeofday(&tv, nullptr);
  }
  return true;
}

}  // namespace wallclock
