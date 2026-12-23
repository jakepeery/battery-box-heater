// The event log: a text file that survives restarts and web file updates.
// Hold StateLock to add events.
#pragma once
#include <Arduino.h>
#include <FS.h>

namespace events {

void begin();  // also prepares the log storage for the other logs
void add(const char* format, ...) __attribute__((format(printf, 1, 2)));
// Each line is: clock time (0 if it wasn't set), uptime in seconds, text. Tabs between.
constexpr char FILE_NOW[] = "/events.txt";
constexpr char FILE_OLD[] = "/events.old";

fs::FS& storage();
bool storageOk();
size_t storageUsed();      // as of the last measureStorage()
size_t measureStorage();   // slow, because it walks all the files
size_t storageTotal();
// Deletes every file in the log storage: events, the temperature log, and energy per hour and day.
void eraseAll();

}  // namespace events
