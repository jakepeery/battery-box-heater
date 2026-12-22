// Temperature probes: finds them on both buses, reads them, and remembers which
// one belongs where (by address, never by the order they're found).
#pragma once
#include <Arduino.h>

#include "output_test.h"
#include "probe_filter.h"

namespace sensors {

// Where a probe belongs. Plates come first, then batteries, then box air.
enum Role : uint8_t { PLATE1 = 0, BATT1 = 4, AIR_A = 12, AIR_B = 13, ROLE_COUNT = 14, UNASSIGNED = 255 };

struct Probe {
  uint8_t rom[8] = {};
  uint8_t bus = 0;  // 0 = A, 1 = B
  uint8_t role = UNASSIGNED;
  bool found = false;         // answered the last scan
  bool missingPower = false;  // running without its power wire
  bool hasRaw = false;
  float rawC = 0;  // last intact reading, before any filtering
  const char* lastProblem = "";
  uint32_t noReply = 0;
  uint32_t corrupt = 0;
  ProbeFilter filter;
};

void begin();
// Finds probes. Keeps the history of any it already knows. Every probe found is saved and
// stays on the list, answering or not, until it's removed. Takes about 0.2 s.
void scan();
// Call every loop. Starts a conversion every 2 s and reads the results.
void poll(uint32_t now);

uint8_t count();
Probe& at(uint8_t index);
// nullptr if nothing is assigned to the role.
Probe* forRole(uint8_t role);
// Saves the assignment. Any probe that had the role loses it.
bool assign(uint8_t index, uint8_t role);
// By address, for a probe that may not be connected right now.
bool assignRom(const uint8_t rom[8], uint8_t role);
// Takes a probe off the list and clears its saved place and offset. Indexes after it move down by one.
// One that's still connected comes back at the next scan.
bool remove(uint8_t index);
// Saves a correction for a probe that reads high or low. It belongs to the address, so it
// follows the probe to any place. False if it's over PROBE_OFFSET_MAX_C or can't be saved.
bool setOffset(const uint8_t rom[8], float c);
float savedOffset(const uint8_t rom[8]);
// Zeroes every probe's reading counts and last problem, as a restart does. Readings carry on.
void resetCounts();

const char* roleName(uint8_t role);
uint8_t roleFromName(const char* name);  // UNASSIGNED if unknown
void romToText(const uint8_t rom[8], char out[17]);
bool romFromText(const char* text, uint8_t rom[8]);  // false if it isn't a valid DS18B20 address

void fillZoneTemps(ZoneTemps zones[ZONE_COUNT], uint32_t now);

}  // namespace sensors
