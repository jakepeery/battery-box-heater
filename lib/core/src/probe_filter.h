// Decides whether one probe's readings can be trusted. One bad reading is thrown
// away and the last good value stays in use until it goes stale.
// Rules: docs/DESIGN.md, "Sensor reading rules".
#pragma once
#include <stdint.h>

#include "safety_limits.h"

enum class ReadResult : uint8_t { Accepted, HeldAsSpike, OutOfRange, PowerOnValue, Failed };

class ProbeFilter {
 public:
  struct Counts {
    uint32_t accepted = 0;
    uint32_t rejected = 0;
    uint32_t spikes = 0;
    uint32_t staleEvents = 0;
  };

  void setLimits(float spikeC, uint32_t staleAfterMs) {
    spikeC_ = spikeC;
    staleAfterMs_ = staleAfterMs;
  }

  // Added to value(). Readings are still checked as the probe sent them.
  void setOffset(float c) { offsetC_ = c; }
  float offset() const { return offsetC_; }

  // A reading that arrived intact from the probe.
  ReadResult sample(float c, uint32_t now);
  // The probe didn't answer, or its data was corrupt.
  ReadResult failed(uint32_t now);
  // Call regularly so a silent probe is noticed.
  void tick(uint32_t now);

  // True only when the value is recent and the probe has proved itself.
  bool usable(uint32_t now) const { return trusted_ && now - lastGoodAt_ <= staleAfterMs_; }
  // Average of the last 3 accepted readings, plus the offset. Check usable() first.
  float value() const;
  bool everRead() const { return everGood_; }
  float lastGood() const { return lastGood_; }
  uint32_t ageMs(uint32_t now) const { return now - lastGoodAt_; }
  const Counts& counts() const { return counts_; }
  // For troubleshooting. Readings and trust are left alone.
  void resetCounts() { counts_ = Counts(); }

 private:
  void accept(float c, uint32_t now);

  float spikeC_ = SPIKE_SLOW_C;
  uint32_t staleAfterMs_ = STALE_SLOW_MS;

  float offsetC_ = 0;

  float recent_[3] = {0, 0, 0};
  uint8_t recentCount_ = 0;
  uint8_t recentNext_ = 0;

  bool everGood_ = false;
  bool trusted_ = false;
  uint8_t goodInARow_ = 0;
  float lastGood_ = 0;
  uint32_t lastGoodAt_ = 0;

  bool spikePending_ = false;
  float spikeValue_ = 0;

  Counts counts_;
};
