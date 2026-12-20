#include "probe_filter.h"

#include <math.h>

ReadResult ProbeFilter::sample(float c, uint32_t now) {
  tick(now);

  // Written so that NaN fails the test too.
  if (!(c >= PROBE_MIN_C && c <= PROBE_MAX_C)) {
    failed(now);
    return ReadResult::OutOfRange;
  }
  if (c == PROBE_POWER_ON_C && !(everGood_ && fabsf(lastGood_ - c) <= spikeC_)) {
    failed(now);
    return ReadResult::PowerOnValue;
  }

  if (everGood_ && fabsf(c - lastGood_) > spikeC_) {
    if (spikePending_ && fabsf(c - spikeValue_) <= spikeC_) {
      // Two readings agree, so the change is real. Drop the old average.
      recentCount_ = 0;
      recentNext_ = 0;
    } else {
      spikePending_ = true;
      spikeValue_ = c;
      goodInARow_ = 0;
      counts_.spikes++;
      return ReadResult::HeldAsSpike;
    }
  }
  accept(c, now);
  return ReadResult::Accepted;
}

ReadResult ProbeFilter::failed(uint32_t now) {
  tick(now);
  goodInARow_ = 0;
  counts_.rejected++;
  return ReadResult::Failed;
}

void ProbeFilter::tick(uint32_t now) {
  if (trusted_ && now - lastGoodAt_ > staleAfterMs_) {
    trusted_ = false;
    goodInARow_ = 0;
    recentCount_ = 0;
    recentNext_ = 0;
    counts_.staleEvents++;
  }
}

float ProbeFilter::value() const {
  if (recentCount_ == 0) return NAN;
  float sum = 0;
  for (uint8_t i = 0; i < recentCount_; i++) sum += recent_[i];
  return sum / recentCount_ + offsetC_;
}

void ProbeFilter::accept(float c, uint32_t now) {
  spikePending_ = false;
  recent_[recentNext_] = c;
  recentNext_ = (recentNext_ + 1) % 3;
  if (recentCount_ < 3) recentCount_++;
  everGood_ = true;
  lastGood_ = c;
  lastGoodAt_ = now;
  counts_.accepted++;
  if (goodInARow_ < GOOD_READS_TO_TRUST) goodInARow_++;
  if (goodInARow_ >= GOOD_READS_TO_TRUST) trusted_ = true;
}
