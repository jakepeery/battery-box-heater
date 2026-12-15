#include "shunt.h"

#include <Preferences.h>
#include <driver/gpio.h>

#include "pins.h"

namespace shunt {

namespace {

constexpr uint32_t BAUD = 115200;
constexpr uint32_t ASK_EVERY_MS = 5000;
constexpr uint32_t STALE_MS = 30000;

uint8_t addr = 1;
bool showRaw = false;

char line[200];
size_t lineLength = 0;
bool lineTooLong = false;

ShuntLive latest;
bool everLive = false;
uint32_t lastLiveAt = 0;
float capacityAh = 0;  // 0 = not known yet

uint32_t lastAskAt = 0;
uint8_t turn = 0;

uint32_t goodReplies = 0;
uint32_t badReplies = 0;

void handleLine(uint32_t now) {
  if (showRaw) Serial.printf("[Shunt] raw: %s\n", line);
  ShuntReply r;
  if (!parseShuntReply(line, r)) {
    badReplies++;
    return;
  }
  if (!r.checksumOk) {
    badReplies++;
    if (showRaw) Serial.println("[Shunt] checksum is wrong, ignored");
    return;
  }
  if (r.address != addr) return;  // meant for another device
  ShuntLive v;
  float ah;
  if (decodeShuntLive(r, v)) {
    if (!everLive) Serial.println("[Shunt] connected");
    latest = v;
    everLive = true;
    lastLiveAt = now;
    goodReplies++;
  } else if (decodeShuntCapacity(r, ah)) {
    capacityAh = ah;
    goodReplies++;
  }
}

void ask(ShuntRead what) {
  char buf[24];
  const size_t n = buildShuntRequest(buf, sizeof buf, addr, what);
  if (n) Serial2.write(reinterpret_cast<const uint8_t*>(buf), n);
}

}  // namespace

void begin() {
  Preferences prefs;
  if (prefs.begin("shunt", false)) {  // not read-only, see sensors.cpp
    const uint8_t saved = prefs.getUChar("addr", 1);
    if (saved >= 1 && saved <= 99) addr = saved;
    prefs.end();
  }
  Serial2.begin(BAUD, SERIAL_8N1, PIN_SHUNT_RX, PIN_SHUNT_TX);
  // Holds the line steady while no adapter is connected, so noise isn't read as data.
  gpio_pullup_en(static_cast<gpio_num_t>(PIN_SHUNT_RX));
}

void poll(uint32_t now) {
  // Bounded, so a noisy line can't hold up the safety checks.
  for (int budget = 256; budget > 0 && Serial2.available(); budget--) {
    const char c = static_cast<char>(Serial2.read());
    if (c == '\n' || c == '\r') {
      line[lineLength] = '\0';
      if (lineLength && !lineTooLong) handleLine(now);
      lineLength = 0;
      lineTooLong = false;
    } else if (lineLength < sizeof line - 1) {
      line[lineLength++] = (c >= ' ' && c <= '~') ? c : '?';
    } else {
      lineTooLong = true;
    }
  }

  if (now - lastAskAt >= ASK_EVERY_MS) {
    lastAskAt = now;
    turn = (turn + 1) % 12;
    // The settings hold the battery capacity. Ask every other turn until it's known,
    // then once a minute.
    const bool settingsTurn = capacityAh > 0 ? turn == 0 : turn % 2 == 0;
    ask(settingsTurn ? ShuntRead::Settings : ShuntRead::Live);
  }
}

uint8_t address() { return addr; }

bool setAddress(uint8_t a) {
  if (a < 1 || a > 99) return false;
  Preferences prefs;
  if (!prefs.begin("shunt", false)) return false;
  const bool ok = prefs.putUChar("addr", a) == 1;
  prefs.end();
  if (ok) {
    addr = a;
    everLive = false;
    capacityAh = 0;
  }
  return ok;
}

void setShowRaw(bool on) { showRaw = on; }
bool fresh(uint32_t now) { return everLive && now - lastLiveAt <= STALE_MS; }
const ShuntLive& live() { return latest; }

float capacity() { return capacityAh > 0 ? capacityAh : NAN; }

float stateOfCharge(uint32_t now) {
  if (!fresh(now) || capacityAh <= 0) return NAN;
  return constrain(latest.remainingAh / capacityAh * 100.0f, 0.0f, 100.0f);
}

void printStatus(uint32_t now) {
  Serial.printf("[Shunt] address %u, %u good and %u bad replies\n", addr, goodReplies, badReplies);
  if (!fresh(now)) {
    Serial.println(everLive ? "[Shunt] stopped answering" : "[Shunt] no reply yet");
    return;
  }
  Serial.printf("[Shunt] %.2f V  %.2f A  direction %u  %.1f Ah left  %.0f C  output code %u\n", latest.volts,
                latest.amps, latest.direction, latest.remainingAh, latest.tempC, latest.outputState);
  if (capacityAh > 0) Serial.printf("[Shunt] capacity %.1f Ah, charge %.0f%%\n", capacityAh, stateOfCharge(now));
}

}  // namespace shunt
