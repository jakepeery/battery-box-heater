// The alert list and the buzzer pattern. One alert is one problem in one place.
// Rules: docs/DESIGN.md, "Alarms".
#pragma once
#include <stddef.h>
#include <stdint.h>

enum class AlertKind : uint8_t {
  // Urgent
  BatteryHot, PlateHot, StuckOn, BusLost, CoolingWeak,
  // Warnings
  ProbeFault, ProbeStuck, LooseProbe, NotHeating, Following, LongRun, DrainLimit, StayingCold,
  Count
};

constexpr bool isUrgent(AlertKind k) { return k <= AlertKind::CoolingWeak; }
const char* alertKindName(AlertKind k);  // for ids, such as "battery-hot"

struct Alert {
  AlertKind kind = AlertKind::Count;  // Count marks an empty slot
  uint8_t index = 0;                  // which battery, zone, probe, or bus
  bool active = false;                // the problem is there right now
  bool silenced = false;
  uint32_t since = 0;  // clock time it was raised, or 0 if the clock wasn't set
};

class AlertList {
 public:
  static constexpr uint8_t MAX = 48;
  enum class Change : uint8_t { None, Raised, Updated };

  // Reports whether a problem exists right now. Raised means a new alert was listed.
  Change set(AlertKind kind, uint8_t index, bool active, uint32_t clock);
  bool silence(AlertKind kind, uint8_t index);
  // Silences everything active. Returns how many.
  uint8_t silenceActive();
  // Takes it off the list. If the problem is still there, the next set() raises it again.
  bool clear(AlertKind kind, uint8_t index);

  const Alert* find(AlertKind kind, uint8_t index) const;
  const Alert& at(uint8_t slot) const { return list_[slot]; }
  // For putting saved alerts back at startup.
  void restore(const Alert& a);

  bool urgentSounding() const;
  bool warningSounding() const;
  uint8_t count() const;

 private:
  Alert* findSlot(AlertKind kind, uint8_t index);
  Alert list_[MAX];
};

// "battery-hot-3". The number is index + 1.
void alertId(AlertKind kind, uint8_t index, char* out, size_t size);
bool alertFromId(const char* id, AlertKind& kind, uint8_t& index);

// Turns the alert state into on/off beeps.
class BuzzerPattern {
 public:
  void chirp(uint32_t now);  // one short beep, for startup
  bool tick(bool urgent, bool warning, uint32_t now);

 private:
  bool chirping_ = false;
  uint32_t chirpAt_ = 0;
  bool warned_ = false;
  uint32_t warnedAt_ = 0;
};
