#include "peers.h"

#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>

#include "net.h"

namespace peers {
namespace {

constexpr uint32_t ASK_EVERY_MS = 10000;
constexpr uint16_t CONNECT_TIMEOUT_MS = 2000;
constexpr uint16_t REPLY_TIMEOUT_MS = 3000;
constexpr uint32_t LOST_AFTER_S = 30;  // three missed tries
constexpr uint32_t STALE_AFTER_S = 30;  // a reading older than this is ignored, as both monitors advise
constexpr uint8_t MAX_NOTES = 4;

const char* const NAMES[COUNT] = {"Power monitor", "Solar monitor"};
const char* const KEYS[COUNT] = {"power", "solar"};
const char* const PATHS[COUNT] = {"/api/power", "/api/solar"};

SemaphoreHandle_t lock;
Reading state[COUNT];
uint32_t lastReplyAt[COUNT];
bool lostNoted[COUNT];
char notes[MAX_NOTES][120];
uint8_t noteCount = 0;

struct Guard {
  Guard() { xSemaphoreTake(lock, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(lock); }
};

// The caller holds the lock.
void note(const char* format, ...) __attribute__((format(printf, 1, 2)));
void note(const char* format, ...) {
  if (noteCount == MAX_NOTES) {
    memmove(notes[0], notes[1], sizeof notes[0] * (MAX_NOTES - 1));
    noteCount--;
  }
  va_list args;
  va_start(args, format);
  vsnprintf(notes[noteCount++], sizeof notes[0], format, args);
  va_end(args);
}

float number(JsonVariantConst v) { return v.is<float>() ? v.as<float>() : NAN; }

// Fills r from the reply. nullptr when it made sense, or why not.
const char* parse(Which w, const String& body, Reading& r) {
  JsonDocument doc;
  if (deserializeJson(doc, body)) return "its reply wasn't JSON";
  r.simulated = doc["simulated"] | false;
  if (w == Power) {
    JsonObjectConst b = doc["battery"];
    if (b.isNull()) return "its reply had no battery readings";
    r.shuntAgeS = b["ageSeconds"] | 0u;
    const bool fresh = (b["fresh"] | false) && r.shuntAgeS <= STALE_AFTER_S;
    r.volts = fresh ? number(b["volts"]) : NAN;
    r.amps = fresh ? number(b["amps"]) : NAN;
    r.soc = fresh ? number(b["soc"]) : NAN;
  } else {
    JsonObjectConst t = doc["total"];
    if (t.isNull()) return "its reply had no solar total";
    r.complete = t["complete"] | false;
    r.panelWatts = number(t["panelWatts"]);
    r.chargeAmps = number(t["chargeAmps"]);
    r.todayKwh = number(t["todayKwh"]);
  }
  return nullptr;
}

// Runs in the peers task, never holding the lock while waiting on the network.
void ask(Which w) {
  char address[ADDRESS_SIZE];
  {
    Guard g;
    strlcpy(address, state[w].address, sizeof address);
  }
  if (!address[0]) return;

  Reading got;
  const char* why = nullptr;
  if (net::info().state != WifiState::Connected) {  // the WiFi task's view, not the library's
    why = "the heater isn't on WiFi";
  } else {
    WiFiClient client;
    HTTPClient http;
    http.setConnectTimeout(CONNECT_TIMEOUT_MS);
    http.setTimeout(REPLY_TIMEOUT_MS);
    http.setReuse(false);
    const String url = String("http://") + address + PATHS[w];
    if (!http.begin(client, url)) {
      why = "the address isn't usable";
    } else {
      const int code = http.GET();
      if (code > 0) net::heardOther();
      if (code < 0) {
        why = code == HTTPC_ERROR_CONNECTION_REFUSED ? "no answer at that address" : "no reply";
      } else if (code != 200) {
        why = code == 404 ? "that address isn't this kind of device" : "it answered with an error";
      } else {
        why = parse(w, http.getString(), got);
      }
      http.end();
    }
  }

  Guard g;
  Reading& r = state[w];
  if (strcmp(r.address, address) != 0) return;  // the address changed while asking
  const uint32_t now = millis();
  if (!why) {
    const bool first = !r.everAnswered;
    const bool back = lostNoted[w];
    strlcpy(got.address, r.address, sizeof got.address);
    got.answering = got.everAnswered = true;
    r = got;
    lastReplyAt[w] = now;
    lostNoted[w] = false;
    if (first) note("%s at %s answered%s", NAMES[w], address, r.simulated ? ", with simulated readings" : "");
    else if (back) note("%s at %s is answering again", NAMES[w], address);
    return;
  }
  strlcpy(r.why, why, sizeof r.why);
  const uint32_t silentS = (now - lastReplyAt[w]) / 1000;
  r.lastReplyAgeS = silentS;
  if (silentS >= LOST_AFTER_S && !lostNoted[w]) {
    // Old readings go: nothing should show them as current.
    const bool ever = r.everAnswered;
    Reading blank;
    strlcpy(blank.address, r.address, sizeof blank.address);
    strlcpy(blank.why, why, sizeof blank.why);
    blank.everAnswered = ever;
    blank.lastReplyAgeS = silentS;
    r = blank;
    lostNoted[w] = true;
    note("%s at %s %s: %s", NAMES[w], address, ever ? "stopped answering" : "isn't answering", why);
  }
}

void task(void*) {
  for (;;) {
    for (uint8_t w = 0; w < COUNT; w++) ask(static_cast<Which>(w));
    vTaskDelay(pdMS_TO_TICKS(ASK_EVERY_MS));
  }
}

bool usableAddress(const char* a) {
  if (strlen(a) >= ADDRESS_SIZE) return false;
  for (const char* p = a; *p; p++) {
    if (!isalnum(static_cast<unsigned char>(*p)) && *p != '.' && *p != '-' && *p != ':') return false;
  }
  return true;
}

}  // namespace

void begin() {
  lock = xSemaphoreCreateMutex();
  Preferences prefs;
  if (prefs.begin("peers", true)) {
    for (uint8_t w = 0; w < COUNT; w++) {
      if (prefs.isKey(KEYS[w])) prefs.getString(KEYS[w], state[w].address, ADDRESS_SIZE);
    }
    prefs.end();
  }
  const uint32_t now = millis();
  for (uint8_t w = 0; w < COUNT; w++) lastReplyAt[w] = now;
  xTaskCreatePinnedToCore(task, "peers", 6144, nullptr, 1, nullptr, 0);
}

const char* name(Which w) { return NAMES[w]; }

Reading read(Which w) {
  Guard g;
  Reading r = state[w];
  if (r.answering) r.lastReplyAgeS = (millis() - lastReplyAt[w]) / 1000;
  return r;
}

const char* setAddress(Which w, const char* address) {
  if (strncmp(address, "http://", 7) == 0) address += 7;
  char clean[ADDRESS_SIZE];
  strlcpy(clean, address, sizeof clean);
  const size_t n = strlen(clean);
  if (n && clean[n - 1] == '/') clean[n - 1] = 0;
  if (strlen(address) >= ADDRESS_SIZE || !usableAddress(clean)) {
    return "Use an IP address or a name. Letters, numbers, dots, dashes and : only";
  }
  Preferences prefs;
  if (!prefs.begin("peers", false)) return "Couldn't save it";
  const bool saved = clean[0] ? prefs.putString(KEYS[w], clean) > 0 : (prefs.remove(KEYS[w]), true);
  prefs.end();
  if (!saved) return "Couldn't save it";
  Guard g;
  if (strcmp(state[w].address, clean) == 0) return nullptr;
  state[w] = Reading();
  strlcpy(state[w].address, clean, ADDRESS_SIZE);
  strlcpy(state[w].why, clean[0] ? "not asked yet" : "", sizeof state[w].why);
  lastReplyAt[w] = millis();
  lostNoted[w] = false;
  if (clean[0]) note("%s address set to %s", NAMES[w], clean);
  else note("%s turned off", NAMES[w]);
  return nullptr;
}

bool takeNote(char* out, size_t size) {
  Guard g;
  if (!noteCount) return false;
  strlcpy(out, notes[0], size);
  memmove(notes[0], notes[1], sizeof notes[0] * (MAX_NOTES - 1));
  noteCount--;
  return true;
}

void addStatus(JsonObject o) {
  for (uint8_t i = 0; i < COUNT; i++) {
    const Which w = static_cast<Which>(i);
    const Reading r = read(w);
    JsonObject p = o[KEYS[i]].to<JsonObject>();
    p["address"] = String(r.address);
    if (!r.address[0]) continue;
    p["answering"] = r.answering;
    if (r.everAnswered) p["lastReplySeconds"] = r.lastReplyAgeS;
    if (!r.answering) p["why"] = String(r.why);
    if (!r.answering) continue;
    p["simulated"] = r.simulated;
    auto put = [](JsonVariant v, float x) { if (!isnan(x)) v.set(x); else v.set(nullptr); };
    if (w == Power) {
      put(p["volts"], r.volts);
      put(p["amps"], r.amps);
      put(p["soc"], r.soc);
      p["shuntAgeSeconds"] = r.shuntAgeS;
    } else {
      put(p["panelWatts"], r.panelWatts);
      put(p["chargeAmps"], r.chargeAmps);
      put(p["todayKwh"], r.todayKwh);
      p["complete"] = r.complete;
    }
  }
}

}  // namespace peers
