# Bring-up guide

How to check the wiring and record test data with the bring-up firmware. It reads the probes and the battery shunt, and switches outputs only when you type a command. It has no automatic heating, web page, or WiFi yet.

Wiring is in [WIRING.md](WIRING.md). The design is in [DESIGN.md](DESIGN.md).

## Load and connect

Run these from the PlatformIO terminal in VS Code. Close any other serial monitor first. Use the ESP32's own port, which may not be `COM4` on your computer.

```text
pio run -e esp32 -t upload --upload-port COM4
pio device monitor -p COM4
```

- Type `help` for the list of commands.
- Every output is off at startup, and after any restart.
- The **BOOT button turns everything off**.

## Before connecting the pads

1. **Remove the old loads from GPIO 13 and 23.** They used to drive the solar and charger relays.
2. Go through the checklist in [WIRING.md §9](WIRING.md#9-pre-power-checklist).
3. Leave the heater fuses F1A and F1B out until the probes are assigned.
4. Don't power the ESP32 from USB and the 12 V converter together unless you've confirmed that your board allows it.

## Step 1: find and assign the probes

1. Plug in one box's probes, then type `scan` and `temps`.
2. Pinch a probe, or warm it in your hand, and type `temps` again to see which number rose.
3. Assign it: `assign 0 p1`.

| Place | Meaning |
| --- | --- |
| `p1`–`p4` | Plate for zone 1–4 |
| `b1`–`b8` | Battery 1–8 |
| `airA`, `airB` | Box air |

- Assignments are saved and follow the probe's address, so moving its wire doesn't matter.
- Write the addresses in the worksheet in [WIRING.md §8](WIRING.md#8-zone-assignment-worksheet).

**Reading the `temps` table:**

| Column | Meaning |
| --- | --- |
| raw F | The last reading that arrived intact |
| used F | The smoothed value. `--` means the probe isn't trusted yet |
| no reply | The probe or bus was silent: loose wire, missing pull-up, or wrong pin |
| corrupt | Data arrived damaged: cable too long, too much star wiring, or a weak pull-up |
| jumps | Sudden changes held back until a second reading agreed |
| stale | Times the probe was silent long enough to lose trust |

"NO POWER WIRE" means the probe's red wire isn't connected.

**Pass:** leave it running for a few hours with everything connected. The error counts should stay at or near zero.

## Step 2: check the outputs

With the heater fuses still out:

1. `on fan1 10`, then `on fan2 10`. Each fan runs for 10 seconds.
2. `on buzzer 2`.
3. `on z1 30`, and check with a meter that the zone 1 module's TRIG pin goes to about 3.3 V, then back to 0. Repeat for the other zones.

A zone refuses to turn on until its plate probe is assigned and working.

## Step 3: heat one zone

Put in that box's heater fuse and stay with it.

1. `csv 10` prints a line of data every 10 seconds.
2. `on z1 600 90` heats zone 1 for up to 10 minutes, or until the plate reaches 90 °F.
3. Check that the **right** plate warms up. If it doesn't, type `off`. Either that plate's probe or its output is mixed up with another zone's.
4. Do the voltage check on the module ([WIRING.md §3](WIRING.md#3-heater-zone-4)) and measure the zone's current.

A zone turns itself off when:
- its time is up (2 hours at most);
- its plate reaches your limit, or 115 °F;
- a battery on that plate reaches 113 °F;
- its plate probe stops giving good readings for 15 seconds;
- the plate hasn't warmed 3 °F in 15 minutes.

Only one zone can run at a time.

## Step 4: record the test runs

To save everything to a file, run `pio device monitor -p COM4 -f log2file`. Data lines start with `csv,`, so they're easy to separate from the rest.

The runs to record are listed in the [bring-up plan](DESIGN.md#bring-up-plan). For the runaway test, power the zone directly. Don't use the firmware for it, since its own limits would turn the zone off first.

## Step 5: the battery shunt

This can wait until everything else works.

1. `shunt raw on` shows replies exactly as they arrive.
2. `shunt` shows the decoded values. Compare them with the Junctek's display.
3. If there's no reply, check the unit's address on its display, then try `shunt addr 2` or whichever it is. Then try swapping A and B.
4. Note which direction number shows while charging, and which while discharging.

## Put the original firmware back

A full copy of the flash was saved before the first upload. It's in `backup/`, which stays on this computer because flash copies can contain passwords. Restoring it also erases the saved probe assignments.

```text
pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32 --port COM4 write_flash 0 backup/esp32-original-2026-12-14.bin
```

The original firmware turns on every output briefly each time it starts.
