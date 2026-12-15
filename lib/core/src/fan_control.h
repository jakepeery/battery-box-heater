// The bench fans, run by box air temperature. Rules: docs/DESIGN.md, "Fans".
#pragma once
#include <stdint.h>

#include "settings.h"

struct FanInputs {
  bool allowed = false;  // the global mode allows fans
  bool airUsable[2] = {};
  float airF[2] = {};
  bool batteryUsable[8] = {};
  float batteryF[8] = {};
};

class FanControl {
 public:
  void tick(const FanInputs& in, const Settings& set, uint32_t now);
  bool on(uint8_t fan) const { return fans_[fan].on; }
  const char* why() const { return why_; }
  // The air stayed too hot with both fans running.
  bool coolingWeak() const { return coolingWeak_; }

 private:
  struct Fan {
    bool on = false;
    uint32_t startedAt = 0;
  };
  Fan fans_[2];
  bool battBackup_ = false;
  bool noAirBackup_ = false;
  bool hotWithFans_ = false;
  uint32_t hotSince_ = 0;
  bool coolingWeak_ = false;
  const char* why_ = "";
};
