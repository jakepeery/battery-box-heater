#include "shunt_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t shuntChecksum(const int64_t* values, uint8_t count) {
  int64_t sum = 0;
  for (uint8_t i = 0; i < count; i++) sum += values[i];
  const int64_t r = sum % 255;
  return static_cast<uint8_t>((r < 0 ? r + 255 : r) + 1);
}

size_t buildShuntRequest(char* buf, size_t size, uint8_t address, ShuntRead what) {
  const int64_t value = 1;
  const int n = snprintf(buf, size, ":R%u=%u,%u,1,\r\n", static_cast<unsigned>(what), static_cast<unsigned>(address),
                         static_cast<unsigned>(shuntChecksum(&value, 1)));
  return (n > 0 && static_cast<size_t>(n) < size) ? static_cast<size_t>(n) : 0;
}

// Reads digits and moves past them. Longer numbers than the shunt ever sends are refused.
static bool readNumber(const char*& p, int64_t& out) {
  const bool negative = *p == '-';
  if (negative) p++;
  int64_t v = 0;
  uint8_t digits = 0;
  while (*p >= '0' && *p <= '9') {
    if (++digits > 12) return false;
    v = v * 10 + (*p - '0');
    p++;
  }
  out = negative ? -v : v;
  return digits > 0;
}

bool parseShuntReply(const char* text, ShuntReply& out) {
  out = ShuntReply();
  const char* p = strstr(text, ":r");
  if (!p) return false;
  p += 2;

  int64_t function = 0, address = 0, checksum = 0;
  if (!readNumber(p, function) || function > 99 || function < 0 || *p++ != '=') return false;
  if (!readNumber(p, address) || address > 99 || address < 0 || *p++ != ',') return false;
  if (!readNumber(p, checksum) || *p++ != ',') return false;

  while (*p && *p != '\r' && *p != '\n') {
    if (out.count >= ShuntReply::MAX_VALUES) return false;
    if (!readNumber(p, out.values[out.count])) return false;
    out.count++;
    if (*p == ',') {
      p++;
    } else if (*p && *p != '\r' && *p != '\n') {
      return false;
    }
  }
  out.function = static_cast<uint8_t>(function);
  out.address = static_cast<uint8_t>(address);
  out.checksumOk = out.count > 0 && shuntChecksum(out.values, out.count) == checksum;
  return out.count > 0;
}

bool decodeShuntLive(const ShuntReply& r, ShuntLive& out) {
  if (!r.checksumOk || r.function != static_cast<uint8_t>(ShuntRead::Live) || r.count < 12) return false;
  out.volts = r.values[0] / 100.0f;
  out.amps = r.values[1] / 100.0f;
  out.remainingAh = r.values[2] / 1000.0f;
  out.usedAh = r.values[3] / 1000.0f;
  out.tempC = static_cast<float>(r.values[6] - 100);
  out.outputState = static_cast<uint8_t>(r.values[8]);
  out.direction = static_cast<uint8_t>(r.values[9]);
  return true;
}

bool decodeShuntCapacity(const ShuntReply& r, float& capacityAh) {
  if (!r.checksumOk || r.function != static_cast<uint8_t>(ShuntRead::Settings) || r.count < 9) return false;
  if (r.values[8] <= 0) return false;
  capacityAh = r.values[8] / 10.0f;
  return true;
}
