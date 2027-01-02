# To do

Open work for the battery box heater. Add items as they come up, and tick them once done. The design is in [docs/DESIGN.md](docs/DESIGN.md), and the checks before first power are in [docs/WIRING.md](docs/WIRING.md#9-pre-power-checklist).

## Decide with the owner
- [x] Where the heater gets battery charge and voltage: from the trailer power monitor over WiFi (decided 2026-12-27). The heater's own shunt reading was removed in 0.2.19
- [ ] Whether to keep the batteries warm all the time or let them cool at night (night heating). Answer it with the measurement under "Calibration and real testing"
- [x] Whether to fit the OLED screen. It's fitted, and since 0.2.27 shows the temperatures for 4 s and the address for 1 s

## Physical setup
- [ ] Work through the pre-power checklist in [docs/WIRING.md](docs/WIRING.md#9-pre-power-checklist)
- [ ] Confirm the old GPIO 13 output (an XY-MOS module) stays off during boot
- [x] See a thermal switch open at about 122 °F (50 °C), with the 12 V off, a heat gun on one switch and a meter across it. The ones used are rated for 10 A. None opened on 2026-12-31 with plate 2 at 116 °F, as expected Closed by the owner on 2027-01-01 without this being checked by test.
- [x] Check the lever block's printed rating covers about 19 A, and that its yellow and blue groups each have a path to negative Closed by the owner on 2027-01-01 without this being checked by test.
- [x] Keep the insulation's foil away from the thermal switch terminals, which are live whenever the heater fuse is in Closed by the owner on 2027-01-01 without this being checked by test.
- [x] Move the buzzer's positive from the fans' feed to fuse B, and fit the small inline fuses. See [WIRING.md](docs/WIRING.md) Not moved and no inline fuses fitted, by the owner's decision on 2027-01-01: see WIRING.md, section 1.
- [x] Find out why the fans turned slowly while off. Fan 1's output leaks, so all the fans are on fan 2 (2027-01-01). See [WIRING.md](docs/WIRING.md#4-fan-channel-2)
- [ ] Pull fan 1's signal plug and label its module as bad
- [ ] Confirm the Weize BMS charge cutoff temperature
- [ ] Check the chargers' and inverters' manuals for the air temperature where they start cutting output, and keep `fan2On` below the lowest one
- [ ] Choose the custom board's details: see "Still to decide" in [docs/BOARD.md](docs/BOARD.md)

## Calibration and real testing
- [ ] The trailer runs lower heating limits than the defaults, on purpose: start heating below 36 °F and stop at 38 °F (defaults 40 and 50), first plate temperature 60 °F and hottest plate target 90 °F (defaults 75 and 105). The owner chose them to save power: the coldest days usually have little sun, so the heater only keeps the batteries just above freezing. Keep these values unless testing shows they are too low
- [ ] First heating run in the trailer (2027-01-02, from 7:44 am). To make the heater run with the batteries at 50 to 51 °F, the limits were moved to 55 and 60 °F for the test and then put back to 36 and 38 °F. All four zones started within 20 s, each drew 4.26 A (17.1 A in all at 13.2 V), and the plates rose from about 55 to 60 °F in 2 min. Result after 2 hours (to 9:43 am), box air 43 °F, 11.0 Ah used: the eight batteries rose 2.0 °F on average (50.9 to 52.9 °F) and the coldest probe 1.2 °F. By zone: 1 +1.2, 2 +3.6, 3 +1.6, 4 +1.6 °F. Almost nothing moved while the plates were at 60 to 70 °F (first 40 min, 3 Ah). With the plates at 90 °F the batteries gained about 1.7 °F an hour for about 6.6 A on average. So `warmRate` (4 °F an hour) is too high for these plate settings: measured is 1 to 1.7. The plates were still at 90 °F when it stopped, so some heat was still on its way in. Still to find out: why zone 2 warms two to three times faster than the others (probe nearer the plate, or better contact). In the hour after the pads stopped, with no power used, the plates cooled from 91 to 67 °F and the batteries rose another 0.9 °F on average (to 53.8 °F, coldest probe 52.3 °F), then levelled off. Zone 2 peaked at 55.6 °F and fell back a little while the others kept rising, which suggests its probes sit nearer the plate. Whole run: 2.9 °F for 11.0 Ah, about 3.8 Ah for each °F
- [ ] Check which sensor plug goes where before calibrating. On 2026-12-27 the 8-probe string was on bus A (GPIO 4) and the 3-probe string on bus B (GPIO 15), the opposite of earlier. Temperatures stay right, because probes are tracked by their own IDs, but a cable warning could name the wrong box
- [x] Assign the probes to their places. All 14 are assigned. The eight battery probes were identified by warming each one by hand. On 2026-12-31 heating zones 2, 3 and 4 by themselves also warmed the probes held near each plate, and not the other zones'. 4-2 moved only 1.5 °F. 1-1 and 1-2 weren't close enough to plate 1 to show anything
- [ ] Calibrate the probes in place
- [ ] Check the probe offsets in warm water, about 100 °F. On 2026-12-30, nine probes were set to 32 °F in ice water. The recently bought ones read 5 to 6 °F low, although their serial numbers look genuine. With the offsets, all nine also agreed within 1 °F at room temperature
- [x] Test the probe ending 0035 (box A air) in ice water. It's the only one of the 14 with no offset tested Closed by the owner on 2027-01-01 without this being checked by test.
- [x] Heat each zone by itself (2026-12-31, room about 75 °F). Each zone's output was on for 10 min, except zone 2, which was stopped at 110 °F after about 7.6 min. Only the zone's own plate warmed each time

  | Zone | Batteries on it | Start | End of heating |
  | --- | --- | --- | --- |
  | 1 | Yes | 79.9 °F | 105.6 °F |
  | 2 | No | 84.0 °F | 110 °F |
  | 3 | No | 76.1 °F | 107.6 °F |
  | 4 | Yes | 75.3 °F | 104.6 °F |

- [x] The 115 °F plate shutoff and its alarm (zone 2, 2026-12-31). The current went to zero and the buzzer sounded
- [x] Zone resistance: 3.1 Ω on all four, saved in the settings
- [x] Connections under load: nothing felt hot after zone 1's 10 min run. Zones 2 to 4 not checked by hand
- [ ] Put the battery probes in their final places, at mid-height on the sides under the neoprene and away from the plate, before choosing Automatic. A probe lying near a plate reads the plate's heat: 2-1 rose 11 °F in 7.6 min with no battery there
- [ ] Heating under automatic control, on a cold night. The owner's settings to try first: heat from 36 to 38 °F, plates from 60 up to 90 °F, and the staying-cold alert at 33 °F. If a zone can't keep up, raise the 90 °F limit first
- [x] The buzzer (2026-12-31)
- [ ] The fans, running under automatic control
- [ ] Measure what heating costs on cold nights. With night heating off (the default), record a few cold nights of the heater's Ah per day (Power page or Zabbix) next to the solar monitor's daily production. If heating is small next to the solar, leave night heating off for good. If it's large, try night heating and compare
- [ ] Falling back to the previous WiFi network. Only checked in unit tests: the test networks wouldn't let the heater join
- [ ] Check the WiFi signal from the router's side once the heater is installed in the trailer. The batteries and metal around it could weaken it. On the bench it was -51 to -69 dBm on the 12 V converter
- [x] Weak WiFi: confirm the fix in 0.2.22 on the 12 V converter, with the sensors and screen connected and USB unplugged (2026-12-27)
  - Cause: the ESP32's own power correction slowly turned its transmitter down by 30 to 40 dB, then jumped back ([Espressif issue 19621](https://github.com/espressif/esp-idf/issues/19621)). 0.2.22 limits transmit power to 8.5 dBm
  - On a USB charger, the router heard it at a steady -59 to -62 dBm for 50 minutes with everything connected. Before, it slid from -42 to -73 dBm in about 7 minutes
  - On the 12 V converter, it held -66 to -69 dBm for 50 minutes with no fade and about 3% packet loss. After later restarts on the same converter it was -51 to -55 dBm. Why that first run was weaker isn't known
  - Overnight on the converter (2026-12-28), it ran over 8 hours with no restart and no lost connection logged. The router heard it at -54 dBm at the start and -54 to -55 dBm in the morning, with 2% packet loss
  - A firmware update over WiFi works end to end (2026-12-27)
  - If it fades again, try an ESP32 with an external antenna (ESP32-WROOM-32U)

## Firmware
- [x] Fix the crash from running out of memory (0.2.23, installed 2026-12-30). What was tested is in [LESSONS.md](docs/LESSONS.md)
- [x] Notice WiFi that's connected but carries no traffic, and make the new-firmware check need real traffic (0.2.24, installed 2026-12-30). With WiFi jammed on purpose, turning it off and on brought it back in 3 s, with no restart
- [ ] The next step, restarting the controller when that doesn't help, is only unit-tested. The jam cleared before it was needed
- [x] Find why 0.2.25 hung on 2026-12-31 (fixed in 0.2.26, installed 2026-12-31): a deadlock in the old web server library. See [LESSONS.md](docs/LESSONS.md)
- [ ] Find what crashed 0.2.25 twice in the first seconds of a request flood on 2026-12-31. The later hang overwrote the records. 0.2.26 didn't crash in the same flood
- [x] Install the same web server library on the power monitor (its 0.1.12, installed 2026-12-31). The solar monitor uses the built-in WebServer, so it isn't affected
- [ ] Find a crash seen once on 2026-12-27, right after first-time setup from the setup page ("Started 0.2.20: CRASH"). Repeating the same steps with the USB console recording didn't crash, and four restores didn't either. If it happens again, record the USB console to get the backtrace
- [x] Connect to the power monitor and solar monitor over WiFi, display only (0.2.20). Addresses are on the System page
- [x] Check the connection once both monitors are on the trailer WiFi. Both answer (2026-12-27)
- [ ] Use the power monitor's battery voltage and charge, once its real shunt readings are checked:
  - Feed the low-voltage (`lowVolts`) and low-charge (`minSoc`) stops, and the power estimate's voltage
  - A missing or stale reading skips those stops, as now, so a WiFi outage stays harmless
- [ ] Consider reading the EPEVER solar monitor too, as an override: if the batteries are cold and heating stopped for a drain limit, but the panels are producing well, heat anyway. Otherwise a bank that's both cold and low may never charge again, because the BMS won't accept a charge until the batteries warm up. Decide what "producing well" means, and whether the heaters can run from the panels while the BMS is blocking charge
- [ ] Reject a reused login code. The web server doesn't check Digest nonces, so someone on the same network could resend a captured login
- [x] A new device password reaches PlatformIO updates at once: changing it restarts the controller. Reviewed and installed, but not tested by changing the password on the board (the owner keeps it as it is)
- [ ] Match the setup network's wording to the other trailer boards, once the WiFi fallback work for them settles it
- [ ] Name batteries by zone and position (1-1, 1-2, up to 4-2) instead of 1 to 8. The heater's web pages and alerts are done (0.2.25, installed 2026-12-31). The stored place names stay `b1` to `b8`, so saved assignments, backups and monitoring history still work. Still to rename: the Pi and Zabbix dashboards

## Optional, later
- [ ] Compare the plates with each other. While both zones in a box are heating, compare how far each plate is above its own batteries and how long its pads were on. This could find a loose plate probe in warm air, which the falling check misses, and one dead pad out of two. Two plates can disagree without showing which is wrong, so use the other box as a tiebreaker. Warn only at first. Collect a few cold nights of logs from all four zones before setting limits
