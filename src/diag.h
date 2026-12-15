// How hard the controller is working, for the System page.
#pragma once
#include <Arduino.h>

namespace diag {

struct Report {
  uint8_t loopBusy = 0;       // percent of the last 10 s the main loop spent working
  uint32_t loopSlowestMs = 0;  // longest single pass since the start
  uint32_t requests = 0;      // API calls since the start
  uint32_t refused = 0;       // turned away because memory was low
  float requestMs = 0;        // recent average time to answer one
  uint32_t requestSlowestMs = 0;
  uint32_t loopStackFree = 0;  // bytes never used so far
  uint32_t webStackFree = 0;
};

void loopPass(uint32_t micros);              // main loop only
void request(uint32_t micros);               // web server task only
void refused();
Report report();

}  // namespace diag
