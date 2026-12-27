// Reads the trailer's other two boards over WiFi: the power monitor (battery) and the solar
// monitor. Display only for now: nothing here feeds heater control. docs/DESIGN.md,
// "Other trailer devices".
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace peers {

enum Which : uint8_t { Power, Solar, COUNT };

constexpr size_t ADDRESS_SIZE = 64;

struct Reading {
  char address[ADDRESS_SIZE] = "";  // empty = not set up
  bool answering = false;
  bool everAnswered = false;
  uint32_t lastReplyAgeS = 0;  // seconds since the last good reply
  char why[64] = "";           // why the last try failed
  bool simulated = false;
  // Power monitor (battery shunt). NAN when unknown.
  float volts = NAN, amps = NAN, soc = NAN;
  uint32_t shuntAgeS = 0;
  // Solar monitor. NAN when unknown.
  float panelWatts = NAN, chargeAmps = NAN, todayKwh = NAN;
  bool complete = false;
};

void begin();
const char* name(Which w);
// A copy, safe to use from any task.
Reading read(Which w);
// nullptr when saved, or why the address was refused. Empty turns that device off.
const char* setAddress(Which w, const char* address);
bool takeNote(char* out, size_t size);
void addStatus(JsonObject o);

}  // namespace peers
