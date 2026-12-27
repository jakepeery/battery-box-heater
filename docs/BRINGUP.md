# Bring-up guide

How to check the wiring and record test data. Everything can be done from the web page or from the serial console. Leave the mode on **All off** until you've finished step 3: the controller then switches outputs only when you ask it to.

Wiring is in [WIRING.md](WIRING.md). The design is in [DESIGN.md](DESIGN.md).

## Load and connect

Run these from the PlatformIO terminal in VS Code. Close any other serial monitor first. Use the ESP32's own port, which may not be `COM4` on your computer.

```text
pio run -e esp32 -t upload --upload-port COM4
pio run -e esp32 -t uploadfs --upload-port COM4
pio device monitor -p COM4
```

The second line installs the web pages. Later updates can go through the web page's System page instead: `firmware.bin` and `littlefs.bin` from `.pio/build/esp32/`. Install `littlefs.bin` first, then `firmware.bin`. A new firmware is on trial for its first few minutes: if it can't reach WiFi and answer web requests, the controller goes back to the previous firmware by itself. See [Firmware rollback](DESIGN.md#firmware-rollback).

**Updating over WiFi from PlatformIO.** Copy `include/secrets.example.h` to `include/secrets.h` and put the heater's device password in it (the one set at first-time setup). Only the PC uses it; the firmware has no password built in. Then, with the computer on the same WiFi as the controller:

```text
pio run -e ota -t upload
pio run -e ota -t uploadfs
```

- On the controller's own network, add `--upload-port 192.168.4.1`.
- Every output turns off during an update, then the controller restarts.
- The controller connects back to the computer, so Windows may ask to let Python through the firewall. Allow it on the network you're using.

- Type `help` for the list of commands.
- A new controller starts in All off, and every test ends at a restart.
- The **BOOT button stops every test** and silences active alerts. In Automatic, heating and fans carry on by themselves.

## Set the WiFi password first

Nothing turns on until this is done, including commands typed on the serial console.

1. Join the open WiFi network `battery_heater`.
2. Open `http://192.168.4.1`. Pick the trailer's WiFi and enter its password, then make up a different password for `battery_heater`.
3. Open `http://batteryheater.local` on the trailer's WiFi. If it isn't there, join `battery_heater` with the new password and open `http://192.168.4.1`.

## Before connecting the pads

1. **Remove the old loads from GPIO 13 and 23.** They used to drive the solar and charger relays.
2. Go through the checklist in [WIRING.md §9](WIRING.md#9-pre-power-checklist).
3. Leave the heater fuses F1A and F1B out until the probes are assigned.
4. Don't power the ESP32 from USB and the 12 V converter together unless you've confirmed that your board allows it.

## Step 1: find and assign the probes

On the web page, open **Probes**, hold one probe in your hand, and wait for it to be marked as the one warming fastest. Then choose where it belongs. From the serial console:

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

With the heater fuses still out, use the **Test** page or these commands:

1. `on fan1 10`, then `on fan2 10`. Each fan runs for 10 seconds.
2. `on buzzer 2`.
3. `on z1 30`, and check with a meter that the zone 1 module's TRIG pin goes to about 3.3 V, then back to 0. Repeat for the other zones.

A zone refuses to turn on until its plate probe is assigned and working.

## Step 3: heat one zone

Put in that box's heater fuse and stay with it.

The temperatures are also logged once a minute and can be downloaded from the **Temps** page, once the controller knows the time. Opening the web page sets it.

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

When every zone warms the right plate, choose **Automatic** on the Home page. Stay nearby for its first full run.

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

## Set up a board over USB

For a new or replacement ESP32. It sets the controller's own WiFi password, joins your WiFi, and restores a settings backup, without a phone. Load the firmware and web pages first. All outputs must be off.

```text
& "$HOME/.platformio/penv/Scripts/python.exe" scripts/setup_board.py --port COM4 --backup backup/settings.json --network "MyWiFi"
```

- It asks for the passwords and doesn't show them as you type. Leave one blank to keep what the board has.
- `--save <file>` downloads a backup from a running controller first, for example `--save backup/settings.json --from 192.168.1.50`. Backups don't contain passwords.
- Leave out `--backup` or `--network` to skip that part.
- Nothing is changed if the data arrives damaged or the backup can't be used.
- The mode isn't in the backup, so a new board stays at All off until you choose Automatic.

Anyone who can plug into the board's USB port can do this too, which is also how to recover from a forgotten password. Changes on the web page ask for the device password, with user name `admin`.

**Forgotten password, nothing erased:** in the serial console (`pio device monitor -p COM4`), type `password`, then the new one twice. It isn't shown.

**Factory reset:** from the System page (needs the password), with the BOOT button, or by typing `factory-reset` and then `ERASE` in the serial console. See [Factory reset](DESIGN.md#factory-reset).

## Put the original firmware back

A full copy of the flash was saved before the first upload. It's in `backup/`, which stays on this computer because flash copies can contain passwords. Restoring it also erases the saved probe assignments.

```text
pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32 --port COM4 write_flash 0 backup/esp32-original-2026-12-14.bin
```

The original firmware turns on every output briefly each time it starts.
