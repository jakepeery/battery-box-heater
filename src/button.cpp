#include "button.h"

#include "control.h"
#include "outputs.h"
#include "pins.h"

namespace button {

namespace {
constexpr uint32_t CHECK_EVERY_MS = 10;
constexpr uint8_t DEBOUNCE_CHECKS = 3;
constexpr uint32_t SHOW_COUNTDOWN_MS = 2000;
constexpr uint32_t HOLD_MS = 10000;
constexpr uint32_t CONFIRM_MS = 10000;

enum class Step : uint8_t { Idle, Held, WaitRelease, Confirm, Done };
Step step = Step::Idle;
bool down = false;
uint8_t agree = 0;
uint32_t lastCheckAt = 0;
uint32_t stepAt = 0;
char text[64];
}  // namespace

// The board LED shows the factory reset steps on a board with no screen: on while BOOT is held,
// fast flashing once it's time to let go, slow blinking while it waits for the second press,
// and on while erasing.
constexpr uint32_t LET_GO_FLASH_MS = 100;
constexpr uint32_t PRESS_AGAIN_BLINK_MS = 500;

void showLed(uint32_t now) {
  bool on = false;
  switch (step) {
    case Step::Idle: break;
    case Step::Held: on = true; break;
    case Step::WaitRelease: on = (now / LET_GO_FLASH_MS) % 2; break;
    case Step::Confirm: on = (now / PRESS_AGAIN_BLINK_MS) % 2; break;
    case Step::Done: on = true; break;
  }
  digitalWrite(PIN_LED, on ? HIGH : LOW);
}

void begin() {
  pinMode(PIN_BOOT_BUTTON, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
}

void poll(uint32_t now) {
  if (now - lastCheckAt < CHECK_EVERY_MS) return;
  lastCheckAt = now;
  const bool low = digitalRead(PIN_BOOT_BUTTON) == LOW;
  bool pressed = false, released = false;
  if (low == down) {
    agree = 0;
  } else if (++agree >= DEBOUNCE_CHECKS) {
    agree = 0;
    down = low;
    pressed = down;
    released = !down;
  }

  switch (step) {
    case Step::Idle:
      if (!pressed) break;
      outputs::stopAll("BOOT button");
      control::silenceAll();
      step = Step::Held;
      stepAt = now;
      break;
    case Step::Held:
      if (released) step = Step::Idle;
      else if (now - stepAt >= HOLD_MS) step = Step::WaitRelease;
      break;
    case Step::WaitRelease:
      // A computer on USB can hold this line low forever. That gets no further than here.
      if (!released) break;
      step = Step::Confirm;
      stepAt = now;
      break;
    case Step::Confirm:
      if (pressed) {
        step = Step::Done;
        control::factoryReset("factory reset with the button");
      } else if (now - stepAt >= CONFIRM_MS) {
        step = Step::Idle;
      }
      break;
    case Step::Done: break;
  }
  showLed(now);
}

const char* message(uint32_t now) {
  const uint32_t t = now - stepAt;
  switch (step) {
    case Step::Held:
      if (t < SHOW_COUNTDOWN_MS) return nullptr;
      snprintf(text, sizeof text, "FACTORY RESET in %u\n\nLet go to cancel", t < HOLD_MS ? (HOLD_MS - t + 999) / 1000 : 0);
      return text;
    case Step::WaitRelease: return "FACTORY RESET\n\nLet go of the button";
    case Step::Confirm:
      snprintf(text, sizeof text, "ERASE EVERYTHING?\n\nPress again: yes\nWait %u s: no", t < CONFIRM_MS ? (CONFIRM_MS - t + 999) / 1000 : 0);
      return text;
    case Step::Done: return "Erasing settings...";
    case Step::Idle: break;
  }
  return nullptr;
}

}  // namespace button
