# Battery bench temperature controller: design

Status: firmware 0.2.28 has automatic control, WiFi, the web UI, the API, logging and probe calibration. It also has firmware rollback, WiFi changes that go back to the old network if the new one fails, the previous network as a fallback, the one device password, three factory resets (USB console, web page, and the BOOT button with the board LED), and reads the power and solar monitors over WiFi for display. It runs on the trailer's board with both probe buses connected. Bench tested: a wrong WiFi password, a successful change to a new trailer network, a restart and a power cut during a WiFi change, all three factory resets (the USB one with PlatformIO's CR LF line endings), logins from `curl --digest` including uploads, and restoring a backup over USB and the web. Still to test on real hardware: reading the power and solar monitors (they aren't on the trailer WiFi yet), falling back to the previous network, heating under automatic control, the fans, and the buzzer. One crash right after first-time setup didn't happen again; see [TODO.md](../TODO.md). The heater no longer reads the battery shunt (0.2.19); see [Battery level](#battery-level-from-the-power-monitor-planned). Wiring is in [WIRING.md](WIRING.md).

This controller keeps the trailer's two battery boxes in a safe temperature range. It heats the batteries in pairs, one pair per aluminum plate, and runs the bench cooling fans. It also estimates how much energy the heating system itself uses.

**Out of scope:**
- Charge-source switching (the solar and charger relays from the original version) moves to separate hardware.
- Battery monitoring belongs to the trailer power monitor (repo `trailer-power-monitor`), a separate ESP32 that reads the shunts. The heater doesn't connect to them.

## Goals

- 4 heated zones, one per aluminum plate, each holding 2 batteries. Each zone has 2 pads on 1 switched output, a plate sensor, and a sensor on each battery.
- One pair of cooling fans for the whole bench.
- Fail safe: an output never runs on a missing, invalid, or stale input. A zone with a failed probe falls back to another good sensor or follows its neighbor zone, and turns off if neither is possible.
- Keep heating off grid through a single probe failure, and report it.
- Limit how much of the battery bank the heaters can use.
- Nearly every setting can be changed from the web UI without a recompile.
- Temperature logging, so the estimated defaults can be replaced with measured ones.
- Energy estimate for the heating system, with history and totals.
- An audible alarm (buzzer) for problems that put the batteries at risk.
- A web UI for setup and monitoring, over the trailer's WiFi or the controller's own network.
- Settings backup and restore, so a spare controller can take over quickly.
- A JSON API for external monitoring and control.
- A Prometheus endpoint, for the future Raspberry Pi with Grafana and/or Zabbix (separate repo).
- Reuse the existing controller board and wiring where possible.

## System facts

| Item | Detail |
| --- | --- |
| Layout | Two boxes side by side on one bench: box A (batteries 1-1 to 2-2) and box B (batteries 3-1 to 4-2). One controller mounted between them. |
| Zones | Each box has 2 plates, each holding 2 batteries: zones 1 and 2 are in box A, zones 3 and 4 in box B. Batteries are named by zone and position, so zone 3 holds 3-1 and 3-2; the stored names stay `b1` to `b8`. Heating one battery on a shared plate isn't practical, so a zone heats both. |
| Batteries | 8 × Weize 12 V 100 Ah LiFePO4, in parallel. The BMS blocks charging at low temperature (check the exact cutoff in the manual). Each BMS acts on its own, so one cold battery stops charging while the rest continue. |
| Stack | From the top down: 2 batteries, a 12" × 12" × 1/4" aluminum plate (heat spreader), 2 heater pads stuck to the plate's underside (one under each battery), 1" pink XPS foam board in the bottom of the box. The plate's edges rest on a wood ledge around the box. The pads, plate probe, and thermal switches are all fixed to the plate's underside. 1/4" neoprene around the batteries holds them in place and insulates their sides. The plate spreads the heat across both battery bottoms and adds thermal mass, so temperatures change slowly. |
| Heater pads | 8 × Liliful 12 V 25 W silicone, 80 × 100 mm, 2 per zone wired in parallel. Every finished zone measures 3.1 Ω, so a zone draws 3.9 A and makes 46 W at 12 V, or 4.7 A and 68 W at 14.5 V. All 4 zones draw 15.5 to 18.7 A. |
| Thermal switches | KSD301 normally-closed 50 °C switches rated for 10 A, two per plate (8 total), screwed to the plate beside the pads. A plate's two switches are in series and feed both its pads, so either one turns off the whole plate. They protect the batteries if a MOSFET fails shorted or the firmware fails, and close again on their own once the plate cools. See [Decision: thermal switches](#decision-thermal-switches). |
| Switching | XY-MOS modules (2 × AOD4184 in parallel, switching the negative side, 100k gate pull-down, so they stay off during boot), one per zone. The seller lists a 3.3–20 V trigger and 15 A continuous; a zone draws about 5 A. The MOSFETs themselves are specified at 4.5 V, so confirm one module with the voltage check in [WIRING.md §3](WIRING.md#3-heater-zone-4). The same module switches the fans. |
| Fans | 2 × 2-wire 12 V computer fans for the whole bench, on/off only. With no tach wire, the firmware can't detect a fan failure directly. The stand-alone temperature relay that runs them today is removed. These are separate from the trailer's roof vent fans. |
| Summer heat | The heat in the bench comes mostly from the solar MPPT chargers, the inverters, and the 100 A battery charger, not the batteries. A mini split usually keeps the trailer at or below about 78 °F, so the fans have cool air to work with. |
| Controller | ESP32 DevKit V1 (WROOM-32). A mini buck converter takes 12 V down to 5 V for VIN. |
| Display | 0.96" SSD1306 128×64 OLED, I2C address 0x3C. |
| Buzzer | 12 V active piezo buzzer (about 85–95 dB, about 20 mA), switched by the existing output on GPIO 13 (the old solar relay output). |
| Sensors | DS18B20 waterproof steel probes (6 mm × 30 mm, 3-wire lead), one part type for every role: the 4 on hand plus about 12 more. |
| Battery monitor | The Junctek KG-F shunts are read by the trailer power monitor, not the heater (see [Battery level](#battery-level-from-the-power-monitor-planned)). |
| Power connection | Positive feeds come from the trailer's 12 VDC fuse box. Every negative returns to the Loads negative bus bar, so the state-of-charge and outgoing shunts both count this system. Details in [WIRING.md §1](WIRING.md#1-power-distribution). |

## Sensor layout

14 sensors on two 1-wire buses, one per box, using the controller board's two existing sensor connectors. Box A stays on the 4-sensor connector (GPIO 4). Box B's single-sensor connector moves to its own pin, GPIO 15. See [Decision: sensor buses](#decision-sensor-buses). Sensors are identified by ROM address and assigned to a role in setup, never by the order the bus finds them.

| Role | Per box | Placement |
| --- | --- | --- |
| Plate | 2 (one per zone) | Probe on the plate's underside, midway between the two pads, on a thermal pad and held with Kapton tape. It reads the plate the batteries sit on. |
| Battery | 4 (one per battery) | Probe flat against the case side wall at mid-height, away from the terminals and well above the plate, so it reads the cells rather than the plate. The 1/4" neoprene holds it against the case and cuts it off from the air; that matters more than tight contact. On each plate, one probe goes on the left battery's left side and the other on the right battery's right side. These outer sides are the coolest, so heating decisions lean toward keeping the batteries warm enough. |
| Box air | 1 | Probe in free air, high up and on the side nearest the chargers and inverters, not touching a battery, a wall, or the equipment. This probe runs the fans, so it needs to feel the equipment's heat. |

| Bus | Board connector | GPIO | Serves |
| --- | --- | --- | --- |
| A | Existing 4-sensor connector | 4 | Box A: 7 sensors |
| B | Existing single-sensor connector, moved off GPIO 4 | 15 | Box B: 7 sensors |

- Wire each sensor with 3 wires (powered mode), not parasite power.
- Bus A keeps the board's existing 4.7k pull-up. Bus B gets its own 4.7k from DQ to 3V3.
- Buy DS18B20s from a reputable seller; counterfeits are common.

## Pin map

Every pin is used as the original board is wired, except the single-sensor connector, which moves from GPIO 4 to GPIO 15. The buzzer takes over the old solar relay output.

| GPIO | Use |
| --- | --- |
| 27, 26, 25, 33 | Zones 1–4 (zones 1–2 box A, zones 3–4 box B). Existing heater outputs. |
| 19, 18 | Fan 1, fan 2. Existing fan outputs. On this build only fan 2 is used. See [WIRING.md](WIRING.md#4-fan-channel-2) |
| 13 | Buzzer. Existing output (was the solar relay). |
| 23 | Spare output (was the charger relay). |
| 4 | 1-wire bus A (box A), the existing 4-sensor connector. |
| 15 | 1-wire bus B (box B), the existing single-sensor connector moved here, plus a 4.7k pull-up. A startup-setting pin, but safe for this use (see [Decision: sensor buses](#decision-sensor-buses)). |
| 21 / 22 | OLED SDA / SCL. Existing. |
| 32 | Free, available as an output (no connector on the board) |
| 34, 35, 36, 39 | Free, input only, reserved |

## Control

Settings and the UI use °F. Every threshold below is a setting with the default shown, and can be changed on the Settings page (see [Settings](#settings)). The defaults are estimates until the zones are characterized.

### Heater zone (×4, each runs on its own)

The colder of the zone's two batteries decides whether heat is needed. The plate sensor holds the plate at a target. The target starts low and steps up only if the batteries aren't warming.

1. **Idle.** Pads off. Go to step 2 when the colder battery is below `heatOn` (40 °F).
2. **Heating.**
   - The plate target starts at `plateStart` (75 °F).
   - **Holding the plate at target:** pads on below the target, off at target + `plateBand` (2 °F), using fresh, smoothed readings (updated about every 2 s).
   - **Stepping up:** every `stepInterval` (15 min) that the colder battery is still below `heatOff`, raise the plate target by `plateStep` (5 °F), up to `plateCap` (105 °F).
3. **Done.** Once the colder battery reaches `heatOff` (50 °F), turn the pads off, reset the target to `plateStart`, and go back to Idle.

- **Warm battery stop:** the zone turns off if either battery is above `battStop` (70 °F), whatever the other one reads.
- **Maximum run time:** after `maxRun` (12 h) in Heating without reaching `heatOff`, the zone rests for `maxRest` (30 min), raises a warning, then tries again. Two pads warm two batteries only about 4–5 °F per hour before losses, so a long run from a deep chill is normal.
- **Failed or loose probe:** see [Probe failures and follow mode](#probe-failures-and-follow-mode).
- The on/off cycling around the plate target acts as slow PWM. The plate's thermal mass smooths it out, so a fixed time-proportioned window isn't expected to be needed.

### Night heating

Optional, and off by default. While nothing can charge the batteries, they only need to stay above their lowest discharge temperature, which takes less power than keeping them ready to charge.

| Setting | Default | Meaning |
| --- | --- | --- |
| `nightHeat` | Off | Turns this on |
| `nightOn` | 20 °F | At night, a zone heats only when its colder battery is below this, and stops 5 °F above it |
| `nightStart` | 5:00 PM | Night begins |
| `readyBy` | 8:00 AM | Night ends, and the batteries should be up to `heatOn` |
| `warmRate` | 4 °F per hour | How fast the pads warm the batteries |

- **Morning warm-up:** each zone starts by itself once (`heatOn` − colder battery) ÷ `warmRate` is at least the time left until `readyBy`. From 20 °F that's 5 hours before. Once started it carries on until morning, and then to `heatOff` as usual.
- **Clock not set:** it's never night, so the batteries are kept warm.
- **Safety rules, drain limits, and follow mode** work the same at night. Until `readyBy`, the "heating not keeping up" warning uses 5 °F below `nightOn`.
- **Charging at night:** a battery below its BMS's charging limit won't accept a charge. Turn this off when running a generator or using shore power at night.
- **Daylight saving:** the local time offset comes from the last browser that opened the page. After the clocks change, open the page once.
- **Before turning it on:** check the discharge temperature limit in the battery's manual, and set `warmRate` from a measured warm-up on a cold morning.

### Probe failures and follow mode

Off grid, one bad probe shouldn't stop the heat. Zones in the same box are neighbors: zones 1 and 2 (box A), and zones 3 and 4 (box B). A zone that can't trust its own sensors follows its neighbor.

| Problem | How it's detected | What the zone does |
| --- | --- | --- |
| One battery probe stale | [Sensor reading rules](#sensor-reading-rules) | Runs on the other battery probe on the same plate. Returns to normal when the probe recovers. |
| Loose battery probe | The plate's two batteries differ by more than `probeDiff` (10 °F) for `probeDiffTime` (30 min). The alert names the probe reading closer to box air as the likely one. | Follows the neighbor until the alert is cleared. |
| Both battery probes stale | Sensor reading rules | Follows the neighbor until a probe recovers. |
| Plate probe stale | Sensor reading rules | Follows the neighbor until the probe recovers. |
| Zone not heating (often a loose plate probe) | The plate rises less than `riseMin` (3 °F) in the first `riseWindow` (15 min) of a heating run | Follows the neighbor until the alert is cleared. |
| Plate reading falls during a run (loose plate probe, or pads without power) | With the pads on for at least 5 min, the reading falls 5 °F more than a steady 0.5 °F per minute would explain | Same as a zone that isn't heating |

**Following** depends on what still works:

- **Own plate probe good:** the zone heats when the neighbor is heating, to the neighbor's plate target. Its own plate probe still controls and limits its pads.
- **Own plate probe bad:** the zone's pads switch on and off with the neighbor's pads. This is allowed only while at least one of its own battery probes is fresh and below `battStop`. The 50 °C thermal switches are the only limit on that plate's temperature, so they must be fitted. This is a deliberate exception to the usual rule of turning off when a required sensor is lost (decided 2026-12-14): the plate probe can't easily be reached off grid.

A zone can follow only a neighbor that is running normally on its own sensors. Otherwise it turns off. Following always raises a warning and shows on the dashboard.

- The rise check covers only the start of a run. Later, the batteries soak up the heat and a healthy plate rises slowly, so the falling check takes over. It's the same idea as a 3D printer's thermal runaway protection.
- The falling check can't see a probe that comes loose in air about as warm as the plate. `battStop`, `maxRun`, and the thermal switches still limit the heat.
- If both of a plate's battery probes come loose together, they agree with each other and this check misses it. `plateCap`, `maxRun`, and the drain limit still bound the heat.
- A cut sensor cable takes out both zones in a box, so neither has a neighbor to follow and that box stops heating.

### Battery drain limit

- **Amp-hours:** all heaters stop once they've used `ahLimit` (150 Ah) in the last 24 hours, based on the [power estimate](#power-estimate). They resume when the rolling total drops below 90% of the limit, or as soon as the limit is raised. The rolling total survives a reboot.
- **Low voltage:** all heaters stop below `lowVolts` (12.4 V) and resume above `lowVoltsOk` (13.0 V).
- **Low charge:** all heaters stop when the state of charge drops below `minSoc` (30%) and resume 5% above it.
- **Without a battery reading,** the voltage and charge limits are skipped and the amp-hour limit still applies. Heating continues. Until the heater reads the [trailer power monitor](#battery-level-from-the-power-monitor-planned), that's always the case, so the amp-hour limit is the one that guards the bank.
- **All three** raise a warning. Batteries left below freezing can't charge until they warm up, so set the limit with that in mind.

### Sensor reading rules

One bad read never turns a heater off by itself. A bad read is thrown away, and control keeps using the last good value until that value goes stale. Turning a zone off (safety) is kept separate from reporting a sensor fault (diagnostics), and each has its own threshold.

| Step | Rule |
| --- | --- |
| Read | All sensors on the bus convert together, then each is read, about every 2 s. |
| Reject | Throw away a read that is NaN, −127 °C (disconnected), fails its CRC, or is outside −40 to 185 °F. Also throw away 85 °C (185 °F), the value a DS18B20 reports right after a power glitch, unless the last good value was close to it. Retry a rejected read once right away. |
| Spike check | A read that jumps more than `spikeLimit` from the last good value (10 °F for battery and air sensors, 20 °F for plate sensors) is held, not used. It's accepted if the next read agrees with it, so a real fast change gets through a few seconds late. |
| Smooth | Control uses the average of the last 3 accepted reads. |
| Offset | Each probe can have a correction of up to ±10 °F, set on the Probes page and added after the steps above. It's saved by ROM address, so it follows the probe to any role. Control, safety limits, logs, and `/metrics` all use the corrected value. The page explains the risk and asks before saving. **Calibrate** works the offsets out instead: put the probes in water at a known temperature (32 °F for ice water by default, or a trusted thermometer's reading), and the page waits for 30 s of steady readings from each one, shows the offsets, and saves them after asking. A probe that isn't steady, or would need more than ±10 °F, is left alone. The limit keeps a mistyped offset from hiding a really hot plate. |
| Fresh | A value stays fresh for `staleAfter` after its last accepted read: 30 s for battery and air sensors, 15 s for plate sensors. Batteries change slowly. A plate changes faster, but the thermal switches are the backstop. |
| Stale | A stale value is never used for control. The zone falls back as described in [Probe failures and follow mode](#probe-failures-and-follow-mode), and turns off if there's no valid fallback. |
| Fault | A sensor stale for 2 minutes is reported as a sensor fault and sounds the warning alarm. A short dropout only shows as stale. |
| Recover | After going stale, a sensor needs 3 accepted reads in a row before control uses it again. The alert stays listed until you clear it. |
| Stuck | A sensor whose reading hasn't changed at all in 6 hours is reported as a warning. A real DS18B20 reading jitters by about 0.1 °F. |
| Count | Each sensor keeps counts of rejected reads, spikes, and stale events since boot, or since "Reset counts" on the Probes page, shown on the Probes page, in `/api/sensors`, and in `/metrics`. A flaky probe or splice shows up as a rising count well before it causes a fault. |

### Heater safety (per zone)

| Condition | Action |
| --- | --- |
| A required sensor is missing or stale and the zone can't fall back or follow its neighbor | Zone off. Resumes when its sensors recover or the neighbor can be followed. |
| Either battery above `battStop` (70 °F) | Zone off. Resumes through the normal `heatOn` check. |
| Plate above `plateMax` (115 °F). The batteries sit directly on the plate, so this stays close to the LiFePO4 charging limit (113 °F). | Zone off. Resumes when the plate drops below the current target. |
| Plate rises more than `offRise` (5 °F) in `offWindow` (15 min) while the zone is off, starting 10 min after it switched off | Urgent "heater stuck on" alarm. The firmware can't turn off a shorted MOSFET, so pull that box's fuse (A or B). |
| `maxRun` reached, or a drain limit reached | Zone rests, or all heaters stop |
| Firmware update starts | All heaters off until the update finishes and the controller restarts |

- The thermal switches are the backstop against a MOSFET that fails shorted, because the firmware can't switch that zone off.
- **Limit:** with one plate sensor per zone, a single failed pad isn't detected directly. The zone still heats on the other pad, just more slowly, and the "heating not keeping up" warning catches it if one pad isn't enough. An open thermal switch stops both pads, and "the plate isn't warming" reports it. Check each pad's resistance at commissioning and whenever the warning appears.

### Fans (one pair for the whole bench)

The fans cool the chargers and inverters, so box air runs them. Battery temperatures are for reference, plus the backups below. The batteries warm up far too slowly to be a useful trigger.

- **Trigger:** the hotter of the two box air probes. If one fails, the other is used.
- **Staging:** fan 1 turns on above `fan1On` (88 °F). Fan 2 joins above `fan2On` (95 °F). Both turn off below `fanOff` (84 °F), which is set above the trailer's usual 78 °F so the fans can actually reach it.
- **Minimum run:** each fan stays on at least `fanMinRun` (2 min) once started.
- **Battery backup:** both fans run if any battery is above `battFan` (100 °F), whatever the air reads.
- **Both air probes failed:** both fans run while any battery is above `fanNoAir` (80 °F). That keeps cooling on in summer and off in winter. The sensor fault alert sounds as usual.
- **No valid sensors at all:** fans hold their last state if it was on; otherwise they stay off.
- **Hot trailer:** if the mini split is off and the trailer is above `fanOff`, the fans may run continuously. That's harmless but uses some power.

### Alarms (buzzer)

The firmware sounds the buzzer for conditions that put the batteries at risk. Several checks look for an expected effect (for example, a plate warming once its pads are on), so they also catch failures no sensor reports directly.

| Level | Condition (defaults) | Sound |
| --- | --- | --- |
| Urgent | Any battery above `battHigh` (113 °F, the LiFePO4 charging limit) | Fast beeping, continuous |
| Urgent | A plate above `plateMax` | Fast beeping, continuous |
| Urgent | Heater stuck on: a plate warms while its zone is off | Fast beeping, continuous |
| Urgent | Whole bus lost: no sensor on a bus has an accepted read for 2 min (shorted or cut cable, failed pull-up). All heating in that box has stopped. | Fast beeping, continuous |
| Urgent | Cooling not keeping up: box air above `airHigh` (110 °F) after both fans have run for `airHighTime` (10 min) (failed fan, blocked airflow, or too much heat; covers having no fan tach) | Fast beeping, continuous |
| Warning | Sensor fault, loose battery probe, "zone not heating", or a zone following its neighbor | One chirp every 5 min |
| Warning | Maximum run time or a drain limit reached | One chirp every 5 min |
| Warning | Heating not keeping up: a battery below `battLow` (35 °F) for 1 h while its zone is heating | One chirp every 5 min |

- **One alert per problem:** an alert is one condition on one zone, probe, or bus, such as "loose probe, battery 2-1".
- **Silence:** silencing applies to that one alert, urgent or not, and has no time limit. It survives a reboot. Every other alert still sounds.
  - From the UI or API: silence one alert.
  - The ESP32's BOOT button (GPIO 0, read after boot) silences every alert active at that moment with a short press; no extra hardware. A long hold starts a [factory reset](#factory-reset).
- **Clearing is manual:** an alert stays listed, silenced or not, until you clear it. The buzzer stops by itself if the condition goes away. If the condition is still there when you clear the alert, it comes back as a new alert and sounds again.
- **Silencing never changes control.** Every safety action still happens.
- **No alarm** for WiFi loss or anything else that doesn't affect the batteries.
- **Visible too:** every alert, its reason, and whether it's silenced show on the OLED, in the UI, and in `/api/status`.
- **Boot chirp:** the firmware gives one short chirp at startup, so a reboot is audible. It's silent in `all-off` mode and after the planned restart during a WiFi outage.

**Limit:** if the controller loses power or its buzzer fails, nothing sounds. A hang is handled by the 30 s watchdog, which reboots the controller (the boot chirp gives an audible sign it happened). A dead controller is covered by an external watchdog: see [External watchdog](#external-watchdog-required-before-relying-on-the-heater).

### Manual output test

The Test page and the API can switch any output on or off by hand: each zone, each fan, the buzzer, and the spare output.

- **Timed:** each test ends after `testTime` (5 min) unless another time is chosen (2 hours at most), or sooner if stopped. The output then returns to automatic control.
- **One zone at a time.** A zone test also ends when its plate reaches the limit chosen for the test, 115 °F at most.
- **Works in any mode,** including `heat-off` and `all-off`, so outputs can be checked in summer.
- **Safety still applies:** a zone won't start, or stops, if its plate probe is missing or stale, the plate is above `plateMax`, or a battery is above `battHigh`. A zone that has lost its plate probe can't be tested this way.
- **Visible:** a bar floats at the bottom of every page while a test is running, and the event log records it.

### Modes

| Mode | Values |
| --- | --- |
| Global | `auto`, `heat-off` (summer: fans still run), `all-off` |
| Per zone | `auto`, `off` |

Modes are saved and survive a reboot. A new or factory-reset controller starts in `all-off`, so nothing runs until the owner chooses `auto`. Alerts still sound in `all-off`.

## Power estimate

The controller knows when every load is on, so energy is estimated as on-time × the load's current, summed per load.

| Load | Current used | Source |
| --- | --- | --- |
| Zone *n* | V ÷ R<sub>n</sub> while on | R<sub>n</sub> = measured cold resistance of the zone's two pads in parallel (setting; default 2.88 Ω). A measured current can be entered instead. |
| Fan *n* | Rated current while on | Setting. Default 0.15 A each, from the label of the Wathai 120 mm, 2000 RPM fans |
| Baseline | Constant | Setting, default 80 mA (measured at 12.8 V with the ESP32, OLED, MOSFET modules, and buck converter: 78 to 80 mA ≈ 1 W ≈ 1.9 Ah/day, with everything off and some probes not yet fitted). |

- **Battery voltage:** the `busVolts` setting (default 13.2 V), which keeps accuracy to about ±10%. The heater doesn't measure it.
- **The trailer power monitor is the real reading** of everything the bank supplies. This estimate shows the heating system's share of it.

### History

| Data | Resolution | Retention | Where |
| --- | --- | --- | --- |
| Hourly | 1 h | 48 h | LittleFS, written hourly |
| Daily totals | 1 day | 1 year | LittleFS, written hourly |
| Lifetime Ah and Wh totals, per load and overall | — | Until reset | NVS, written hourly |

A power loss costs at most the last hour. Use counted before the clock is set joins the first hour after it is.

Breakdown categories: heaters (box A), heaters (box B), each zone, fans, baseline.

### Temperature log

One record a minute, once the clock is set: all 14 temperatures, each zone's target, and how long every output was on. Firmware before 0.2.19 also logged the shunt's readings.

- **Size:** 46 bytes a record, or 66 KB a day, one file per day. The last 14 days are kept (about 930 KB).
- **Writes:** collected in RAM and written every 10 min to limit flash wear. A power loss costs at most 10 min.
- **Use:** temperature graphs in the UI, and a CSV download for working out warm-up rates and tuning the defaults.

### Storage and memory limits

Every log has a fixed limit, so logging can't fill the flash or the memory.

| Data | Most it can use |
| --- | --- |
| Temperature log | 15 daily files of 65 KB, about 970 KB |
| Power history | 22 KB, always the same size |
| Event log | 24 KB |
| **Total** | About 1,016 KB of the 1,152 KB partition |

- Above 90% full, the oldest temperature files are deleted first. Cleanup looks at the files themselves, so a long time without power or a wrong clock leaves nothing behind.
- Only 15 minutes of readings wait in memory (under 1 KB). Downloads are sent a piece at a time.
- If free memory falls below 50 KB (normally about 130 KB), web requests are refused with error 503 until it recovers. So is a request that runs out of memory part way (0.2.23). Heating control carries on.
- Memory figures count only memory that data can use (`src/heap_memory.h`). Before 0.2.23 they also counted about 43 KB that only code can use, so they read that much higher.

### Event log

Events with their times, kept in two text files of about 12 KB each, enough for well over 200 events: alerts raised, silenced, and cleared; follow mode starting and ending; mode and setting changes; firmware updates; and every restart with its cause.

### Clock

Daily and weekly totals need the real date. The ESP32 gets it from:

1. Internet time (NTP) when the WiFi has internet. The future Pi can also serve NTP.
2. Otherwise, the browser sets it whenever the UI is opened.
3. Until one of those happens, events show only the uptime, and the temperature log and power history wait.

No real-time clock module is needed. A DS3231 can be added later if gaps after power loss become a problem.

## Settings

Settings are stored with the ESP32 `Preferences` library (NVS) and edited on the Settings page or through `PUT /api/config`, with no recompile. Both use the same names and limits. Each has a default, a unit, and a short explanation on the page, plus a "Default" link that puts it back. Changes apply immediately. `Preferences` limits names to 15 characters.

**Adjustable:** every threshold and time in this document, modes, zone names, sensor assignments, zone resistances, fan currents, `busVolts`, baseline current, and WiFi.

**Fixed in firmware:** pin assignments, the watchdog time, and the hard limits below. The firmware checks every change against these limits, even with the password, and rejects anything outside them, with a message saying why. An invalid stored value falls back to its default.

| Setting | Default | Allowed |
| --- | --- | --- |
| `heatOn` | 40 °F | 34–55 °F |
| `heatOff` | 50 °F | `heatOn` + 2 to 65 °F |
| `nightOn` | 20 °F | 10–40 °F, at or below `heatOn` |
| `nightStart` / `readyBy` | 5:00 PM / 8:00 AM | Any time |
| `warmRate` | 4 °F per hour | 1–15 °F |
| `battStop` | 70 °F | `heatOff` + 5 to 80 °F |
| `plateStart` | 75 °F | 60–90 °F |
| `plateCap` | 105 °F | `plateStart` to 108 °F |
| `plateMax` | 115 °F | `plateCap` + 5 to 118 °F |
| `battHigh` | 113 °F | 100–113 °F |
| `maxRun` | 12 h | 1–48 h |
| `maxRest` | 30 min | 10 min–4 h |
| `ahLimit` | 150 Ah per 24 h | 10–500 Ah, or off |
| `lowVolts` / `lowVoltsOk` | 12.4 / 13.0 V | 11.5–13.4 V, at least 0.3 V apart |
| `minSoc` | 30% | 5–90%, or off |
| `testTime` | 5 min | 30 s–30 min |
| `probeDiff` / `probeDiffTime` | 10 °F / 30 min | 5–30 °F / 5 min–4 h |
| `riseMin` / `riseWindow` | 3 °F / 15 min | 1–20 °F / 5–60 min |
| `fan1On` / `fan2On` / `fanOff` | 88 / 95 / 84 °F | 80–110 °F, with `fanOff` at least 3 °F below `fan1On`, and `fan2On` at or above `fan1On` |
| `fanMinRun` | 2 min | 0–30 min |
| `airHigh` / `airHighTime` | 110 °F / 10 min | 100–130 °F / 2–60 min |
| `battFan` | 100 °F | 85–110 °F |
| `fanNoAir` | 80 °F | 70–100 °F |
| `offRise` / `offWindow` | 5 °F / 15 min | 2–20 °F / 5–60 min |

The full list, with limits and descriptions, is the table in [settings.cpp](../lib/core/src/settings.cpp).

## WiFi, updates, and storage

WiFi works the same way as `garage-heater-v2` (its `src/webserver.cpp`), which has proven reliable. It adds a required password and a chosen access point mode. A dedicated `MaintainWifi` task runs these states:

| State | Behavior |
| --- | --- |
| `STA_CONNECTED` | Joined the stored network. |
| `STA_CONNECTING` | Trying the stored network, with the setup access point off. A failed attempt is retried after 1 s, and one that never ends after 20 s. This goes on for 45 s, or for 3 min if the network is in range and its password has worked before, because access points can refuse for a minute or more after another one goes down. |
| `AP_SETUP` | The controller's own network, `battery_heater` by default, at `192.168.4.1`, with the full web UI. Open until a password is set, then password protected. After 2 min the trailer network is retried. The access point never shuts off while a phone is connected to it. |
| `AP_ONLY` | The same network, kept on by choice. The trailer network is never tried. |

Each time the controller's own network starts, it first looks around for about 2 s and uses the quietest of channels 1, 6, and 11.

- **No stored network:** stays in `AP_SETUP` indefinitely.
- **Previous network:** when a new trailer network is saved, the one before it is kept as the previous network, if it had worked. When the saved one can't be joined, the previous one is tried before the controller's own network, then both are tried again after each 2 min on its own network. Whichever joins becomes the saved one, and the other becomes the previous one if it has worked. Forgetting the trailer network forgets both.
- **Changing the trailer network:** if the current one has worked before, the new one is tried first and saved only once the controller has joined it. It counts as joined when connected with an address to that network name, after the old connection has ended. If the join gives up (the controller would bring up its own network) or 3 minutes pass, the old network is put back, with no restart. A restart during the try comes back on the old network, because nothing new was saved. Another WiFi change, or one during an update, is refused until the try ends. The try, its result, and why a join failed (for example "the password was refused" or "network not found") go in the event log, and `/api/wifi` and the System page show the network being tried, the time left, and how the last change went. With no working network to come back to, the new one is saved at once, as during first-time setup. Why: in the trailer, a mistyped password would otherwise leave the controller on its own network, which only someone on site can reach.
- **Long outage:** after 30 min offline with a stored network, the controller reboots, but only when no zone is heating, only once per outage, and without the boot chirp. Retrying carries on after the reboot. It never reboots for this in `AP_ONLY`.
- **Connected, but nothing gets through** (0.2.24): WiFi can say it's connected while no traffic passes. It did in a test after memory ran out, and only a restart ended it. `RouterCheck` (`lib/core/src/wifi_policy.*`) notices:
  - While joined to the trailer's WiFi, the controller pings the router every 30 s. A request from another device, or a reply from the power or solar monitor, counts too, so a router that's down doesn't cut off a WiFi that still works.
  - After 5 min with nothing, it turns WiFi off and on and joins again. After 5 more, it restarts the controller, but never while an output is on.
  - It does nothing until the router has answered a ping on that network since the last start, because some routers never do. So it can't restart over and over.
  - It never runs on the controller's own network, during first-time setup, while a new network is being tried, or during an update.
  - Both steps go in the event log.
- **Station settings:**
  - `WiFi.setSleep(false)`
  - transmit power limited to 8.5 dBm, because at full power the ESP32 can slowly turn its own transmitter down ([Espressif issue 19621](https://github.com/espressif/esp-idf/issues/19621))
  - `WIFI_ALL_CHANNEL_SCAN` with `WIFI_CONNECT_AP_BY_SIGNAL`, so it joins the strongest mesh access point
  - the ESP32 never changes access points by itself, so 30 s after joining, then every 10 min, it looks for another one if the signal is below -60 dBm. It moves if one is at least 8 dB stronger, then waits an hour before looking again. It doesn't look during an update.
  - `WiFi.persistent(false)`
  - credentials stored in NVS
- **WiFi mode setting:**
  - `wifi` (default): join the trailer network, and keep trying forever if it drops, the same way garage-heater-v2 does. It tries for 45 s (3 min if the network is there but refusing), offers the controller's own network for 2 min, then tries again. It never gives up or switches to `ap` by itself. The only pause is while a phone is connected to the controller's own network.
  - `ap`: always use the controller's own network. There's no internet time in this mode, so the clock comes from the browser.
- **Controller network settings:** name (1–32 characters) and password (8–63 characters), both changeable at any time from the WiFi page. Changing either one disconnects your phone, so the page first shows the new details to reconnect with.
- **Hostname and mDNS:** `batteryHeater`, so the UI is at `http://batteryHeater.local`.
- **Updates:** OTA from PlatformIO (`espota`) and `.bin` upload through the web UI. All heaters turn off first. Progress shows on the OLED. The watchdog is fed during transfer. A new firmware must pass a check, or the previous one comes back (see [Firmware rollback](#firmware-rollback)).
- **PlatformIO updates (`espota`):** checked against the device password. The firmware contains no password. The PC keeps its copy in the untracked `include/secrets.h` (copy `include/secrets.example.h`), and the `ota` build stops with a message if it's missing. They work only once setup is done. ArduinoOTA takes its password only once, when it starts, so **changing the device password restarts the controller** (from the web page or the USB `password` command), with every output off and the logs saved, and the old password stops working at once. No restart is needed when PlatformIO updates haven't started yet (first-time setup, or new firmware still on trial). During an update it waits until the update has ended. A USB `load` that also changes the WiFi network doesn't restart, because that would end the network's try; it logs that PlatformIO takes the new password after the next restart.
- **Flash layout:** a custom partition table keeps the logs and history in their own LittleFS partition, so updating the UI files doesn't erase them. Set this before the first install, because changing it later needs a USB flash.
- **Watchdog:** task watchdog at 30 s.
- **Boot log:** chip, heap, and flash information.

### Firmware rollback

In the trailer, updates arrive over WiFi only, so a firmware that breaks WiFi or the web server would otherwise need a USB cable to fix. Instead, every new firmware starts on trial:

- **Passing:** WiFi is up, and the controller's own web server answers `GET /api/status` through its WiFi address, after at least 2 minutes of running. With a trailer network saved, that means joined to it, with an answer from the router or another device in the last 90 s (0.2.24), because the controller's request to itself never uses the radio. In own-WiFi-only mode, the controller's own network counts. A separate task checks every 10 s, so a hung main loop also fails.
- **Failing:** a restart for any reason before it passes, including a crash, the watchdog, a power cut, or the restart button. It also fails if it hasn't passed after 6 minutes, and then restarts by itself. The bootloader then starts the previous firmware, which is still in the other app slot.
- **How:** the framework's app rollback, which Arduino ESP32 2.x builds with (`CONFIG_APP_ROLLBACK_ENABLE`). `verifyRollbackLater()` returns true so the framework doesn't pass the firmware as soon as it starts, and `esp_ota_mark_app_valid_cancel_rollback()` passes it. The code is in `src/firmware.cpp`.
- **Logged:** the trial starting, passing, and failing, and on the next start, which firmware is running again.
- **Shown:** the System page and `/api/status` (`firmware`) show the fallback version, the trial's time left and what it's waiting for, and the last firmware that failed.
- **No updates during a trial.** The restart after one would end the trial early, and the update would overwrite the fallback before the new firmware has proved itself. Uploads are refused with the time left.
- **Not covered:** the web pages (`littlefs.bin`). If they're broken, the firmware's built-in rescue page still takes an upload.
- **Testing it:** `pio run -e rollback-test` builds a firmware that never starts WiFi. Upload it from the System page. The controller is unreachable for about 6 minutes, then comes back on the previous firmware, and the event log says which one failed.

### First-time setup

1. Connect a phone to the open `battery_heater` network. The page opens at `192.168.4.1`.
2. On the setup page, pick the trailer network from the list and enter its password, or choose to use only the controller's own network. Then make up a password for the controller's own network. Until this is done, every other page and API call is refused and all outputs stay off, including manual tests and the serial console's `on` command.
3. Open `http://batteryheater.local` on the trailer network, or rejoin the controller's own network with the new password.
4. Assign the sensors, or load a settings backup.
5. Choose Automatic on the Home page. Until then the mode is `all-off`.

- The password protects the controller's own network. On the trailer network there's no separate login, so anyone on that WiFi can use the heater's page.
- The first password travels over an open network, so set it somewhere private, not at a busy campground.
- Passwords are never shown or returned by the API.
- The controller's own network can't take the name of a saved or nearby network, because nearby devices would join it by mistake. An owner once entered the trailer network's name and password on the old setup page, which asked only for a "network name".

### Settings backup

- **Download** saves every setting, zone name, sensor assignment, probe offset, and the other devices' addresses to one JSON file. Older backups with the shunt's address and `chargeDir` still restore; those entries are skipped.
- **Restore** loads that file. It shows what will change and asks before applying. Every value is checked against the hard limits; any that fail are listed and left unchanged.
- **Left out:** WiFi names, all passwords, and the global mode.
- **Versions:** the file records the firmware version. Settings missing from an older file keep their current values.
- **Replacing the controller:** flash the spare, then run `scripts/setup_board.py` over USB to set its password, join the WiFi, and restore the file in one step. See [BRINGUP.md](BRINGUP.md#set-up-a-board-over-usb). It can also be done from the web page: set the password, then restore the file. The probes keep their addresses, so the assignments still match.

### Device password

One password per controller, chosen at first-time setup (8 to 63 characters). There's no default and no other password.

- **It protects** the controller's own network (the rescue network) and every system-level change: WiFi changes, settings, probe places and offsets, removing a probe, Automatic mode, turning a zone or test output on, firmware and web page updates, restart, erasing history, resetting energy totals, factory reset, and downloading or restoring a backup.
- **Open without it:** every reading, status, history, and log; stopping (All off, Heat off, a zone off, stopping a test); silencing or clearing an alert; looking for probes or networks; resetting probe counts; and the browser's clock sync. Stopping something never waits for a password.
- **How it's asked for:** HTTP Digest authentication, user name `admin`. The browser asks the first time and remembers it. Checked on the controller for every such request, from any network, including the rescue network. `GET /api/login` only checks it, so the page can ask before a long upload.
- **Never** shown, logged, put in a backup, or echoed on the serial console.
- **Forgotten:** the USB console command `password` sets a new one and erases nothing. It asks for it twice and doesn't print it. `scripts/setup_board.py` does the same. Recovery always needs the USB port, never the network.

### Factory reset

Three ways, the same on every one of the owner's devices:

| Way | Needs the password | Steps |
|---|---|---|
| Web page | Yes | System page, Factory reset, then type `ERASE` |
| BOOT button | No | With the controller running, hold BOOT for 10 s (the OLED counts down, and letting go early cancels). When the OLED asks, let go, then press BOOT once within 10 s. Doing nothing cancels |
| USB console | No | Type `factory-reset`, then `ERASE`. Anything else cancels |

- **What happens:** all outputs turn off, then every setting, sensor assignment, WiFi detail (both saved networks and the own network's name), the other devices' addresses, and the password is erased and the controller restarts into first-time setup. Nothing heats until it's set up again.
- **Kept:** the firmware, temperature log, event log, and energy totals. To erase those and keep the settings, use **Erase history** on the System page.
- **Board LED** (GPIO 2, the DevKit's blue LED), for when there's no screen: on while BOOT is held, fast flashing once it's time to let go, slow blinking while it waits for the second press, and on while erasing. It goes off if you cancel.
- **Why two steps:** a computer connected over USB can hold the BOOT line low, and that mustn't erase anything.
- **Don't hold BOOT while pressing EN or applying power.** That puts the ESP32 in its USB flashing mode. If it happens, press EN alone.
- A short press still silences the active alerts. EN only restarts the chip, so the firmware can't use it.

## Firmware

PlatformIO, Arduino framework, ESP32 DevKit. Libraries:

- `paulstoffregen/OneWire` (probes are read directly, to tell a silent probe from damaged data)
- `adafruit/Adafruit SSD1306`
- `ESP32Async/ESPAsyncWebServer` and `ESP32Async/AsyncTCP`
- `bblanchon/ArduinoJson` (version 7)
- LittleFS

These are the same libraries garage-heater-v2 uses; OneWire comes with its DallasTemperature library.

| File | Responsibility |
| --- | --- |
| `src/main.cpp` | Startup, watchdog, task creation |
| `src/control.*` | Runs the rules below once a second, saves the modes, and tracks alerts |
| `src/outputs.*` | The only code that switches pins. Combines automatic control with manual tests, and enforces the setup lock |
| `src/sensors.*` | Bus scan (bus pins come from a list: GPIO 4 and 15), ROM-to-role mapping, validation, freshness |
| `src/config.*` | Settings in `Preferences` (NVS) |
| `src/energy.*` | Energy estimate, history, totals |
| `src/templog.*`, `src/events.*` | Temperature log and event log |
| `src/net.*`, `src/wall_clock.*` | WiFi, setup access point, mDNS; the clock |
| `src/peers.*` | Reads the power monitor and solar monitor over WiFi |
| `src/web.*`, `src/api.*` | UI files and updates; the API |
| `src/display.*`, `src/button.*`, `src/console.*` | OLED pages, BOOT button, serial commands |
| `src/lock.h` | One lock shared by the main loop and the web server |
| `lib/core/` | The rules themselves, with no hardware code, so they're tested on a PC with `pio test -e native`: settings limits, heating, fans, alerts, drain limit, WiFi states, probe filter |
| `src/diag.*` | Measures how hard the controller is working |
| `scripts/` | Build steps: compresses `data/` and marks its links so browsers keep the files until an update; passes the OTA password |
| `data/` | Plain HTML/CSS/JS, dark theme, charts drawn as SVG (no chart library) |

Startup and display behavior:

- **Boot:** all outputs low, no output test, then one short buzzer chirp. A zone can heat only after its sensors are valid and fresh, or it has a neighbor to follow.
- **OLED pages, rotating:**
  1. Status and address, for 1 s, or 4 s while there's an active alert to read
  2. Zones, for 4 s: plate temperature and target, both battery temperatures and whether it's heating for each of the 4 zones, then box air and the fans

### Web UI pages

| Page | Contents |
| --- | --- |
| Home | Everything on one phone screen: mode; the coldest battery; heater Ah used in the last 24 h; fans; every zone's battery and plate temperatures and state; box air; and a graph. The graph shows the colder battery in each zone, or one zone in full when you tap it. |
| Temperatures | Graphs per zone (30 min to 14 d) with heater on-times shaded; CSV download. This page, Home and Power each remember the time range you last picked, in that browser. |
| Power | Live W/A by category; stacked graph (6 h to 1 y); totals for today, yesterday, 7 days, 30 days, and since reset (Ah and Wh); per-zone table. |
| Settings | Every adjustable setting, with its default and allowed range (see [Settings](#settings)), grouped as heating, drain limit, fans, alarms, probe checks, power estimate, and testing. Zone names and whether each zone is used are here too, so a zone can't be turned off by accident from Home. |
| Events | The event log. |
| Probes | Every probe found on each bus: address, raw reading, smoothed reading, age, and error counts. Assign each one a role and zone. Hold a probe in your hand and the one warming fastest is marked. Probes that aren't assigned, and ones that are missing, are highlighted. Every probe found is saved, assigned or not, so one that stops answering stays listed after a restart until it's removed. |
| Test | Switch any output by hand (see [Manual output test](#manual-output-test)), next to live raw readings. |
| System | Trailer network, WiFi mode, controller network name and password, the other trailer devices, firmware upload, settings backup and restore, reboot, erase history, factory reset, and diagnostics. |

## API

Every call is refused until the device password is set (see [First-time setup](#first-time-setup)). After that, system-level changes need it, as HTTP Digest with user name `admin` (see [Device password](#device-password)), and readings, stopping, and silencing don't. Every `POST` and `PUT` must be `application/json`, which stops other websites open in your browser from sending commands.

| Method | Path | Purpose |
| --- | --- | --- |
| GET | `/api/status` | Temperatures, states, alerts, outputs, mode, uptime, WiFi, and the firmware trial and fallback |
| GET | `/api/config` | Settings, with defaults and allowed ranges |
| PUT | `/api/config` | `{"settings": {"heatOn": 41}, "zoneNames": [...4]}`, either part optional. If any value is refused, nothing changes. |
| GET | `/api/login` | Checks the device password and does nothing else |
| GET | `/api/diagnostics` | Memory, how busy the main loop is, how long answers take, and WiFi drops |
| GET | `/api/sensors` | Every probe: ROM address, role, raw and smoothed readings, age, and error counts |
| PUT | `/api/sensors/{rom}` | `{"role": "p1"}`: assign a place (`p1`–`p4`, `b1`–`b8`, `airA`, `airB`), or `""` for none. `{"offsetF": -1.5}`: set the probe's correction, from -10 to 10. Send one or the other. |
| POST | `/api/sensors/scan` | Look for probes again |
| POST | `/api/sensors/reset-counts` | Zero every probe's reading counts and last problem, as a restart does. Readings and heating carry on. |
| POST | `/api/sensors/{rom}/remove` | Take a probe off the list, free its place, and erase its offset. Refused while it's answering or a heater is on. Probes are never removed automatically. |
| GET | `/api/backup` | Download the settings backup |
| POST | `/api/restore` | `{"backup": {...}, "apply": false}`: check (`false`) or apply (`true`) a backup |
| POST | `/api/mode` | `{"mode": "auto"}`, `heat-off`, or `all-off` |
| POST | `/api/zones/{n}/mode` | `{"mode": "auto"}` or `off` |
| GET | `/api/alerts` | Alerts, with level, reason, start time, and whether each is active and silenced |
| POST | `/api/alerts/{id}/silence` | Silence one alert |
| POST | `/api/alerts/{id}/clear` | Clear one alert |
| POST | `/api/alerts/silence` | Silence every active alert |
| GET | `/api/temps/history?range=30m\|1h\|3h\|6h\|12h\|24h\|48h\|7d\|14d` | Temperature log as CSV, thinned for graphs (`&format=csv` downloads every record) |
| GET | `/api/events` | Event log, as tab-separated text: time (0 if the clock wasn't set), uptime, event |
| GET | `/api/power` | Live power and totals |
| GET | `/api/batteries` | `{"batteriesF": [...8], "coldestF": 53.5, "probes": 8}`: each battery probe (null when it has no good reading now), the coldest of the good ones, and how many are good. For other boards: the solar monitor stops charging from it when the batteries are cold |
| POST | `/api/power/reset` | Start the "since reset" totals over |
| GET | `/api/power/history?range=6h\|12h\|24h\|48h\|7d\|30d\|1y` | Use per hour or per day, as CSV |
| POST | `/api/outputs/{name}/test` | `{"on": true, "seconds": 60, "maxPlateF": 90}`: run or stop a manual test |
| POST | `/api/outputs/stop` | Stop every test |
| GET / POST | `/api/setup` | Whether setup is needed. POST `{"password", "network", "networkPassword"}`: the controller network's password and, if given, the network to join. Allowed before setup, with `/api/wifi/scan` and `/api/wifi/networks` for the list of networks. |
| GET (in `/api/status`) / PUT | `/api/peers` | Status in `/api/status` as `peers`. Change with `{"power": "<address>", "solar": "<address>"}`, either optional; empty turns one off. Needs the device password |
| GET / PUT | `/api/wifi` | WiFi state, including `trying`, `tryLeft`, and `lastChange` during and after a network change. Change one thing per call: `network` + `password`, `ownName` + `ownPassword`, `apOnly`, or `forget`. A new `network` is tried before it's saved (see [WiFi](#wifi-updates-and-storage)) |
| POST / GET | `/api/wifi/scan`, `/api/wifi/networks` | Look for networks, then read what was found |
| POST | `/api/time` | Browser time sync |
| POST | `/api/update?part=firmware\|ui` | Upload `firmware.bin` or `littlefs.bin`, as a form with the header `X-Battery-Heater: 1`. Refused with `409` while a new firmware is on trial (see [Firmware rollback](#firmware-rollback)) |
| POST | `/api/restart` | Restart |
| POST | `/api/factory-reset` | `{"confirm": "ERASE"}` |
| POST | `/api/recordings/erase` | `{"confirm": "ERASE"}`. Erases the temperature log, energy, and events, then restarts. Keeps the settings and the last 24 hours of heater use, which the drain limit counts |
| GET | `/metrics` | Prometheus text: temperatures, states, sensor error counts, and lifetime energy counters |

Zabbix can poll `/api/status` with an HTTP agent item and JSONPath preprocessing.

## Deferred (not in v1)

- Sensor auto-map (run one zone, find the sensors that warm up).
- Limit on zones running at once, and staggered zone timing.
- Heating only when solar or shore power is present (free input pins are reserved for it).

## Battery level from the power monitor (planned)

Until 0.2.18 the heater read the Junctek KG-F itself over RS-485. The trailer power monitor (repo `trailer-power-monitor`) now reads the shunts, so 0.2.19 removed that code, its wiring (GPIO 16 and 17 are free again), the Battery page, and `/api/battery`.

### Other trailer devices

Since 0.2.20 the heater reads the trailer's other two boards over WiFi, **for display only**. Nothing here feeds heater control yet.

| Device | Asks | Uses |
| --- | --- | --- |
| Power monitor (`trailer-power-monitor`) | `GET /api/power` | `battery`: volts, amps, state of charge, and the shunt's `ageSeconds` |
| Solar monitor (`epever-solar-monitor`) | `GET /api/solar` | `total`: panel watts, charge amps, kWh today, and whether every controller answered (`complete`) |

- **Addresses** are entered on the System page ("Other trailer devices") or with `PUT /api/peers`, and are saved and backed up. Empty means don't ask. There are no addresses in the code.
- **Every 10 s,** from a task of its own, with a 2 s connect and 3 s reply limit, so a slow or missing device can't hold up control or the web pages.
- **Stale readings are dropped:** a shunt reading older than 30 s shows as unknown, as the power monitor's design asks. Readings marked `simulated` are shown with a warning.
- **Not answering** for 30 s clears the old readings. The event log notes the first reply, a device that stops answering (with why), and one that comes back.
- **Reading only.** Both devices allow reading without their password, and the heater never sends them a change.

Planned, in [TODO.md](../TODO.md):

- **Battery voltage and charge from the power monitor,** once its real readings are checked. They feed the `lowVolts` and `minSoc` stops and the power estimate's voltage. A missing or stale reading skips those stops, as now, so a WiFi outage stays harmless.
- **Solar from the EPEVER solar monitor,** as a possible override: if the batteries are cold and heating has stopped for a drain limit, but the panels are producing well, heat anyway. Otherwise a bank that's both cold and low could stay stuck, because its BMS won't accept a charge until it warms up.

## Purchases

- About 12 × DS18B20 waterproof steel probes (1 m lead), for 16 total with the 4 on hand (14 used, 2 spare).
- One 12 V active piezo buzzer, if not on hand.
- Two 10–15 A inline fuses (heaters, one per box) and a 3 A and a 1 A fuse, if not on hand.

Thermal switches: 8 of the 50 °C ones are needed (some on hand; check the count). 40 °C ones are ordered for possible later use.

## Bring-up plan

1. **Wire the bench** (see [WIRING.md](WIRING.md)):
   - Pads in pairs with a 50 °C thermal switch on the plate beside each, and the plate sensors.
   - Fused heater feeds.
   - Move the single-sensor connector's data line from GPIO 4 to GPIO 15 and add its 4.7k pull-up. Box A on the 4-sensor connector, box B on the single-sensor connector.
   - Buzzer on the GPIO 13 output.
2. **Bring-up firmware** (written; see [BRINGUP.md](BRINGUP.md)):
   - Scan both buses and print ROM addresses, temperatures, and per-sensor error counts. Leave it running for a few hours to check both buses are reliable with all sensors attached.
   - Print all temperatures as CSV once a second to once a minute, for capturing test runs.
   - Switch any output from the serial console, with an automatic shut-off at `plateMax` or after a set time.
   - No automatic control beyond those shut-offs.
3. **Characterize the zones:**
   - Run one zone at a fixed target and record plate, battery, and box air curves, for both warm-up and cool-down.
   - Note how far apart the two batteries on a plate normally get. Set `probeDiff` well above that.
   - Pull one battery probe loose on purpose and record what it reads.
   - Measure the pad's foam-facing side at full power. It should stay well below 165 °F, where XPS starts to soften.
   - **Runaway test:** with the batteries off the plate, and someone watching, power a zone directly so the firmware can't turn it off. Confirm a thermal switch opens and cuts both pads, and record the plate and pad temperatures when they do. Do this for every zone before relying on it.
   - In warm weather, run the chargers and inverters hard and record box air with no fan, one fan, and two. Use that to set `fan1On`, `fan2On`, `fanOff`, and `airHigh`.
   - Note the highest plate temperature actually needed, then decide between the 50 °C and 40 °C switches.
   - Repeat on a cold night. Results from a warm shop won't show the real heat loss.
   - Measure zone current with a clamp meter, and do the XY-MOS voltage check in [WIRING.md §3](WIRING.md#3-heater-zone-4).
   - Replace the estimated defaults with measured ones: `plateCap`, `plateMax`, `maxRun`, `ahLimit`, `probeDiff`, `riseMin`, `riseWindow`, `offRise`, and `offWindow`.
4. **Full firmware:** control, then the web UI and API, then power history. The temperature log comes with control, so tuning data starts early.

## Decision: thermal switches

**Decided:** 2026-12-14. Changed to series wiring by the owner 2026-12-31.

**Decision:** two 50 °C normally-closed switches per plate, each screwed to the aluminum plate just beyond the end of a pad, with a thermal pad under it. The two are in series and feed both pads. The switches used are rated for 10 A, and each carries the whole zone's current, about 5 A. These replace the 80 °C switches planned earlier.

**Why on the plate:** the plate touches the batteries, so its temperature is the one to limit. **Why in series:** either switch getting hot cuts all the heat on that plate, and if one sticks closed the other still protects both pads. The first plan, one switch per pad, left half the heat on. The cost is that one switch failing open stops that zone.

| Switch | Trips at (typical ±5 °C) | Result |
| --- | --- | --- |
| 40 °C | 95–113 °F | Overlaps the normal range, which goes up to 105 °F, so it could cut the heat during a hard warm-up. Best protection, because it trips at or below the 113 °F charging limit. |
| **50 °C (chosen)** | 113–131 °F | Stays out of the way of normal control. A plate could pass 113 °F before it trips, but the "heater stuck on" alarm should sound well before that. |
| 80 °C | 167–185 °F | Too hot to protect a battery. |

**Revisit if:** testing shows the plates never need more than about 85 °F. Then fit the 40 °C switches and lower `plateCap` to 85 °F. These switches close again well below their trip point, often 10–20 °C lower, so a 40 °C switch that trips in normal use would leave its zone off for a long time.

**Limit:** a pad that peels off the plate can overheat while the plate, and so the switch, stays cool. Check that every pad is fully bonded before closing up the box.

## Decision: sensor buses

**Decided:** 2026-12-12.

**Decision:** two 1-wire buses, one per box, on the board's two existing sensor connectors. Box A uses the 4-sensor connector on GPIO 4, unchanged. Box B uses the single-sensor connector, with its data line separated from GPIO 4 and moved to GPIO 15, plus its own 4.7k pull-up. Inside each box some probes join at a common point, so each bus is partly a star.

**Why:**
- The original board has both connectors on one bus (the original firmware defines one bus, `MatTempsBus 4`, for all its sensors). Putting all 14 sensors on it, with star wiring and one pull-up, was judged too likely to drop out.
- Two buses of 7 halve the cable on each bus, and a damaged cable in one box can't take down the other box's sensors.
- Moving one data wire and adding one resistor is the least rework on a board that's already full.

**Why GPIO 15:**
- It's a startup-setting pin, but the ESP32 wants it high at startup, and the pull-up holds it there.
- If bus B is shorted low at startup, the ESP32 still boots normally; it only stops printing its startup messages.
- It toggles briefly during startup. The sensors treat that as a reset and ignore it.
- It's two pins from GPIO 4 on the header (GPIO 2 is between them), so the wire is short.

**Rejected:**
- **GPIO 2:** the DevKit's blue LED loads the line, and a pull-up holding GPIO 2 high at startup blocks USB flashing.
- **One shared bus on GPIO 4:** no rework, but all 14 sensors on one partly star bus, and one bad cable stops heating in both boxes. It stays available as a fallback: the firmware takes a list of bus pins, so only a setting changes.
- **GPIO 16, 17, or 32:** safe pins, but farther from GPIO 4 on the header. Use one of them instead if it's easier to reach on the board.

**Trade-offs that remain:**

| Trade-off | Handling |
| --- | --- |
| A short or cut in one box's sensor cable takes down that box's sensors, so its heating stops. Follow mode can't help, because both neighbors are out. | Fail safe: that box's zones turn off. The "whole bus lost" urgent alarm sounds, and the external watchdog sees it. The other box keeps running. |
| Some star wiring on each bus makes read errors more likely than a clean daisy chain. | The [sensor reading rules](#sensor-reading-rules) throw away bad reads, and a zone falls back or turns off only after 15–30 s with no good read. Per-sensor error counts show whether a bus is marginal. |
| Bus A's pull-up is on the board. | If bus A shows errors, add a second 4.7k from DQ to 3V3 in box A's junction (in parallel, it makes about 2.35k). See [WIRING.md §5](WIRING.md#5-temperature-sensors-two-1-wire-buses). |

## External watchdog (required before relying on the heater)

The buzzer can't sound if the controller loses power or dies. Before the heater is trusted unattended, an independent system must alert when the controller stops responding.

The plan is the future Raspberry Pi (separate repo), running Zabbix or Prometheus/Grafana:

- Poll `/api/status` or `/metrics` every minute.
- Alert to a phone when the controller doesn't respond for a few minutes.
- Alert when it reports an alert, so an unheard buzzer still reaches you. Alerts include whether they're silenced, so the Pi can skip those.
- Alert when it reboots unexpectedly (uptime drops).

This repo only provides the endpoints. The watchdog itself lives in the Pi project.

## Open items

Open work, including ideas for later, is in [TODO.md](../TODO.md).
