#include "wifi_policy.h"

#include <math.h>
#include <string.h>

WifiAction WifiPolicy::join(uint32_t now) {
  state_ = WifiState::Connecting;
  since_ = lastTryAt_ = now;
  failed_ = heard_ = false;
  return WifiAction::StartStation;
}

WifiAction WifiPolicy::offerAp(WifiState s, uint32_t now) {
  state_ = s;
  since_ = now;
  return WifiAction::StartAp;
}

WifiAction WifiPolicy::begin(const WifiInputs& in, uint32_t now) {
  offlineSince_ = now;
  onPrevious_ = false;
  if (in.apOnly) return offerAp(WifiState::ApOnly, now);
  if (!in.haveNetwork) return offerAp(WifiState::ApSetup, now);
  return join(now);
}

WifiAction WifiPolicy::tick(const WifiInputs& in, uint32_t now) {
  if (state_ == WifiState::ApOnly) return WifiAction::None;

  if (state_ != WifiState::Connected && in.haveNetwork && !in.phoneOnAp && !in.busy && !rebootUsed_ && !in.linkUp &&
      now - offlineSince_ > REBOOT_AFTER_MS) {
    rebootUsed_ = true;
    return WifiAction::Reboot;
  }

  switch (state_) {
    case WifiState::Connected:
      if (!in.linkUp) {
        state_ = WifiState::Connecting;
        since_ = lastTryAt_ = offlineSince_ = now;
        heard_ = false;
        failed_ = in.joinFailed;  // the link was lost, so try again. After a move, an attempt is already running.
        failedAt_ = now;
      }
      return WifiAction::None;
    case WifiState::Connecting:
      if (in.linkUp) {
        state_ = WifiState::Connected;
        since_ = now;
        rebootUsed_ = false;
        return WifiAction::None;
      }
      if (in.joinFailed) {
        failed_ = true;
        failedAt_ = now;
        heard_ |= in.heard;
      }
      if (now - since_ > ((in.proven || onPrevious_) && heard_ ? JOIN_HEARD_MS : JOIN_MS)) {
        // Try the previous network before the controller's own, then keep going round both.
        if (in.havePrevious && !onPrevious_) {
          onPrevious_ = true;
          return join(now);
        }
        onPrevious_ = false;
        return offerAp(WifiState::ApSetup, now);
      }
      if (failed_ ? now - failedAt_ >= RETRY_MS : now - lastTryAt_ > ATTEMPT_MS) {
        lastTryAt_ = now;
        failed_ = false;
        return WifiAction::RetryJoin;
      }
      return WifiAction::None;
    case WifiState::ApSetup:
      if (!in.haveNetwork || now - since_ <= AP_HOLD_MS) return WifiAction::None;
      if (in.phoneOnAp) {
        since_ = now - AP_HOLD_MS + AP_RECHECK_MS;
        return WifiAction::None;
      }
      return join(now);
    case WifiState::ApOnly: break;
  }
  return WifiAction::None;
}

WifiAction WifiPolicy::rejoin(uint32_t now) {
  offlineSince_ = now;
  return join(now);
}

void RouterCheck::joined(bool sameNetwork, uint32_t now) {
  if (!sameNetwork) routerAnswers_ = restartedWifi_ = false;
  lastHeard_ = now;
  heard_ = pinged_ = false;
}

bool RouterCheck::timeToPing(uint32_t now) {
  if (pinged_ && now - lastPing_ < PING_EVERY_MS) return false;
  pinged_ = true;
  lastPing_ = now;
  return true;
}

void RouterCheck::routerAnswered(uint32_t now) {
  routerAnswers_ = true;
  heard(now);
}

void RouterCheck::heard(uint32_t now) {
  heard_ = true;
  restartedWifi_ = false;
  lastHeard_ = now;
}

RouterAction RouterCheck::tick(bool busy, uint32_t now) {
  if (!routerAnswers_ || now - lastHeard_ < SILENT_MS) return RouterAction::None;
  if (!restartedWifi_) {
    restartedWifi_ = true;
    lastHeard_ = now;
    return RouterAction::RestartWifi;
  }
  // After a reboot, the router must answer again before this can act, so it can't go in circles.
  return busy ? RouterAction::None : RouterAction::Reboot;
}

void RoamPolicy::joined(uint32_t now) {
  if (moving(now)) return;  // keep the long wait
  since_ = now;
  wait_ = FIRST_LOOK_MS;
}

bool RoamPolicy::timeToLook(int signal, uint32_t now) {
  if (signal >= GOOD_SIGNAL || now - since_ < wait_) return false;
  since_ = now;
  wait_ = LOOK_MS;
  return true;
}

bool RoamPolicy::shouldMove(int signal, int strongest, uint32_t now) {
  if (strongest - signal < WORTH_IT_DB) return false;
  since_ = movedAt_ = now;
  moved_ = true;
  wait_ = AFTER_MOVE_MS;
  return true;
}

uint8_t quietestChannel(const SeenNetwork* seen, uint8_t count) {
  uint8_t best = 1;
  float leastPower = INFINITY;
  static const uint8_t CHANNELS[] = {1, 6, 11};  // the ones that don't overlap
  for (uint8_t channel : CHANNELS) {
    float power = 0;
    for (uint8_t i = 0; i < count; i++) {
      const int apart = seen[i].channel > channel ? seen[i].channel - channel : channel - seen[i].channel;
      // Networks less than 5 channels apart overlap, less so the farther apart they are.
      if (apart < 5) power += powf(10, seen[i].signal / 10.0f) * (5 - apart) / 5;
    }
    if (power < leastPower) {
      leastPower = power;
      best = channel;
    }
  }
  return best;
}

static bool printable(const char* s) {
  for (; *s; s++) {
    if (static_cast<unsigned char>(*s) < ' ' || *s == 127) return false;
  }
  return true;
}

const char* badNetworkName(const char* name) {
  const size_t n = name ? strlen(name) : 0;
  if (n < 1 || n > 32) return "The network name must be 1 to 32 characters";
  return printable(name) ? nullptr : "The network name has a character that can't be used";
}

const char* badNetworkPassword(const char* password) {
  const size_t n = password ? strlen(password) : 0;
  if (n < 8 || n > 63) return "The password must be 8 to 63 characters";
  for (const char* p = password; *p; p++) {
    if (*p < ' ' || *p > '~') return "The password can use only plain letters, numbers, and symbols";
  }
  return nullptr;
}
