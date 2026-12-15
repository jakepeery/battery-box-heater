#include "alerts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
constexpr uint32_t CHIRP_MS = 120;
constexpr uint32_t BEEP_MS = 150;
constexpr uint32_t WARN_EVERY_MS = 5UL * 60UL * 1000UL;
const char* const NAMES[] = {"battery-hot", "plate-hot",   "heater-stuck-on", "bus-lost",   "cooling-weak",
                             "probe-fault", "probe-stuck", "loose-probe",     "not-heating", "following",
                             "long-run",    "drain-limit", "staying-cold"};
static_assert(sizeof NAMES / sizeof NAMES[0] == static_cast<size_t>(AlertKind::Count), "one name per kind");
}  // namespace

const char* alertKindName(AlertKind k) { return k < AlertKind::Count ? NAMES[static_cast<uint8_t>(k)] : "?"; }

Alert* AlertList::findSlot(AlertKind kind, uint8_t index) {
  for (Alert& a : list_) {
    if (a.kind == kind && a.index == index) return &a;
  }
  return nullptr;
}

const Alert* AlertList::find(AlertKind kind, uint8_t index) const {
  return const_cast<AlertList*>(this)->findSlot(kind, index);
}

AlertList::Change AlertList::set(AlertKind kind, uint8_t index, bool active, uint32_t clock) {
  if (Alert* a = findSlot(kind, index)) {
    if (a->active == active) return Change::None;
    a->active = active;
    return Change::Updated;
  }
  if (!active) return Change::None;
  Alert fresh;
  fresh.kind = kind;
  fresh.index = index;
  fresh.active = true;
  fresh.since = clock;
  for (Alert& a : list_) {
    if (a.kind == AlertKind::Count) {
      a = fresh;
      return Change::Raised;
    }
  }
  // Full: make room by dropping something less important that's already over.
  for (Alert& a : list_) {
    if (!a.active) {
      a = fresh;
      return Change::Raised;
    }
  }
  if (isUrgent(kind)) {
    for (Alert& a : list_) {
      if (!isUrgent(a.kind)) {
        a = fresh;
        return Change::Raised;
      }
    }
  }
  return Change::None;
}

bool AlertList::silence(AlertKind kind, uint8_t index) {
  Alert* a = findSlot(kind, index);
  if (a) a->silenced = true;
  return a != nullptr;
}

uint8_t AlertList::silenceActive() {
  uint8_t n = 0;
  for (Alert& a : list_) {
    if (a.kind == AlertKind::Count || !a.active || a.silenced) continue;
    a.silenced = true;
    n++;
  }
  return n;
}

bool AlertList::clear(AlertKind kind, uint8_t index) {
  Alert* a = findSlot(kind, index);
  if (a) *a = Alert();
  return a != nullptr;
}

void AlertList::restore(const Alert& saved) {
  if (saved.kind >= AlertKind::Count || findSlot(saved.kind, saved.index)) return;
  for (Alert& a : list_) {
    if (a.kind != AlertKind::Count) continue;
    a = saved;
    a.active = false;  // the checks decide that again
    return;
  }
}

bool AlertList::urgentSounding() const {
  for (const Alert& a : list_) {
    if (a.kind < AlertKind::Count && a.active && !a.silenced && isUrgent(a.kind)) return true;
  }
  return false;
}

bool AlertList::warningSounding() const {
  for (const Alert& a : list_) {
    if (a.kind < AlertKind::Count && a.active && !a.silenced && !isUrgent(a.kind)) return true;
  }
  return false;
}

uint8_t AlertList::count() const {
  uint8_t n = 0;
  for (const Alert& a : list_) n += a.kind < AlertKind::Count;
  return n;
}

void alertId(AlertKind kind, uint8_t index, char* out, size_t size) {
  snprintf(out, size, "%s-%u", alertKindName(kind), index + 1u);
}

bool alertFromId(const char* id, AlertKind& kind, uint8_t& index) {
  const char* dash = strrchr(id, '-');
  if (!dash || dash[1] < '1' || dash[1] > '9' || strlen(dash + 1) > 2) return false;
  const size_t n = dash - id;
  for (uint8_t k = 0; k < static_cast<uint8_t>(AlertKind::Count); k++) {
    if (strlen(NAMES[k]) != n || strncmp(id, NAMES[k], n) != 0) continue;
    kind = static_cast<AlertKind>(k);
    index = static_cast<uint8_t>(atoi(dash + 1) - 1);
    return true;
  }
  return false;
}

void BuzzerPattern::chirp(uint32_t now) {
  chirping_ = true;
  chirpAt_ = now;
}

bool BuzzerPattern::tick(bool urgent, bool warning, uint32_t now) {
  if (urgent) {
    chirping_ = false;
    return (now / BEEP_MS) % 2 == 0;
  }
  if (!warning) {
    warned_ = false;
  } else if (!warned_ || now - warnedAt_ >= WARN_EVERY_MS) {
    warned_ = true;
    warnedAt_ = now;
    chirp(now);
  }
  if (chirping_ && now - chirpAt_ >= CHIRP_MS) chirping_ = false;
  return chirping_;
}
