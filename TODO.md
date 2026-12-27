# To do

Open work for the battery box heater. Add items as they come up, and tick them once done. The design is in [docs/DESIGN.md](docs/DESIGN.md), and the checks before first power are in [docs/WIRING.md](docs/WIRING.md#9-pre-power-checklist).

## Decide with the owner
- [ ] Where the heater gets battery charge and voltage. The design reads the Junctek shunt itself over RS-485 (GPIO 16 and 17). The trailer network plan has it read them from the trailer power monitor over WiFi instead. Either way, heating must stay safe without WiFi
- [ ] Whether to fit the OLED screen. The board LED now shows the BOOT button reset steps without it

## Physical setup
- [ ] Work through the pre-power checklist in [docs/WIRING.md](docs/WIRING.md#9-pre-power-checklist)
- [ ] Confirm the old GPIO 13 output (an XY-MOS module) stays off during boot
- [ ] Confirm the switches on the plates are the 50 °C ones, are normally closed, and are rated for at least 5 A
- [ ] Confirm the Weize BMS charge cutoff temperature
- [ ] Check the chargers' and inverters' manuals for the air temperature where they start cutting output, and keep `fan2On` below the lowest one
- [ ] Confirm with a meter whether the Junctek's Link port and display port share the same A and B wires inside the module
- [ ] Choose the custom board's details: see "Still to decide" in [docs/BOARD.md](docs/BOARD.md)

## Calibration and real testing
- [ ] Calibrate the probes in place
- [ ] Heating under automatic control, on a cold night
- [ ] The fans and the buzzer
- [ ] The battery shunt link, on the real wiring
- [ ] Falling back to the previous WiFi network. Only checked in unit tests: the test networks wouldn't let the heater join
- [ ] Weak WiFi: the transmit signal fades and recovers. On the trailer network it has read both −42 dBm and about −80 dBm, depending on which access point it joined. Watch it once the board is mounted

## Firmware
- [ ] Reject a reused login code. The web server doesn't check Digest nonces, so someone on the same network could resend a captured login
- [ ] Apply a new device password to PlatformIO updates without a restart (ArduinoOTA takes its password only once, at start)
- [ ] Match the setup network's wording to the other trailer boards, once the WiFi fallback work for them settles it

## Optional, later
- [ ] Compare the plates with each other. While both zones in a box are heating, compare how far each plate is above its own batteries and how long its pads were on. This could find a loose plate probe in warm air, which the falling check misses, and one dead pad out of two. Two plates can disagree without showing which is wrong, so use the other box as a tiebreaker. Warn only at first. Collect a few cold nights of logs from all four zones before setting limits
