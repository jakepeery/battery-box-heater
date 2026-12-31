// WiFi: the trailer's network, the controller's own network, and the name on the
// network. Runs in its own task. Safe to call from any task.
#pragma once
#include <Arduino.h>

#include "wifi_policy.h"

namespace net {

constexpr char HOSTNAME[] = "batteryHeater";

struct Info {
  WifiState state = WifiState::ApSetup;
  bool apOnly = false;
  bool passwordSet = false;  // the controller's own network has a password
  char apName[33] = "";
  char network[33] = "";  // saved trailer network, empty if none
  char previous[33] = "";  // the one saved before it, which worked, empty if none
  char ip[16] = "";
  int8_t signal = 0;  // dBm, only while connected
  uint16_t drops = 0;  // times the trailer's WiFi was lost since the start
  uint16_t moves = 0;  // times it moved to a stronger access point
  char accessPoint[18] = "";  // its hardware address, empty if not connected
  char trying[33] = "";  // a new trailer network being tried, empty if none
  uint16_t tryLeft = 0;  // seconds before it gives up on that one
  bool working = false;  // on the trailer's WiFi, and the router or another device answered lately
  char lastChange[120] = "";  // how the last network change went
};

struct Found {
  char name[33];
  int8_t signal;
  bool open;
};

void begin();
Info info();
// Until the owner sets a password, nothing may be controlled.
bool setupDone();
// The device password: the controller network's password, which also guards every system-level
// change (docs/DESIGN.md, "Device password"). Only for checking a login or an update. Never
// show it, log it, or put it in a reply or a backup.
void copyPassword(char* out, size_t size);

// These check the values, save them, and apply them 2 s later, so the reply to the
// browser gets out first. They return nullptr, or why they were refused.
//
// A new trailer network is tried before it's saved, when the current one has worked before:
// if it can't be joined within TRY_LIMIT_S, the controller goes back to the current one. A
// restart during the try also comes back on the current one. Design: docs/DESIGN.md.
constexpr uint32_t TRY_LIMIT_S = 180;
const char* setOwnNetwork(const char* name, const char* password);  // nullptr password keeps the current one
const char* setTrailerNetwork(const char* name, const char* password);
const char* setApOnly(bool apOnly);
const char* forgetTrailerNetwork();

// Hands over one line for the event log, written by the WiFi task. Call with StateLock held,
// until it returns false.
bool takeNote(char* out, size_t size);

// Starts looking for networks. Results come a few seconds later.
void requestScan();
// Returns how many were copied, or -1 while it's still looking.
int8_t scanResults(Found* out, uint8_t max);

// Another device's request or reply got through. Shows that WiFi works, not just that it's joined.
void heardOther();

// Keeps WiFi from restarting the controller during an update.
void holdReboot(bool hold);
// True once, right after a restart that WiFi trouble caused.
bool wasWifiReboot();

}  // namespace net
