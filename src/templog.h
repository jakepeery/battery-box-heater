// One record a minute of every temperature, target, output, and the battery bank,
// kept for 14 days. Rules: docs/DESIGN.md, "Temperature log".
#pragma once
#include <Arduino.h>

#include <memory>

namespace templog {

void begin();
// Call about once a second, holding StateLock.
void tick(uint32_t now);
void save();  // every 10 minutes, and before a planned restart

// Writes the log as CSV, a piece at a time, so it never has to fit in memory.
class CsvReader {
 public:
  // Averages each `stepMinutes` into one line. Create while holding StateLock.
  CsvReader(uint32_t fromClock, uint16_t stepMinutes);
  ~CsvReader();
  size_t read(uint8_t* buf, size_t size);  // 0 at the end

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace templog
