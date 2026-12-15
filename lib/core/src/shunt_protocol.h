// Junctek KG-F text protocol, read only. docs/DESIGN.md, "Battery shunt".
// The protocol can also change settings and switch the shunt's output. There is
// deliberately no way to build those commands here.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum class ShuntRead : uint8_t { Live = 50, Settings = 51 };

struct ShuntReply {
  static constexpr uint8_t MAX_VALUES = 20;
  uint8_t function = 0;
  uint8_t address = 0;
  bool checksumOk = false;
  uint8_t count = 0;
  int64_t values[MAX_VALUES] = {};  // everything after the checksum
};

struct ShuntLive {
  float volts = 0;
  float amps = 0;  // always positive; see direction
  float remainingAh = 0;
  float usedAh = 0;
  float tempC = 0;
  uint8_t outputState = 0;  // 0 = on
  uint8_t direction = 0;    // 0 or 1; which one is charging is still to be confirmed
};

uint8_t shuntChecksum(const int64_t* values, uint8_t count);
// Writes ":R50=1,2,1,\r\n" and returns its length, or 0 if it doesn't fit.
size_t buildShuntRequest(char* buf, size_t size, uint8_t address, ShuntRead what);
// Returns false if the text isn't a reply at all. Check checksumOk before using values.
bool parseShuntReply(const char* text, ShuntReply& out);
bool decodeShuntLive(const ShuntReply& reply, ShuntLive& out);
bool decodeShuntCapacity(const ShuntReply& reply, float& capacityAh);
