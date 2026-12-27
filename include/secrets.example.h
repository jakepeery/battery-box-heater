// Copy this to secrets.h (which git ignores) to update over WiFi from PlatformIO. Only the PC
// uses it: put the heater's device password here (the one set at first-time setup). The
// firmware doesn't contain it. Without this file, the "ota" build stops and says so.
#pragma once
#define OTA_PASSWORD "the-heaters-device-password"
