#include "events.h"

#include <LittleFS.h>

#include <vector>

#include "wall_clock.h"

namespace events {

namespace {
constexpr size_t ROTATE_AT = 12000;  // two files of this size hold well over 200 events
fs::LittleFSFS logs;
bool ok = false;
size_t used = 0;
}  // namespace

void begin() {
  ok = logs.begin(true, "/logs", 8, "logs");
  if (!ok) Serial.println("[Log] can't use the log storage, so nothing will be recorded");
  measureStorage();
}

fs::FS& storage() { return logs; }
bool storageOk() { return ok; }
size_t storageUsed() { return used; }
size_t measureStorage() { return used = ok ? logs.usedBytes() : 0; }
size_t storageTotal() { return ok ? logs.totalBytes() : 0; }

void eraseAll() {
  if (!ok) return;
  std::vector<String> names;  // collected first, so removing doesn't upset the listing
  File root = logs.open("/");
  for (String name = root.getNextFileName(); name.length(); name = root.getNextFileName()) names.push_back(name);
  root.close();
  for (const String& name : names) {
    if (!logs.remove(name)) Serial.printf("[Log] could not delete %s\n", name.c_str());
  }
  Serial.printf("[Log] erased %u files\n", static_cast<unsigned>(names.size()));
  measureStorage();
}

void add(const char* format, ...) {
  char text[160];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof text, format, args);
  va_end(args);
  for (char* p = text; *p; p++) {
    if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
  }
  Serial.printf("[Event] %s\n", text);
  if (!ok) return;
  File f = logs.open(FILE_NOW, FILE_APPEND, true);
  if (!f) return;
  f.printf("%u\t%lu\t%s\n", wallclock::now(), millis() / 1000, text);
  const size_t size = f.size();
  f.close();
  if (size > ROTATE_AT) {
    logs.remove(FILE_OLD);
    logs.rename(FILE_NOW, FILE_OLD);
  }
}

}  // namespace events
