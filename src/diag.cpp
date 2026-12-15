#include "diag.h"

namespace diag {

namespace {
constexpr uint32_t WINDOW_MS = 10000;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
Report now_;
uint32_t windowStart = 0;
uint32_t windowBusyUs = 0;
}  // namespace

void loopPass(uint32_t us) {
  const uint32_t ms = millis();
  windowBusyUs += us;
  const bool windowDone = ms - windowStart >= WINDOW_MS;
  const uint32_t stack = windowDone ? uxTaskGetStackHighWaterMark(nullptr) : 0;
  portENTER_CRITICAL(&mux);
  if (us / 1000 > now_.loopSlowestMs) now_.loopSlowestMs = us / 1000;
  if (windowDone) {
    const uint32_t percent = windowBusyUs / 10 / (ms - windowStart);
    now_.loopBusy = percent > 100 ? 100 : percent;
    now_.loopStackFree = stack;
  }
  portEXIT_CRITICAL(&mux);
  if (windowDone) {
    windowStart = ms;
    windowBusyUs = 0;
  }
}

void request(uint32_t us) {
  const uint32_t stack = uxTaskGetStackHighWaterMark(nullptr);
  const float ms = us / 1000.0f;
  portENTER_CRITICAL(&mux);
  now_.requestMs = now_.requests ? now_.requestMs * 0.95f + ms * 0.05f : ms;
  now_.requests++;
  if (us / 1000 > now_.requestSlowestMs) now_.requestSlowestMs = us / 1000;
  now_.webStackFree = stack;
  portEXIT_CRITICAL(&mux);
}

void refused() {
  portENTER_CRITICAL(&mux);
  now_.refused++;
  portEXIT_CRITICAL(&mux);
}

Report report() {
  portENTER_CRITICAL(&mux);
  const Report r = now_;
  portEXIT_CRITICAL(&mux);
  return r;
}

}  // namespace diag
