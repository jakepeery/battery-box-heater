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
  char ip[16] = "";
  int8_t signal = 0;  // dBm, only while connected
  uint16_t drops = 0;  // times the trailer's WiFi was lost since the start
  uint16_t moves = 0;  // times it moved to a stronger access point
  char accessPoint[18] = "";  // its hardware address, empty if not connected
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

// These check the values, save them, and apply them 2 s later, so the reply to the
// browser gets out first. They return nullptr, or why they were refused.
const char* setOwnNetwork(const char* name, const char* password);  // nullptr password keeps the current one
const char* setTrailerNetwork(const char* name, const char* password);
const char* setApOnly(bool apOnly);
void forgetTrailerNetwork();

// Starts looking for networks. Results come a few seconds later.
void requestScan();
// Returns how many were copied, or -1 while it's still looking.
int8_t scanResults(Found* out, uint8_t max);

// Keeps WiFi from restarting the controller during an update.
void holdReboot(bool hold);
// True once, right after a restart that WiFi trouble caused.
bool wasWifiReboot();

}  // namespace net
