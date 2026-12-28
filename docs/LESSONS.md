# Lessons: WiFi, password, reset and updates

The rules all of the owner's devices share are in `ai-development-info`, [ESP32/esp32.md](https://github.com/jakepeery/ai-development-info/blob/main/ESP32/esp32.md). Change them there. This page is what was learned in this project on 2026-12-27, and open work is in [TODO.md](../TODO.md).

This heater is the reference for the other devices: `src/net.cpp`, `lib/core/src/wifi_policy.*`, `src/firmware.cpp`, `src/console.cpp`, and `showLed()` in `src/button.cpp`.

- **A mistyped WiFi password used to strand it** on its own network. A new network is now tried first and undone on failure.
- **`curl --digest` got 400, never the login,** because the body was checked first. Ask for the login before the body (`api::mayNeedPassword`, and `UpdateHandler` in `src/web.cpp`).
- **PlatformIO's monitor sends CR LF,** and the LF cancelled `factory-reset`. The console skips it.
- **A factory reset loses the probe assignments.** Download a backup first. The setup page doesn't restore one: use `scripts/setup_board.py --backup` or `POST /api/restore`.
- **It crashed once right after first-time setup,** with no backtrace. Record the USB console if it happens again.
- **A new password reached PlatformIO updates only after a restart,** because ArduinoOTA takes it once. Changing the password now restarts the controller (`control::passwordChanged()`), waiting out an update, except during first setup, a firmware trial, or a USB `load` that also changes the network. Not tested on the board, so the password stayed as it is.
- **Its weak WiFi was the ESP32 turning its own transmitter down,** by 30 to 40 dB over minutes, then jumping back ([Espressif issue 19621](https://github.com/espressif/esp-idf/issues/19621)). `limitPower()` in `src/net.cpp` holds it at 8.5 dBm, which stopped it. The cycle made wiring, power and antenna changes look like fixes or causes.
- **Measure WiFi from the router's side.** The heater's own reading stayed near -40 dBm throughout.
- **Compare with another device at the same time.** The router was also dropping packets to the heater and blocking WiFi devices from each other until it was restarted, which hid the first problem.
- **An upload was dropped after 3 s without data,** the web server's default. It now waits 30 s.
- **Some test networks refused the heater.** That's why the previous-network fallback is only unit-tested.
