// Talks to the Junctek KG-F over RS-485. Read only.
#pragma once
#include <Arduino.h>

#include "shunt_protocol.h"

namespace shunt {

void begin();
void poll(uint32_t now);

uint8_t address();
bool setAddress(uint8_t address);  // 1-99, saved
// Prints every reply exactly as received.
void setShowRaw(bool on);

bool fresh(uint32_t now);
const ShuntLive& live();
// Percent, or NAN when it isn't known.
float stateOfCharge(uint32_t now);
float capacity();  // Ah as set in the shunt, or NAN until it has been read
void printStatus(uint32_t now);

}  // namespace shunt
