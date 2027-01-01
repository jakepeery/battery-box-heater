# Lessons: WiFi, password, reset and updates

The rules all of the owner's devices share are in `ai-development-info`, [ESP32/esp32.md](https://github.com/jakepeery/ai-development-info/blob/main/ESP32/esp32.md). Change them there. This page is what was learned in this project on 2026-12-27, and open work is in [TODO.md](../TODO.md).

This heater is the reference for the other devices: `src/net.cpp`, `lib/core/src/wifi_policy.*`, `src/firmware.cpp`, `src/console.cpp`, and `showLed()` in `src/button.cpp`.

- **A mistyped WiFi password used to strand it** on its own network. A new network is now tried first and undone on failure.
- **`curl --digest` got 400, never the login,** because the body was checked first. Ask for the login before the body (`api::mayNeedPassword`, and `UpdateHandler` in `src/web.cpp`).
- **PlatformIO's monitor sends CR LF,** and the LF cancelled `factory-reset`. The console skips it.
- **A factory reset loses the probe assignments.** Download a backup first. The setup page doesn't restore one: use `scripts/setup_board.py --backup` or `POST /api/restore`.
- **It crashed once right after first-time setup,** with no backtrace. Record the USB console if it happens again.
- **It crashed on 2026-12-28 at 22:34 by running out of memory,** just after losing contact with both monitors. A `/api/status` reply couldn't get 2,648 bytes, and `new` throws when that happens, which restarts the controller.
  - It wasn't a leak: free memory held at about 174 KB for the 24 hours before. What used it up in the last moments isn't proven. Requests piling up while the network was down is the best guess.
  - The low-memory check existed but couldn't work. `ESP.getFreeHeap()` and `ESP.getMaxAllocHeap()` also count about 43 KB of instruction memory that `new` and `malloc` can't use. Use `src/heap_memory.h` instead.
  - 0.2.23 measures the right memory, and refuses a request that runs out part way.
  - Tested on the board on 2026-12-30 with a temporary build that used up memory. With about 20 KB left, over 900 requests were refused with no restart. With the check bypassed and only small blocks free, 10 failed allocations were caught. After 493 refusals and 2 minutes for connections to close, free memory was within 104 bytes of where it started.
  - **WiFi can jam:** the first test took free memory down to 548 bytes. The controller kept running and the memory came back, but WiFi stayed jammed until a restart while still saying it was connected. The new-firmware check passed anyway, because it asked the controller's own address. 0.2.24 checks for real traffic in both places (see [DESIGN.md](DESIGN.md#wifi-updates-and-storage)). Tested on the board on 2026-12-30: jammed the same way, with the 5 minutes cut to 1 in a temporary build, it turned WiFi off and on and was back 3 s later. The controller didn't need to restart.
- **A burst of web requests could hang it until the 30 s watchdog restarted it** (seen on 2026-12-31 with 0.2.25, fixed in 0.2.26).
  - The old web server library (`ottowinter/ESPAsyncWebServer-esphome` with `AsyncTCP-esphome` 2.1.4) queues network events in a list of 32. With the list full, the network task waited for room, while the web server's task, which empties it, waited for the network task. The crash record shows both.
  - The main loop wasn't stuck in that record, so heating control and its limits should carry on during this kind of hang.
  - `ESP32Async/ESPAsyncWebServer` with `ESP32Async/AsyncTCP` has no fixed list. Keep the versions pinned, and repeat the flood after changing them.
  - Tested on the board: 24 connections asking for pages nonstop for 50 s restarted 0.2.25 three times. 0.2.26 took the same flood, and two with 32 connections, without restarting. Free memory fell as low as 4 KB and came back.
  - **The new library sends the reply after the handler returns,** and adds an error of its own if the handler didn't call `send()`. Writing a reply straight to the connection, as `api::refuse()` did, sends two.
- **Crash details are kept in flash,** in the `coredump` partition, until the next crash. Over USB, read them with `esptool.py read_flash 0x3F0000 0x10000 <file>`, and decode them with the `firmware.elf` of the same build. Keep that file for each version installed.
- **A new password reached PlatformIO updates only after a restart,** because ArduinoOTA takes it once. Changing the password now restarts the controller (`control::passwordChanged()`), waiting out an update, except during first setup, a firmware trial, or a USB `load` that also changes the network. Not tested on the board, so the password stayed as it is.
- **The password restart doesn't need to wait for a WiFi change,** unlike on the power and solar monitors (`net::changing()`). The heater refuses a new password while a network is being tried, and refuses a network change during an update. From reading the code, not tested on the board. Adding it would only let a USB `load` that changes both restart by itself afterward.
- **Its weak WiFi was the ESP32 turning its own transmitter down,** by 30 to 40 dB over minutes, then jumping back ([Espressif issue 19621](https://github.com/espressif/esp-idf/issues/19621)). `limitPower()` in `src/net.cpp` holds it at 8.5 dBm, which stopped it. The cycle made wiring, power and antenna changes look like fixes or causes.
- **The 12 V converter wasn't the cause.** With the limit, the heater ran on it overnight at -54 to -55 dBm. On a USB charger the signal was about 6 dB better in both directions, probably because of the cable, so test without one, as it will be installed. One hour on the converter was about 13 dB weaker for no known reason, and a later restart ended it.
- **WiFi tests already done, no need to repeat them:** the ESP32 bare, on headers and turned each way; the sensors and screen unplugged; heavy and light traffic; USB chargers and the converter; and setting the power limit again during a fade. None of them explained the fade. A capacitor and an external antenna were never tried.
- **Measure WiFi from the router's side.** The heater's own reading stayed near -40 dBm throughout.
- **Compare with another device at the same time.** The router was also dropping packets to the heater and blocking WiFi devices from each other until it was restarted, which hid the first problem.
- **An upload was dropped after 3 s without data,** the web server's default. It now waits 30 s.
- **Some test networks refused the heater.** That's why the previous-network fallback is only unit-tested.
