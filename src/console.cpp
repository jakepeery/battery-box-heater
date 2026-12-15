#include "console.h"

#include "outputs.h"
#include "sensors.h"
#include "shunt.h"

namespace console {

namespace {

constexpr uint8_t MAX_WORDS = 4;

char line[80];
size_t length = 0;
bool tooLong = false;
uint32_t csvEveryMs = 0;
uint32_t lastCsvAt = 0;

void help() {
  Serial.print(
      "\nProbes\n"
      "  scan                    find probes on both buses\n"
      "  temps                   every probe: raw, used, age, error counts\n"
      "  assign <#> <place>      save where a probe is. Places: p1-p4 b1-b8 airA airB\n"
      "  unassign <#>\n"
      "  csv <seconds|off>       print a CSV line every 1 to 3600 s\n"
      "Outputs (z1-z4 fan1 fan2 buzzer spare)\n"
      "  on <output> [seconds] [max plate F]   default 300 s, longest 7200 s\n"
      "  off [output]            no name turns everything off. The BOOT button does too.\n"
      "  A zone needs a working plate probe, and only one zone runs at a time.\n"
      "Battery shunt (read only)\n"
      "  shunt                   latest readings\n"
      "  shunt raw on|off        show replies exactly as received\n"
      "  shunt addr <1-99>       which unit to talk to\n"
      "Other\n"
      "  status                  outputs, memory, uptime\n\n");
}

void printTemps(uint32_t now) {
  Serial.println("\n #  bus address           place  raw F   used F   age s  accepted  no reply  corrupt  jumps  stale  last problem");
  for (uint8_t i = 0; i < sensors::count(); i++) {
    const sensors::Probe& p = sensors::at(i);
    const ProbeFilter::Counts& n = p.filter.counts();
    char rom[17], raw[10] = "--", used[10] = "--", age[12] = "--";
    sensors::romToText(p.rom, rom);
    if (p.hasRaw) snprintf(raw, sizeof raw, "%.1f", cToF(p.rawC));
    if (p.filter.usable(now)) snprintf(used, sizeof used, "%.1f", cToF(p.filter.value()));
    if (p.filter.everRead()) snprintf(age, sizeof age, "%u", p.filter.ageMs(now) / 1000);
    Serial.printf("%2u   %c  %s  %-5s %6s  %7s  %6s  %8u  %8u  %7u  %5u  %5u  %s%s%s\n", i, 'A' + p.bus, rom,
                  sensors::roleName(p.role), raw, used, age, n.accepted, p.noReply, p.corrupt, n.spikes, n.staleEvents,
                  p.lastProblem, p.found ? "" : " MISSING", p.missingPower ? " NO POWER WIRE" : "");
  }
  if (sensors::count() == 0) Serial.println("No probes found. Check the wiring, then type: scan");
  Serial.println();
}

// CSV lines start with "csv," so they can be filtered out of the rest of the log.
void printCsvHeader() {
  Serial.print("csv,seconds");
  for (uint8_t r = 0; r < sensors::ROLE_COUNT; r++) Serial.printf(",%s_F", sensors::roleName(r));
  for (uint8_t o = 0; o < OUT_COUNT; o++) Serial.printf(",%s", outputs::name(o));
  Serial.println(",volts,amps,direction,ah_left");
}

void printCsv(uint32_t now) {
  Serial.printf("csv,%u", now / 1000);
  for (uint8_t r = 0; r < sensors::ROLE_COUNT; r++) {
    const sensors::Probe* p = sensors::forRole(r);
    if (p && p->filter.usable(now)) {
      Serial.printf(",%.2f", cToF(p->filter.value()));
    } else {
      Serial.print(",");
    }
  }
  for (uint8_t o = 0; o < OUT_COUNT; o++) Serial.printf(",%u", outputs::on(o) ? 1 : 0);
  if (shunt::fresh(now)) {
    const ShuntLive& v = shunt::live();
    Serial.printf(",%.2f,%.2f,%u,%.2f\n", v.volts, v.amps, v.direction, v.remainingAh);
  } else {
    Serial.println(",,,,");
  }
}

void printStatus(uint32_t now) {
  Serial.printf("[Status] up %u s, free memory %u bytes (lowest %u)\n", now / 1000, ESP.getFreeHeap(),
                ESP.getMinFreeHeap());
  for (uint8_t o = 0; o < OUT_COUNT; o++) {
    if (outputs::on(o)) {
      Serial.printf("[Status] %-6s ON, %u s left\n", outputs::name(o), outputs::secondsLeft(o, now));
    } else {
      Serial.printf("[Status] %-6s off\n", outputs::name(o));
    }
  }
}

// Whole numbers only, so a typo like "3o0" is refused instead of read as 3.
bool parseWhole(const char* s, uint32_t lowest, uint32_t highest, uint32_t& out) {
  if (!s || !*s || strlen(s) > 6) return false;
  for (const char* p = s; *p; p++) {
    if (*p < '0' || *p > '9') return false;
  }
  out = strtoul(s, nullptr, 10);
  return out >= lowest && out <= highest;
}

void commandOn(const char* name, const char* secondsText, const char* maxText, uint32_t now) {
  const uint8_t out = name ? outputs::fromName(name) : static_cast<uint8_t>(OUT_COUNT);
  uint32_t seconds = TEST_DEFAULT_S, maxF = 115;
  if (out == OUT_COUNT || (secondsText && !parseWhole(secondsText, 1, TEST_MAX_S, seconds)) ||
      (maxText && !parseWhole(maxText, 40, 115, maxF))) {
    Serial.println("Use: on <z1-z4|fan1|fan2|buzzer|spare> [1-7200 seconds] [40-115 max plate F]");
    return;
  }
  if (const char* why = outputs::start(out, seconds, fToC(maxF), now)) {
    Serial.printf("[Outputs] %s refused: %s\n", outputs::name(out), why);
  } else if (isZone(out)) {
    Serial.printf("[Outputs] %s ON for %u s, or until the plate reaches %u F\n", outputs::name(out), seconds, maxF);
  } else {
    Serial.printf("[Outputs] %s ON for %u s\n", outputs::name(out), seconds);
  }
}

// Anything unclear turns everything off, because a typo must never leave a heater running.
void commandOff(const char* name) {
  const uint8_t out = name ? outputs::fromName(name) : static_cast<uint8_t>(OUT_COUNT);
  if (out != OUT_COUNT) {
    outputs::stop(out);
    return;
  }
  outputs::stopAll("stopped by hand");
  Serial.println(name ? "No output with that name, so everything was turned off" : "Everything is off");
}

void commandShunt(const char* what, const char* value, uint32_t now) {
  uint32_t a;
  if (!what) {
    shunt::printStatus(now);
  } else if (strcasecmp(what, "raw") == 0 && value) {
    shunt::setShowRaw(strcasecmp(value, "on") == 0);
    Serial.println("ok");
  } else if (strcasecmp(what, "addr") == 0 && parseWhole(value, 1, 99, a)) {
    Serial.println(shunt::setAddress(a) ? "saved" : "could not save");
  } else {
    Serial.println("Use: shunt, shunt raw on|off, or shunt addr <1-99>");
  }
}

void commandAssign(const char* indexText, uint8_t role) {
  uint32_t i;
  if (outputs::anyZoneOn()) {
    Serial.println("Turn the zone off first");
  } else if (!parseWhole(indexText, 0, 255, i) || i >= sensors::count()) {
    Serial.println("No probe with that number. Type: temps");
  } else if (sensors::assign(i, role)) {
    Serial.printf("[Sensors] probe %u is now %s\n", i,
                  role == sensors::UNASSIGNED ? "unassigned" : sensors::roleName(role));
  } else {
    Serial.println("[Sensors] could not save that");
  }
}

void commandCsv(const char* value, uint32_t now) {
  uint32_t seconds;
  if (value && strcasecmp(value, "off") == 0) {
    csvEveryMs = 0;
    Serial.println("ok");
  } else if (parseWhole(value, 1, 3600, seconds)) {
    csvEveryMs = seconds * 1000;
    lastCsvAt = now;
    printCsvHeader();
  } else {
    Serial.println("Use: csv <1-3600 seconds>, or csv off");
  }
}

void run(char* text, uint32_t now) {
  const char* word[MAX_WORDS] = {};
  uint8_t words = 0;
  bool extra = false;
  char* save = nullptr;
  for (char* t = strtok_r(text, " \t", &save); t; t = strtok_r(nullptr, " \t", &save)) {
    if (words < MAX_WORDS) {
      word[words++] = t;
    } else {
      extra = true;
    }
  }
  if (!words) return;
  const auto is = [&](const char* s) { return strcasecmp(word[0], s) == 0; };

  if (is("off")) {
    commandOff(word[1]);
  } else if (extra) {
    Serial.println("Too many words. Type: help");
  } else if (is("help") || is("?")) {
    help();
  } else if (is("on")) {
    commandOn(word[1], word[2], word[3], now);
  } else if (is("scan")) {
    if (outputs::anyZoneOn()) {
      Serial.println("Turn the zone off first");
    } else {
      sensors::scan();
    }
  } else if (is("temps")) {
    printTemps(now);
  } else if (is("assign")) {
    const uint8_t role = word[2] ? sensors::roleFromName(word[2]) : static_cast<uint8_t>(sensors::UNASSIGNED);
    if (role == sensors::UNASSIGNED) {
      Serial.println("Use: assign <#> <p1-p4|b1-b8|airA|airB>");
    } else {
      commandAssign(word[1], role);
    }
  } else if (is("unassign")) {
    commandAssign(word[1], sensors::UNASSIGNED);
  } else if (is("csv")) {
    commandCsv(word[1], now);
  } else if (is("shunt")) {
    commandShunt(word[1], word[2], now);
  } else if (is("status")) {
    printStatus(now);
  } else {
    Serial.println("Unknown command. Type: help");
  }
}

}  // namespace

void poll(uint32_t now) {
  for (int budget = 64; budget > 0 && Serial.available(); budget--) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') {
      line[length] = '\0';
      if (tooLong) {
        Serial.println("That line was too long, ignored");
      } else if (length) {
        Serial.printf("> %s\n", line);
        run(line, now);
      }
      length = 0;
      tooLong = false;
    } else if ((c == '\b' || c == 127) && length) {
      length--;
    } else if (c >= ' ' && c <= '~') {
      if (length < sizeof line - 1) {
        line[length++] = c;
      } else {
        tooLong = true;
      }
    }
  }
  if (csvEveryMs && now - lastCsvAt >= csvEveryMs) {
    lastCsvAt = now;
    printCsv(now);
  }
}

}  // namespace console
