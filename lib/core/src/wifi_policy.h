// Decides when to join the trailer's WiFi and when to offer the controller's own
// network. Follows garage-heater-v2. Rules: docs/DESIGN.md, "WiFi, updates, and storage".
#pragma once
#include <stdint.h>

enum class WifiState : uint8_t { Connected, Connecting, ApSetup, ApOnly };
enum class WifiAction : uint8_t { None, StartStation, RetryJoin, StartAp, Reboot };

struct WifiInputs {
  bool linkUp = false;
  bool haveNetwork = false;  // a trailer network is saved
  bool havePrevious = false;  // the network saved before it, which worked, is kept too
  bool apOnly = false;       // the owner chose to always use the controller's own network
  bool phoneOnAp = false;
  bool joinFailed = false;  // an attempt ended since the last call
  bool heard = false;       // and an access point was there, so it was refused or cut off
  bool proven = false;      // the saved name and password have worked before
  bool busy = false;  // an output is on or an update is running, so don't reboot
};

class WifiPolicy {
 public:
  static constexpr uint32_t JOIN_MS = 45000;
  // Access points may refuse for a minute or more after another one goes down. A network that
  // has never worked gets only JOIN_MS, so a mistyped password can be fixed soon.
  static constexpr uint32_t JOIN_HEARD_MS = 180000;
  static constexpr uint32_t RETRY_MS = 1000;     // after an attempt fails
  static constexpr uint32_t ATTEMPT_MS = 20000;  // an attempt that never ends
  static constexpr uint32_t AP_HOLD_MS = 120000;
  static constexpr uint32_t AP_RECHECK_MS = 30000;  // after a phone leaves
  static constexpr uint32_t REBOOT_AFTER_MS = 1800000;

  // Call at startup and whenever the WiFi settings change.
  WifiAction begin(const WifiInputs& in, uint32_t now);
  // Call about once a second.
  WifiAction tick(const WifiInputs& in, uint32_t now);

  // Joined, but nothing gets through: start the join again. See RouterCheck.
  WifiAction rejoin(uint32_t now);

  WifiState state() const { return state_; }
  // True while it's trying the previous network, because the saved one didn't join. Once it
  // joins, the caller makes it the saved one and calls previousJoined().
  bool onPrevious() const { return onPrevious_; }
  void previousJoined() { onPrevious_ = false; }
  // Only one reboot per outage. Carried across the reboot by the caller.
  void setRebootUsed(bool used) { rebootUsed_ = used; }
  bool rebootUsed() const { return rebootUsed_; }

 private:
  WifiAction join(uint32_t now);
  WifiAction offerAp(WifiState s, uint32_t now);

  WifiState state_ = WifiState::ApSetup;
  uint32_t since_ = 0;
  uint32_t lastTryAt_ = 0;
  uint32_t failedAt_ = 0;
  bool failed_ = false;
  bool heard_ = false;
  uint32_t offlineSince_ = 0;
  bool rebootUsed_ = false;
  bool onPrevious_ = false;
};

// WiFi can say it's connected while nothing gets through. It did after running out of memory, and
// only a restart ended it. This notices, using a ping to the router and any request or reply
// from another device. It does nothing until a router has answered a ping, because some never
// do, and nothing while the controller isn't joined to the trailer's WiFi.
enum class RouterAction : uint8_t { None, RestartWifi, Reboot };

class RouterCheck {
 public:
  static constexpr uint32_t PING_EVERY_MS = 30000;
  static constexpr uint32_t SILENT_MS = 300000;  // longer than a router takes to restart
  static constexpr uint32_t RECENT_MS = 90000;   // room for two lost pings

  // Call each time the trailer's WiFi is joined.
  void joined(bool sameNetwork, uint32_t now);
  bool timeToPing(uint32_t now);
  void routerAnswered(uint32_t now);
  void otherTraffic(uint32_t now) { heard(now); }  // a request or reply from another device
  // Call about once a second while joined. busy: an output is on, so don't reboot.
  RouterAction tick(bool busy, uint32_t now);
  // Something got through since joining, and lately.
  bool working(uint32_t now) const { return heard_ && now - lastHeard_ <= RECENT_MS; }

 private:
  void heard(uint32_t now);

  uint32_t lastHeard_ = 0;
  uint32_t lastPing_ = 0;
  bool pinged_ = false;
  bool heard_ = false;
  bool routerAnswers_ = false;  // this network's router answers pings
  bool restartedWifi_ = false;  // and it didn't help yet
};

// Networks with several access points: the ESP32 never moves to a stronger one by
// itself, so this decides when to look for one and whether it's worth a move.
class RoamPolicy {
 public:
  static constexpr uint32_t FIRST_LOOK_MS = 30000;  // after joining
  static constexpr uint32_t LOOK_MS = 600000;
  static constexpr uint32_t AFTER_MOVE_MS = 3600000;  // no hopping back and forth
  static constexpr int GOOD_SIGNAL = -60;  // dBm. Looking interrupts traffic, so don't when this strong.
  static constexpr int WORTH_IT_DB = 8;

  void joined(uint32_t now);
  // True for a minute after a move, while losing the connection is expected.
  bool moving(uint32_t now) const { return moved_ && now - movedAt_ < 60000; }
  // Call about once a second while connected. True when it's time to look.
  bool timeToLook(int signal, uint32_t now);
  // Call with the strongest one found. True to move to it.
  bool shouldMove(int signal, int strongest, uint32_t now);

 private:
  uint32_t since_ = 0;
  uint32_t wait_ = FIRST_LOOK_MS;
  uint32_t movedAt_ = 0;
  bool moved_ = false;
};

// Picks channel 1, 6, or 11, whichever has the least going on. Campgrounds are crowded.
struct SeenNetwork {
  uint8_t channel;
  int8_t signal;  // dBm
};
uint8_t quietestChannel(const SeenNetwork* seen, uint8_t count);

// What the network settings may be. Return nullptr if fine, or why not.
const char* badNetworkName(const char* name);
const char* badNetworkPassword(const char* password);  // 8 to 63 characters
