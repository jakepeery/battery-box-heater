// The main loop and the web server run as separate tasks. Anything that reads or
// changes the controller's state holds this lock while it does.
#pragma once
#include <Arduino.h>

class StateLock {
 public:
  static void begin() { mutex() = xSemaphoreCreateRecursiveMutex(); }
  StateLock() { xSemaphoreTakeRecursive(mutex(), portMAX_DELAY); }
  ~StateLock() { xSemaphoreGiveRecursive(mutex()); }
  StateLock(const StateLock&) = delete;
  StateLock& operator=(const StateLock&) = delete;

 private:
  static SemaphoreHandle_t& mutex() {
    static SemaphoreHandle_t m = nullptr;
    return m;
  }
};
