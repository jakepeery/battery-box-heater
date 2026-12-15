#include "fan_control.h"

namespace {
constexpr float BATTERY_DEAD_BAND_F = 2.0f;
}

void FanControl::tick(const FanInputs& in, const Settings& set, uint32_t now) {
  if (!in.allowed) {
    fans_[0].on = fans_[1].on = false;
    battBackup_ = noAirBackup_ = hotWithFans_ = coolingWeak_ = false;
    why_ = "Turned off";
    return;
  }

  bool haveAir = false, haveBattery = false;
  float air = 0, battery = 0;
  for (uint8_t i = 0; i < 2; i++) {
    if (in.airUsable[i] && (!haveAir || in.airF[i] > air)) air = in.airF[i];
    haveAir = haveAir || in.airUsable[i];
  }
  for (uint8_t i = 0; i < 8; i++) {
    if (in.batteryUsable[i] && (!haveBattery || in.batteryF[i] > battery)) battery = in.batteryF[i];
    haveBattery = haveBattery || in.batteryUsable[i];
  }

  if (haveBattery) {
    if (battery > set[BATT_FAN]) battBackup_ = true;
    if (battery < set[BATT_FAN] - BATTERY_DEAD_BAND_F) battBackup_ = false;
    if (battery > set[FAN_NO_AIR]) noAirBackup_ = true;
    if (battery < set[FAN_NO_AIR] - BATTERY_DEAD_BAND_F) noAirBackup_ = false;
  }

  bool want[2] = {fans_[0].on, fans_[1].on};
  if (haveAir) {
    if (air < set[FAN_OFF]) want[0] = want[1] = false;
    if (air > set[FAN1_ON]) want[0] = true;
    if (air > set[FAN2_ON]) want[1] = true;
    why_ = want[0] || want[1] ? "Cooling the box air" : "Box air is cool enough";
  } else if (haveBattery) {
    want[0] = want[1] = noAirBackup_;
    why_ = noAirBackup_ ? "No air probe, so running on battery temperature" : "No air probe, batteries are cool";
  } else {
    why_ = "No working probes, so holding as they were";
  }
  if (haveBattery && battBackup_) {
    want[0] = want[1] = true;
    why_ = "A battery is hot";
  }

  for (uint8_t i = 0; i < 2; i++) {
    Fan& f = fans_[i];
    if (want[i] && !f.on) {
      f.on = true;
      f.startedAt = now;
    } else if (!want[i] && f.on && now - f.startedAt >= set.minutesMs(FAN_MIN_RUN)) {
      f.on = false;
    }
  }

  const bool hot = haveAir && air > set[AIR_HIGH] && fans_[0].on && fans_[1].on;
  if (hot && !hotWithFans_) hotSince_ = now;
  hotWithFans_ = hot;
  coolingWeak_ = hot && now - hotSince_ >= set.minutesMs(AIR_HIGH_TIME);
}
