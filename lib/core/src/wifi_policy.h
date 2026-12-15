// Decides when to join the trailer's WiFi and when to offer the controller's own
// network. Follows garage-heater-v2. Rules: docs/DESIGN.md, "WiFi, updates, and storage".
#pragma once
#include <stdint.h>

enum class WifiState : uint8_t { Connected, Connecting, ApSetup, ApOnly };
enum class WifiAction : uint8_t { None, StartStation, RetryJoin, StartAp, Reboot };

struct WifiInputs {
  bool linkUp = false;
  bool haveNetwork = false;  // a trailer network is saved
  bool apOnly = false;       // the owner chose to always use the controller's own network
  bool phoneOnAp = false;
  bool busy = false;  // an output is on or an update is running, so don't reboot
};

class WifiPolicy {
 public:
  static constexpr uint32_t JOIN_MS = 45000;
  static constexpr uint32_t RETRY_MS = 15000;
  static constexpr uint32_t AP_HOLD_MS = 120000;
  static constexpr uint32_t AP_RECHECK_MS = 30000;  // after a phone leaves
  static constexpr uint32_t REBOOT_AFTER_MS = 1800000;

  // Call at startup and whenever the WiFi settings change.
  WifiAction begin(const WifiInputs& in, uint32_t now);
  // Call about once a second.
  WifiAction tick(const WifiInputs& in, uint32_t now);

  WifiState state() const { return state_; }
  // Only one reboot per outage. Carried across the reboot by the caller.
  void setRebootUsed(bool used) { rebootUsed_ = used; }
  bool rebootUsed() const { return rebootUsed_; }

 private:
  WifiAction join(uint32_t now);
  WifiAction offerAp(WifiState s, uint32_t now);

  WifiState state_ = WifiState::ApSetup;
  uint32_t since_ = 0;
  uint32_t lastTryAt_ = 0;
  uint32_t offlineSince_ = 0;
  bool rebootUsed_ = false;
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
