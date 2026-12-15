// The real date and time: from the internet when there is any, otherwise from the
// browser. A restart keeps the time; a power loss doesn't.
#pragma once
#include <Arduino.h>

namespace wallclock {

void begin();
void startNtp();  // call once WiFi is connected
bool valid();
uint32_t now();       // seconds since 1970 (UTC), or 0 if the clock isn't set
int16_t minuteOfDay();  // local time, or -1 if the clock isn't set
int32_t utcOffset();  // seconds to add for local time, as last reported by a browser
// From the browser. Returns false if the time isn't believable.
bool setFromBrowser(uint32_t epoch, int32_t utcOffsetSeconds);

}  // namespace wallclock
