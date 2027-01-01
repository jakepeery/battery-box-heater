# battery-box-heater

An ESP32 controller that keeps a bank of LiFePO4 batteries warm enough to charge in cold weather, and runs cooling fans when they get warm. It has its own web pages, a JSON API, and Prometheus metrics, so you can set it up and watch it from a phone without changing code.

It was built for a camp trailer with two battery boxes holding 8 × 12 V 100 Ah batteries, but the temperatures, limits and zone names can all be changed from the web page, and a zone you don't need can be turned off.

## What it does

- **4 heated zones.** Each zone is an aluminum plate holding two batteries, heated by two silicone pads underneath. Every battery and every plate has its own temperature probe.
- **Fail safe.** An output never runs on a missing or bad reading. If a probe fails, its zone uses another good probe or follows its neighbor zone, and turns off if neither works. Two 50 °C thermal switches in series on each plate protect the batteries if the electronics fail.
- **Limits its own battery use.** You set how many amp-hours the heaters may use in 24 hours.
- **Fans** for the whole bench, on and off by temperature.
- **Buzzer alarm** for problems that put the batteries at risk.
- **Logs** temperatures, heater energy and events, with graphs and CSV downloads.
- **Settings backup and restore,** so a spare controller can take over quickly.

## What you need

| Part | Notes |
| --- | --- |
| ESP32 DevKit V1 (WROOM-32, 30-pin) | Powered from 12 V through a small buck converter to 5 V |
| DS18B20 waterproof probes | One per battery, one per plate, one for each box's air |
| 12 V silicone heater pads | Two per zone |
| XY-MOS MOSFET modules | One per zone and one per fan. They stay off while the ESP32 starts |
| KSD301 50 °C normally-closed thermal switches | Two per plate, in series, rated for 10 A |
| 4.7k resistors | One pull-up per probe bus |
| SSD1306 0.96" OLED, 12 V buzzer, 12 V fans | Optional |

The full parts list, with the reasons behind each choice, is in [docs/DESIGN.md](docs/DESIGN.md).

## Pins

| Function | GPIO |
| --- | --- |
| Zones 1–4 | 27, 26, 25, 33 |
| Fans 1 and 2 | 19, 18 |
| Buzzer | 13 |
| Probe bus A (box A) | 4 |
| Probe bus B (box B) | 15 |
| OLED SDA / SCL | 21 / 22 |
| Spare output | 23 |

Each probe bus needs its own 4.7k pull-up from the data line to 3.3 V. The pins are set in [include/pins.h](include/pins.h). Wiring diagrams, fusing and the pre-power checklist are in [docs/WIRING.md](docs/WIRING.md).

## Getting started

1. **Wire it** following [docs/WIRING.md](docs/WIRING.md), and go through its pre-power checklist. Leave the heater pads disconnected for now.
2. **Load the firmware and web pages.** Install [PlatformIO](https://platformio.org/) (the VS Code extension is easiest), plug the ESP32 into USB, and run:

   ```text
   pio run -e esp32 -t upload
   pio run -e esp32 -t uploadfs
   ```

   Later updates can be uploaded from the web page's **System** page. If a new firmware can't reach WiFi and answer web requests within a few minutes, the controller goes back to the one it had before.
3. **Set it up.** Join the open WiFi network `battery_heater`, open `http://192.168.4.1`, pick your WiFi, and make up a password for the controller's own network. After that, open `http://batteryheater.local` on your WiFi.
4. **Assign the probes.** On the **Probes** page, hold each probe in your hand until it's marked as warming fastest, then choose where it belongs. The **Calibrate** button sets every probe's correction at once from a glass of ice water.
5. **Test the outputs** from the **Test** page, then connect the pads and heat one zone at a time while you watch.
6. **Choose Automatic** on the Home page. Stay nearby for its first full heating run.

A new controller starts in **All off** and switches nothing on by itself until you choose Automatic. Steps 4 to 6 are covered in detail in [docs/BRINGUP.md](docs/BRINGUP.md).

## Documentation

| Document | What's in it |
| --- | --- |
| [docs/BRINGUP.md](docs/BRINGUP.md) | Loading the firmware, first-time setup, assigning probes, testing each output, updating over WiFi, and setting up a replacement board over USB |
| [docs/WIRING.md](docs/WIRING.md) | Power, grounding, heater zones, fans, buzzer, probe buses, the pin map, the zone worksheet, and the pre-power checklist |
| [docs/DESIGN.md](docs/DESIGN.md) | How the control works, every setting and its default, the web pages, the full API, storage, and the design decisions |
| [docs/BOARD.md](docs/BOARD.md) | Notes for a future circuit board |
| [docs/LESSONS.md](docs/LESSONS.md) | What went wrong with WiFi, the password, reset and updates, and how to avoid it |
| [docs/STORY.md](docs/STORY.md) | How it got built, with photos, including the parts that went wrong |

## Building and testing

| Command | What it does |
| --- | --- |
| `pio run -e esp32` | Build the firmware |
| `pio run -e esp32 -t buildfs` | Build the web pages (`littlefs.bin`) |
| `pio run -e ota -t upload` | Update over WiFi from PlatformIO (needs the device password in `include/secrets.h`, see [BRINGUP.md](docs/BRINGUP.md#load-and-connect)) |
| `pio test -e native` | Run the unit tests on your computer (needs a native GCC) |

The firmware is in `src/`, the control logic that the tests cover is in `lib/core/`, and the web pages are plain HTML, CSS and JavaScript in `data/`.

## Status

This is a rebuild of the original firmware, now on `main` (firmware 0.2.27). Automatic control, the web pages, the API, logging, probe calibration, the device password, WiFi recovery and the factory resets work on the bench. Heating under automatic control is still being tested on real hardware. The heater can read the trailer power monitor and solar monitor over WiFi for display, which will be checked once those two are on the trailer WiFi. Using their readings for heating is planned. Open work is listed in [TODO.md](TODO.md).

## The original firmware

The first version was a single Arduino sketch: 4 heaters in one box, a single probe bus on GPIO 4, two fans, and two relays that switched off the solar and charger inputs. Its source is in the git history as `battery_heater.ino` (commit `320c790`). [BRINGUP.md](docs/BRINGUP.md#put-the-original-firmware-back) explains how to put it back on a board.
