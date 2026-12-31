#include "net.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <lwip/icmp.h>
#include <lwip/inet_chksum.h>
#include <lwip/ip4.h>
#include <lwip/sockets.h>

#include "wall_clock.h"
#include "lock.h"
#include "outputs.h"

namespace net {

namespace {

constexpr char DEFAULT_AP_NAME[] = "battery_heater";
constexpr uint32_t APPLY_DELAY_MS = 2000;
constexpr uint32_t REBOOT_MAGIC = 0x57494649;
constexpr uint8_t MAX_FOUND = 20;
constexpr uint32_t SCAN_LIMIT_MS = 20000;
constexpr uint8_t MAX_NOTES = 3;
constexpr uint32_t PING_WAIT_MS = 1000;
constexpr uint16_t PING_ID = 0x4248;

struct Saved {
  char apName[33] = "";
  char apPassword[64] = "";
  char name[33] = "";
  char password[64] = "";
  bool apOnly = false;
  bool proven = false;  // this name and password have worked
  // The network saved before this one. Kept only if it worked, and tried before the
  // controller's own network when this one can't be joined.
  char prevName[33] = "";
  char prevPassword[64] = "";
};

// Survives a software restart, but not a power loss.
RTC_NOINIT_ATTR uint32_t rebootMark;

SemaphoreHandle_t mutex;
struct Guard {
  Guard() { xSemaphoreTake(mutex, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(mutex); }
};

// Guarded by the mutex.
Saved saved;
Info current;
bool changed = false;
uint32_t changedAt = 0;
bool scanWanted = false;
bool scanning = false;
Found found[MAX_FOUND];
uint8_t foundCount = 0;
// A new trailer network being tried. before holds the settings to go back to.
bool trying = false;
bool tryLeftOld = false;  // the old connection has ended, so a join is to the new network
uint32_t tryStartedAt = 0;
Saved before;
// Lines for the event log. The WiFi task can't add them itself: it would need StateLock while
// holding the mutex, and the web server's task takes them the other way round.
char notes[MAX_NOTES][120];
uint8_t noteCount = 0;

volatile bool rebootHeld = false;
// Set by the WiFi library's task, cleared by ours.
volatile bool joinFailed = false;
volatile bool joinHeard = false;
volatile uint8_t lastReason = 0;  // why the last join failed
volatile bool associated = false;  // an access point let it in, since the try started
volatile bool otherHeard = false;  // set by any task, cleared by ours
bool wifiReboot = false;
// Only the WiFi task uses these.
WifiPolicy policy;
RoamPolicy roam;
RouterCheck router;
char joinedName[33] = "";  // the network router is about
uint32_t scanStartedAt = 0;
bool roamLook = false;  // this scan is for a stronger access point

void save(const char* key, const char* value) {
  Preferences prefs;
  if (!prefs.begin("net", false)) return;
  prefs.putString(key, value);
  prefs.end();
}

// The caller holds the mutex.
void saveProven() {
  Preferences prefs;
  if (!prefs.begin("net", false)) return;
  prefs.putBool("proven", saved.proven);
  prefs.end();
}

// The caller holds the mutex.
void savePrevious() {
  save("prevName", saved.prevName);
  save("prevPass", saved.prevPassword);
}

// A network that has worked becomes the previous one when another is saved. The caller holds
// the mutex.
void keepAsPrevious(const Saved& old) {
  if (!old.proven || !old.name[0]) return;
  strlcpy(saved.prevName, old.name, sizeof saved.prevName);
  strlcpy(saved.prevPassword, old.password, sizeof saved.prevPassword);
  savePrevious();
}

void markChanged() {
  changed = true;
  changedAt = millis();
}

const char* stateName(WifiState s) {
  switch (s) {
    case WifiState::Connected: return "connected";
    case WifiState::Connecting: return "connecting";
    case WifiState::ApSetup: return "own network";
    case WifiState::ApOnly: return "own network only";
  }
  return "?";
}

// Runs in the WiFi library's own task. Says which access point refused or dropped us, and why.
void logLink(WiFiEvent_t event, WiFiEventInfo_t info) {
  const bool joined = event == ARDUINO_EVENT_WIFI_STA_CONNECTED;
  const uint8_t* a = joined ? info.wifi_sta_connected.bssid : info.wifi_sta_disconnected.bssid;
  char address[18];
  snprintf(address, sizeof address, "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
  if (joined) {
    associated = true;
    Serial.printf("[WiFi] joined access point %s, channel %u\n", address, info.wifi_sta_connected.channel);
    return;
  }
  const uint8_t reason = info.wifi_sta_disconnected.reason;
  if (reason == WIFI_REASON_ASSOC_LEAVE) return;  // we ended it ourselves
  if (reason != WIFI_REASON_NO_AP_FOUND) joinHeard = true;
  joinFailed = true;
  lastReason = reason;
  Serial.printf("[WiFi] not joined to %s: %s (%u)\n", address,
                WiFi.disconnectReasonName(static_cast<wifi_err_reason_t>(reason)), reason);
}

// Above roughly 10 dBm, some ESP32s slowly turn their own transmit power down by 30 to 40 dB, then
// jump back (github.com/espressif/esp-idf/issues/19621). The library takes a limit only once the
// radio is on, so this follows every WiFi.mode().
void limitPower() {
  if (!WiFi.setTxPower(WIFI_POWER_8_5dBm)) Serial.println("[WiFi] couldn't limit the transmit power");
}

void startStation(const Saved& s) {
  WiFi.softAPdisconnect(true);
  WiFi.setHostname(HOSTNAME);
  WiFi.mode(WIFI_STA);
  limitPower();
  WiFi.setSleep(false);  // power saving causes drops on many routers
  WiFi.setAutoReconnect(false);  // it skips some failures, and would interrupt our own retries
  // Join the strongest access point, not the first one heard.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.disconnect();
  WiFi.begin(s.name, s.password);
}

// Copies the names from a finished scan. The caller holds the mutex.
void keepFound(int16_t n) {
  foundCount = 0;
  for (int16_t i = 0; i < n && foundCount < MAX_FOUND; i++) {
    const String name = WiFi.SSID(i);
    bool skip = name.isEmpty() || name.length() > 32;
    // Mesh networks show up once per access point. Results come strongest first.
    for (uint8_t k = 0; k < foundCount && !skip; k++) skip = name == found[k].name;
    if (skip) continue;
    Found& f = found[foundCount++];
    strlcpy(f.name, name.c_str(), sizeof f.name);
    f.signal = WiFi.RSSI(i);
    f.open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
}

// Takes about 2 s. Falls back to channel 1 if looking around fails.
uint8_t pickChannel() {
  SeenNetwork seen[40];
  uint8_t count = 0;
  WiFi.mode(WIFI_STA);
  const int16_t n = WiFi.scanNetworks();
  for (int16_t i = 0; i < n && count < 40; i++) {
    seen[count].channel = WiFi.channel(i);
    seen[count].signal = WiFi.RSSI(i);
    count++;
  }
  if (n >= 0) {
    Guard g;
    keepFound(n);  // so the setup page has a list right away
  }
  WiFi.scanDelete();
  return quietestChannel(seen, count);
}

void startAp(const Saved& s) {
  WiFi.setAutoReconnect(false);
  WiFi.softAPdisconnect();
  WiFi.disconnect();
  const uint8_t channel = pickChannel();
  WiFi.mode(WIFI_AP);
  limitPower();
  WiFi.setSleep(false);
  const bool ok = WiFi.softAP(s.apName, s.apPassword[0] ? s.apPassword : nullptr, channel);
  Serial.printf("[WiFi] own network \"%s\" %s, channel %u, %s, at %s\n", s.apName, ok ? "is on" : "FAILED TO START",
                channel,
                s.apPassword[0] ? "password protected" : "open until a password is set",
                WiFi.softAPIP().toString().c_str());
}

void startNameService() {
  static bool started = false;
  if (started) return;
  if (MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    started = true;
  }
}

void act(WifiAction a, const Saved& s, bool previous) {
  // The previous network, while the saved one can't be joined.
  Saved use = s;
  if (previous) {
    strlcpy(use.name, s.prevName, sizeof use.name);
    strlcpy(use.password, s.prevPassword, sizeof use.password);
  }
  switch (a) {
    case WifiAction::None: return;
    case WifiAction::StartStation:
      Serial.printf("[WiFi] joining the %s network\n", previous ? "previous" : "saved");
      startStation(use);
      break;
    case WifiAction::RetryJoin:
      WiFi.disconnect();
      WiFi.begin(use.name, use.password);
      break;
    case WifiAction::StartAp: startAp(s); break;
    case WifiAction::Reboot: {
      StateLock lock;
      if (outputs::anyOn()) return;
      Serial.println("[WiFi] restarting the controller");
      rebootMark = REBOOT_MAGIC;
      delay(200);
      ESP.restart();
    }
  }
  startNameService();
}

// Uses the finished scan. The caller holds the mutex. Moves if another access point of the same network is much stronger.
void moveIfBetter(const Saved& s, int16_t n) {
  if (policy.state() != WifiState::Connected || WiFi.status() != WL_CONNECTED || rebootHeld) return;
  int16_t best = -1;
  for (int16_t i = 0; i < n; i++) {
    if (WiFi.SSID(i) == s.name && (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best))) best = i;
  }
  if (best < 0 || !memcmp(WiFi.BSSID(best), WiFi.BSSID(), 6)) return;
  // Compare readings from the same scan, because the signal moves around from second to second.
  int signal = WiFi.RSSI();
  for (int16_t i = 0; i < n; i++) {
    if (!memcmp(WiFi.BSSID(i), WiFi.BSSID(), 6)) signal = WiFi.RSSI(i);
  }
  Serial.printf("[WiFi] looked for a stronger access point: this one %d dBm, best %d dBm\n", signal,
                static_cast<int>(WiFi.RSSI(best)));
  if (!roam.shouldMove(signal, WiFi.RSSI(best), millis())) return;
  Serial.printf("[WiFi] moving to a stronger access point, %d to %d dBm\n", signal, static_cast<int>(WiFi.RSSI(best)));
  uint8_t address[6];
  memcpy(address, WiFi.BSSID(best), sizeof address);
  current.moves++;
  // If this one doesn't answer, RetryJoin goes back to any access point.
  WiFi.begin(s.name, s.password, WiFi.channel(best), address);
}

void pollScan(const Saved& s) {
  bool start = false;
  {
    Guard g;
    if (scanWanted && !scanning) {
      scanWanted = false;
      // Looking for networks while joining one would break the join.
      if (policy.state() != WifiState::Connecting) start = scanning = true;
    } else if (!scanning && policy.state() == WifiState::Connected && !rebootHeld && WiFi.status() == WL_CONNECTED &&
               roam.timeToLook(WiFi.RSSI(), millis())) {
      start = scanning = roamLook = true;
    }
    if (!scanning) return;
  }
  if (start) {
    WiFi.scanDelete();
    scanStartedAt = millis();
    if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) {
      Guard g;
      scanning = roamLook = false;
    }
    return;
  }
  const int16_t n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  // The library reports failure after 6 s, but a scan while connected takes 7 to 8 s and still finishes.
  if (n < 0 && millis() - scanStartedAt < SCAN_LIMIT_MS) return;
  if (n < 0) Serial.println("[WiFi] looking for networks failed");
  Guard g;
  scanning = false;
  keepFound(n);
  if (roamLook) moveIfBetter(s, n);
  roamLook = false;
  WiFi.scanDelete();
}

// The caller holds the mutex.
void note(const char* format, ...) __attribute__((format(printf, 1, 2)));
void note(const char* format, ...) {
  char text[sizeof notes[0]];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof text, format, args);
  va_end(args);
  strlcpy(current.lastChange, text, sizeof current.lastChange);
  if (noteCount == MAX_NOTES) {  // the oldest goes; the main loop takes them within milliseconds
    memmove(notes[0], notes[1], sizeof notes[0] * (MAX_NOTES - 1));
    noteCount--;
  }
  strlcpy(notes[noteCount++], text, sizeof notes[0]);
}

// Why a join failed, in words.
const char* reasonText(uint8_t reason) {
  switch (reason) {
    case 0: return associated ? "it joined but got no address" : "no reply";
    case WIFI_REASON_NO_AP_FOUND: return "network not found";
    case WIFI_REASON_AUTH_EXPIRE: return "the access point didn't answer: out of range, or it's blocking the heater";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE: return "the password was refused";
    default: return WiFi.disconnectReasonName(static_cast<wifi_err_reason_t>(reason));
  }
}

void refreshInfo();

// Pings the router once and waits up to PING_WAIT_MS. Being unable to ask counts as no answer.
bool pingRouter() {
  const uint32_t gateway = WiFi.gatewayIP();
  if (!gateway) return false;
  const int s = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
  if (s < 0) return false;
  static uint16_t sequence = 0;
  icmp_echo_hdr ask = {};
  ICMPH_TYPE_SET(&ask, ICMP_ECHO);
  ask.id = htons(PING_ID);
  ask.seqno = htons(++sequence);
  ask.chksum = inet_chksum(&ask, sizeof ask);
  sockaddr_in to = {};
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = gateway;
  bool answered = false;
  if (sendto(s, &ask, sizeof ask, 0, reinterpret_cast<sockaddr*>(&to), sizeof to) == sizeof ask) {
    const uint32_t started = millis();
    uint32_t spent = 0;
    // Other pings' answers arrive here too, so keep looking until ours does.
    while (!answered && (spent = millis() - started) < PING_WAIT_MS) {
      timeval wait = {0, static_cast<suseconds_t>((PING_WAIT_MS - spent) * 1000)};
      if (wait.tv_usec >= 1000000) wait.tv_usec = 999999;
      setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
      uint8_t buf[64];
      const int n = recv(s, buf, sizeof buf, 0);
      if (n < static_cast<int>(sizeof(ip_hdr))) continue;
      const ip_hdr* ip = reinterpret_cast<const ip_hdr*>(buf);
      const size_t at = IPH_HL(ip) * 4;
      if (n < static_cast<int>(at + sizeof(icmp_echo_hdr))) continue;
      icmp_echo_hdr reply;
      memcpy(&reply, buf + at, sizeof reply);
      answered = ICMPH_TYPE(&reply) == ICMP_ER && reply.id == ask.id && reply.seqno == ask.seqno &&
                 ip->src.addr == gateway;
    }
  }
  close(s);
  return answered;
}

// Saves a new trailer network once it has joined, or puts the old one back. The caller holds
// the mutex.
void checkTrial(WifiState state, uint32_t now) {
  if (!trying || changed) return;  // not applied yet
  if (state != WifiState::Connected) tryLeftOld = true;
  const unsigned spent = (now - tryStartedAt) / 1000;
  if (tryLeftOld && state == WifiState::Connected && WiFi.status() == WL_CONNECTED && WiFi.SSID() == saved.name) {
    trying = false;
    saved.proven = true;
    save("name", saved.name);
    save("pass", saved.password);
    saveProven();
    keepAsPrevious(before);
    save("tryName", "");
    note("Joined %s after %u s, so it's saved. %s is kept as the previous network", saved.name, spent, before.name);
    return;
  }
  // Giving up on the join brings up the setup network. Go back instead of waiting there.
  if (state == WifiState::ApSetup || now - tryStartedAt >= TRY_LIMIT_S * 1000) {
    trying = false;
    note("Couldn't join %s within %u s (%s). Went back to %s", saved.name, spent, reasonText(lastReason),
         before.name);
    saved = before;
    save("tryName", "");
    refreshInfo();
    markChanged();
  }
}

// The saved network couldn't be joined but the previous one could, so they change places. The
// one that failed stays as the previous network only if it has worked before. The caller holds
// the mutex.
void switchToPrevious() {
  const Saved old = saved;
  strlcpy(saved.name, old.prevName, sizeof saved.name);
  strlcpy(saved.password, old.prevPassword, sizeof saved.password);
  saved.proven = true;
  saved.prevName[0] = saved.prevPassword[0] = '\0';
  keepAsPrevious(old);
  if (!old.proven) savePrevious();  // cleared
  save("name", saved.name);
  save("pass", saved.password);
  saveProven();
  refreshInfo();
  note("Couldn't reach %s (%s), so it joined %s, the previous network, and uses it now", old.name,
       reasonText(lastReason), saved.name);
}

void note(const char* format, ...) __attribute__((format(printf, 1, 2)));

// Joined, but is anything getting through? Design: docs/DESIGN.md, "Connected, but nothing gets through".
void checkRouter(const Saved& s) {
  if (policy.state() != WifiState::Connected || WiFi.status() != WL_CONNECTED) return;
  if (otherHeard) {
    otherHeard = false;
    router.otherTraffic(millis());
  }
  if (router.timeToPing(millis()) && pingRouter()) router.routerAnswered(millis());
  {
    Guard g;
    if (trying || changed) return;  // a new network's try has its own way back
  }
  if (rebootHeld) return;  // an update is running
  constexpr unsigned MINUTES = RouterCheck::SILENT_MS / 60000;
  switch (router.tick(outputs::anyOn(), millis())) {
    case RouterAction::None: return;
    case RouterAction::RestartWifi: {
      {
        Guard g;
        note("WiFi was connected, but nothing got through for %u min. Restarting WiFi", MINUTES);
      }
      WiFi.mode(WIFI_OFF);  // frees everything the WiFi library holds
      act(policy.rejoin(millis()), s, false);
      return;
    }
    case RouterAction::Reboot:
      {
        Guard g;
        note("Restarting WiFi didn't help: still nothing got through for %u min. Restarting the controller", MINUTES);
      }
      delay(1000);  // the main loop writes that to the event log
      act(WifiAction::Reboot, s, false);
  }
}

// Remembers that this name and password work, so a later refusal is treated as temporary.
void markProven(const Saved& used) {
  Guard g;
  if (saved.proven || strcmp(saved.name, used.name) != 0 || strcmp(saved.password, used.password) != 0) return;
  saved.proven = true;
  saveProven();
}

void task(void*) {
  esp_task_wdt_add(nullptr);
  bool first = true;
  WifiState lastState = WifiState::ApSetup;
  for (;;) {
    esp_task_wdt_reset();
    const uint32_t now = millis();
    Saved s;
    bool apply = false;
    {
      Guard g;
      s = saved;
      if (changed && now - changedAt >= APPLY_DELAY_MS) {
        changed = false;
        apply = true;
      }
    }
    WifiInputs in;
    in.joinFailed = joinFailed;
    in.heard = joinHeard;
    joinFailed = joinHeard = false;
    in.proven = s.proven;
    in.linkUp = WiFi.status() == WL_CONNECTED;
    in.haveNetwork = s.name[0] != '\0';
    {
      Guard g;
      in.havePrevious = s.prevName[0] != '\0' && !trying;  // a try has its own way back
    }
    in.apOnly = s.apOnly;
    in.phoneOnAp = (WiFi.getMode() & WIFI_AP) && WiFi.softAPgetStationNum() > 0;
    in.busy = rebootHeld || outputs::anyOn();

    if (first) Serial.printf("[WiFi] %s\n", in.haveNetwork ? "a network is saved" : "no network is saved");
    const WifiAction action = first || apply ? policy.begin(in, now) : policy.tick(in, now);
    bool skip = false;
    if (action == WifiAction::StartAp) {
      Guard g;
      skip = trying;  // checkTrial puts the old network back instead
    }
    if (!skip) act(action, s, policy.onPrevious());
    first = false;

    WifiState state = policy.state();
    if (state == WifiState::Connected && rebootMark) rebootMark = 0;
    {
      Guard g;
      checkTrial(state, now);
      if (state == WifiState::Connected && policy.onPrevious()) {
        switchToPrevious();
        policy.previousJoined();
        s = saved;
      }
    }
    pollScan(s);
    checkRouter(s);
    state = policy.state();  // checkRouter may have started a new join
    {
      Guard g;
      const bool own = state == WifiState::ApSetup || state == WifiState::ApOnly;
      const IPAddress ip = own ? WiFi.softAPIP() : WiFi.localIP();
      current.state = state;
      snprintf(current.ip, sizeof current.ip, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
      current.working = state == WifiState::Connected && router.working(millis());
      current.signal = state == WifiState::Connected ? WiFi.RSSI() : 0;
      strlcpy(current.accessPoint, state == WifiState::Connected ? WiFi.BSSIDstr().c_str() : "",
              sizeof current.accessPoint);
      strlcpy(current.trying, trying ? saved.name : "", sizeof current.trying);
      const uint32_t spent = (now - tryStartedAt) / 1000;
      current.tryLeft = trying && spent < TRY_LIMIT_S ? TRY_LIMIT_S - spent : 0;
    }
    if (state != lastState) {
      if (lastState == WifiState::Connected) {
        Guard g;
        if (!roam.moving(now)) current.drops++;
      }
      Serial.printf("[WiFi] %s\n", stateName(state));
      if (state == WifiState::Connected) {
        markProven(s);
        wallclock::startNtp();
        roam.joined(now);
        const String name = WiFi.SSID();
        router.joined(name == joinedName, millis());
        strlcpy(joinedName, name.c_str(), sizeof joinedName);
        otherHeard = false;
      }
      lastState = state;
    }
    delay(state == WifiState::Connecting ? 250 : 1000);
  }
}

// The caller holds the mutex.
void refreshInfo() {
  strlcpy(current.apName, saved.apName, sizeof current.apName);
  strlcpy(current.network, saved.name, sizeof current.network);
  strlcpy(current.previous, saved.prevName, sizeof current.previous);
  current.apOnly = saved.apOnly;
  current.passwordSet = saved.apPassword[0] != '\0';
}

}  // namespace

void begin() {
  mutex = xSemaphoreCreateMutex();
  wifiReboot = esp_reset_reason() == ESP_RST_SW && rebootMark == REBOOT_MAGIC;
  if (!wifiReboot) rebootMark = 0;
  policy.setRebootUsed(wifiReboot);

  Preferences prefs;
  if (prefs.begin("net", false)) {
    if (prefs.isKey("apName")) prefs.getString("apName", saved.apName, sizeof saved.apName);
    if (prefs.isKey("apPass")) prefs.getString("apPass", saved.apPassword, sizeof saved.apPassword);
    if (prefs.isKey("name")) prefs.getString("name", saved.name, sizeof saved.name);
    if (prefs.isKey("pass")) prefs.getString("pass", saved.password, sizeof saved.password);
    saved.apOnly = prefs.getBool("apOnly", false);
    saved.proven = prefs.getBool("proven", false);
    if (prefs.isKey("prevName")) prefs.getString("prevName", saved.prevName, sizeof saved.prevName);
    if (prefs.isKey("prevPass")) prefs.getString("prevPass", saved.prevPassword, sizeof saved.prevPassword);
    char tried[33] = "";
    if (prefs.isKey("tryName")) prefs.getString("tryName", tried, sizeof tried);
    if (tried[0]) {
      prefs.remove("tryName");
      // Nothing of the try was saved, so it starts on the old network.
      Guard g;
      note("A restart ended the try of %s, so %s is still the saved network", tried,
           saved.name[0] ? saved.name : "no network");
    }
    prefs.end();
  }
  if (badNetworkName(saved.apName)) strlcpy(saved.apName, DEFAULT_AP_NAME, sizeof saved.apName);
  if (badNetworkPassword(saved.apPassword)) saved.apPassword[0] = '\0';
  refreshInfo();

  WiFi.persistent(false);  // saved here instead, to spare the flash
  WiFi.onEvent(logLink, ARDUINO_EVENT_WIFI_STA_CONNECTED);
  WiFi.onEvent(logLink, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.setHostname(HOSTNAME);  // must come before WiFi starts, or the router sees a default name
  WiFi.mode(WIFI_STA);     // starts the network code before the web server needs it
#ifndef ROLLBACK_TEST_NO_WIFI  // a test build that must fail its firmware check (platformio.ini)
  xTaskCreatePinnedToCore(task, "wifi", 5120, nullptr, 1, nullptr, 0);
#else
  (void)task;
#endif
}

Info info() {
  Guard g;
  return current;
}

bool setupDone() {
  Guard g;
  return current.passwordSet;
}

const char* setOwnNetwork(const char* name, const char* password) {
  if (const char* why = badNetworkName(name)) return why;
  if (password) {
    if (const char* why = badNetworkPassword(password)) return why;
  } else if (!setupDone()) {
    return "Choose a password";
  }
  Guard g;
  if (trying) return "A WiFi change is still being tried. Wait for its result";
  // Copying a real network's name would pull its phones and computers over to this one.
  bool taken = !strcmp(name, saved.name);
  for (uint8_t i = 0; i < foundCount; i++) taken = taken || !strcmp(name, found[i].name);
  if (taken && strcmp(name, saved.apName) != 0) {
    return "Another WiFi network already has that name. This is the heater's own network, so it needs a different one";
  }
  strlcpy(saved.apName, name, sizeof saved.apName);
  save("apName", name);
  if (password) {
    strlcpy(saved.apPassword, password, sizeof saved.apPassword);
    save("apPass", password);
  }
  refreshInfo();
  // Already on the trailer's WiFi: nothing to restart, it's used next time.
  if (current.state != WifiState::Connected) markChanged();
  return nullptr;
}

const char* setTrailerNetwork(const char* name, const char* password) {
  if (const char* why = badNetworkName(name)) return why;
  if (!password) password = "";
  if (*password) {  // empty means an open network
    if (const char* why = badNetworkPassword(password)) return why;
  }
  Guard g;
  if (!strcmp(name, saved.apName)) return "That's the heater's own network. Choose the one it should join";
  // Only a try blocks another change. A change still waiting its 2 s to apply doesn't: setup over
  // USB sets the password and the network one straight after the other.
  if (trying) return "A WiFi change is still being tried. Wait for its result";
  if (rebootHeld) return "An update is running. Try again after it";
  // Try it first if it's joined to a network that works now. Nothing is saved until it joins.
  if (saved.name[0] && saved.proven && !saved.apOnly && current.state == WifiState::Connected) {
    before = saved;
    strlcpy(saved.name, name, sizeof saved.name);
    strlcpy(saved.password, password, sizeof saved.password);
    saved.proven = false;
    trying = true;
    tryLeftOld = false;
    lastReason = 0;
    associated = false;
    save("tryName", name);  // only the name, so the next start can say a restart ended the try
    tryStartedAt = millis();
    refreshInfo();
    markChanged();
    note("Trying %s for up to %u s. Back to %s if it can't join", name, static_cast<unsigned>(TRY_LIMIT_S),
         before.name);
    return nullptr;
  }
  const Saved old = saved;
  strlcpy(saved.name, name, sizeof saved.name);
  strlcpy(saved.password, password, sizeof saved.password);
  saved.proven = false;
  save("name", name);
  save("pass", password);
  saveProven();
  keepAsPrevious(old);
  refreshInfo();
  markChanged();
  return nullptr;
}

const char* setApOnly(bool apOnly) {
  Guard g;
  if (trying) return "A WiFi change is still being tried. Wait for its result";
  saved.apOnly = apOnly;
  Preferences prefs;
  if (!prefs.begin("net", false)) return "Could not save that";
  prefs.putBool("apOnly", apOnly);
  prefs.end();
  refreshInfo();
  markChanged();
  return nullptr;
}

const char* forgetTrailerNetwork() {
  Guard g;
  if (trying) return "A WiFi change is still being tried. Wait for its result";
  saved.name[0] = saved.password[0] = '\0';
  saved.prevName[0] = saved.prevPassword[0] = '\0';  // forgetting means stop joining anything
  saved.proven = false;
  save("name", "");
  save("pass", "");
  savePrevious();
  saveProven();
  refreshInfo();
  markChanged();
  return nullptr;
}

void requestScan() {
  Guard g;
  if (!scanning) scanWanted = true;
}

int8_t scanResults(Found* out, uint8_t max) {
  Guard g;
  if (scanning || scanWanted) return -1;
  const uint8_t n = foundCount < max ? foundCount : max;
  memcpy(out, found, n * sizeof(Found));
  return n;
}

void heardOther() { otherHeard = true; }
void holdReboot(bool hold) { rebootHeld = hold; }
bool wasWifiReboot() { return wifiReboot; }

bool takeNote(char* out, size_t size) {
  Guard g;
  if (!noteCount) return false;
  strlcpy(out, notes[0], size);
  memmove(notes[0], notes[1], sizeof notes[0] * (MAX_NOTES - 1));
  noteCount--;
  return true;
}

void copyPassword(char* out, size_t size) {
  Guard g;
  strlcpy(out, saved.apPassword, size);
}

}  // namespace net
