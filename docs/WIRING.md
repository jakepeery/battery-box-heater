# Wiring reference

The wiring for the battery bench temperature controller. One controller serves two boxes: box A holds batteries 1-1 to 2-2 and box B holds batteries 3-1 to 4-2. Each box has 2 aluminum plates with 2 batteries on each, and each plate is one heated zone. A battery's name is its zone, then its position on the plate. One pair of fans serves the whole bench. The design and control logic are in [DESIGN.md](DESIGN.md).

Status: wiring for the rebuilt firmware. Items marked **VERIFY** must be checked on the real hardware before power is applied.

## 1. Power distribution

### Where it connects in the trailer system

The trailer's DC system (from the owner's solar project schematic):

- **Positive side:** each battery connects to the main positive bus bar through an 80 A fuse. Branches leave that bus bar through their own fuses: the 3000 W inverter (300 A), the 700 W inverter (80 A), and the **12 VDC fuse box (80 A)**.
- **Negative side:** the battery negative bus bar runs through the **state-of-charge shunt (Junctek KG-F)** to a junction. From there, the **outgoing shunt** goes to the **Loads negative bus bar**, and the **incoming shunt** goes to the **Solar/Charge negative bus bar**.

The heater system is a 12 V load, so:

- **Positive:** take its feeds from the 12 VDC fuse box, as two new fused circuits, **fuse A** and **fuse B**, 15 A each.
- **Negative:** return all of it to the **Loads negative bus bar**, or to the fuse box's negative bus if that returns there.

```text
 12 VDC FUSE BOX (fed by the 80 A fuse from the main + bus bar)
        │
        ├──[ FUSE A 15 A ]── 14 AWG ─┬──► BOX A, split to Z1 and Z2                 (§3)
        │                            └──[ inline 3 A ]── 18 AWG ──► FAN 1 +, FAN 2 +  (§4)
        │
        └──[ FUSE B 15 A ]── 14 AWG ─┬──► BOX B, split to Z3 and Z4                 (§3)
                                     └──[ inline 1 A ]── 20 AWG ─┬──► BUZZER +        (§4)
                                                                 └──► BUCK IN+
                                          BUCK OUT+ (5.0 V) ──► ESP32 VIN
                                          BUCK OUT− ──────────► ESP32 GND

 LOADS NEGATIVE BUS BAR (outgoing shunt → state-of-charge shunt → batteries)
        │
        └──── 10 AWG ────► NEGATIVE BAR on the controller plate                     (§2)
                              ├── 16 AWG ──► VIN− of Z1
                              ├── 16 AWG ──► VIN− of Z2
                              ├── 16 AWG ──► VIN− of Z3
                              ├── 16 AWG ──► VIN− of Z4
                              ├── 18 AWG ──► VIN− of FAN1, FAN2, BUZZER (daisy-chained)
                              └── 20 AWG ──► BUCK IN−
```

- **One heater fuse per box.** Each box's 2 zones (4 pads) draw 7.7 to 9.4 A. A short in one box blows only that box's fuse, and the other box's fuse stays good.
- **Fuse A also feeds the fans, and fuse B the buzzer and the controller** (owner's decision, 2026-12-31). Each fuse carries under 10 A at most.
  - **If fuse A blows,** box A's heaters and the fans stop. The controller is still running, so it can notice that the plates aren't warming and sound the buzzer. That's why the buzzer isn't on fuse A with the fans.
  - **If fuse B blows,** the controller and buzzer lose power, and all heating stops, box A included, because the modules stay off without a signal. Nothing here can sound an alarm then, so rely on outside monitoring noticing that the heater is offline.
- **As built (owner, 2027-01-01), which differs from the plan above:** fuse A feeds everything for box A, and fuse B feeds only box B's heaters. The negatives return through whichever ground terminals were free, so a wire's ground position doesn't show which fuse feeds it. Not yet confirmed with the owner: that the controller, fans and buzzer are on fuse A too. If so, a blown fuse A stops all heating and the buzzer with it, and a blown fuse B stops only box B's heat while the controller can still alarm. Redraw the diagrams in this file once that's confirmed.
- **Small inline fuses protect the thin wires.** A 15 A fuse doesn't protect them. Put each one right where the thin wire leaves the 14 AWG. Check the buzzer's rated current, and use 2 A for that branch if it's more than about 0.5 A.

Notes:

- **Return every negative to the Loads negative bus bar.** The wrong bus bar breaks the shunt readings:
  - **Battery negative bus bar:** the current skips all three shunts, so the state-of-charge reading slowly drifts away from the real charge.
  - **Solar/Charge negative bus bar:** the incoming shunt counts the heaters as negative charging, which corrupts the incoming and outgoing totals.
- **Check the fuse box's 80 A feed has room.** The heaters add up to 18.7 A (all zones on at 14.5 V), and the fans, buzzer and controller a little more, on top of the existing 12 V loads: LEDs, vent fans, and devices.
- **Fuse at the source end.** Fuses A and B are fuse-box circuits. If the fuse box has no free slots, use inline fuses as close to the fuse box as practical.
- **Heater current,** from the 3.1 Ω measured on every zone:

  | | At 12.0 V | At 14.5 V |
  | --- | --- | --- |
  | One zone (2 pads) | 3.9 A, 46 W | 4.7 A, 68 W |
  | One box (2 zones) | 7.7 A, 93 W | 9.4 A, 136 W |
  | All 4 zones | 15.5 A, 186 W | 18.7 A, 271 W |

- **Pads run above their 12 V rating.** The bus reaches about 14.5 V while charging. At that voltage a zone makes about 68 W, or 34 W from each 25 W pad. The firmware's plate-temperature control and the thermal switches limit how hot the pads get, so this is expected.
- **Heater positives skip the controller.** The module's `VIN+` and `OUT+` are tied together and it switches only the negative side, so each box's positive goes straight from the fuse to the box and splits there to its two zones. The only 12 V positive on the controller plate is the buck's.
- **Set the buck output before connecting the ESP32.** Adjust it to 5.0 V with a meter.
- **USB and VIN together:** avoid powering the ESP32 from USB and VIN at the same time unless you've confirmed your DevKit has a diode protecting the USB port. **VERIFY**.

## 2. Common ground (important)

The XY-MOS module has no optocoupler. Its control `GND` pin, `VIN−`, and the ESP32 ground are all the same node.

```text
 ESP32 GND ── JST GND ──┐
                        ├── module VIN− ══(short heavy wire)══ NEGATIVE BAR ══(10 AWG)══ LOADS −
                        │
                (thin control wire: signal return only)
```

**Every zone module's `VIN−` must have its own short 16 AWG wire to the negative bar.** If one is missing or loose, its pad current (about 5 A) returns through the thin JST ground wire and the ESP32 board. That will burn the wire or reset the ESP32.

**Use one bar and one wire to the Loads negative bus, not a separate long negative for each box.** The modules' grounds are also joined through the thin JST wires. With two long negatives, part of one box's heater current would return through the JST wires and the ESP32 board to the other box's wire.

**The 10 AWG wire carries everything.** If it comes loose, all heating stops and the controller loses its normal ground. Current could then return through anything else that grounds the ESP32, such as a USB cable. Crimp ring terminals on both ends, tighten them well, and secure the wire so it can't be pulled.

### Layout on the controller plate

As built (2026-12-31, before the power wires were fitted):

![The controller plate with its eight modules labeled](controller-plate.jpg)

With the power wires fitted, the same day:

![The controller panel with its power wires, lever connectors and probe wiring](controller-wired.jpg)

![Close-up of the eight modules with their signal and power wires](modules-wired.jpg)

Each module was confirmed by switching its output on by itself (§7 lists the pins). Seen as in the photo, with the ESP32 at the top:

| Row | Left | | | Right |
| --- | --- | --- | --- | --- |
| Top | Spare | Fan 2 | Zone 4 (H4) | Zone 2 (H2) |
| Bottom | Buzzer | Fan 1 | Zone 3 (H3) | Zone 1 (H1) |

The two probe connectors at the top right are marked with their zones: 3 and 4 (box B) on the left, 1 and 2 (box A) on the right.

The planned layout, for the negative bar and the power wires:

![Power layout on the controller plate](power-layout.png)

The plate and boards stay where they are. The drawing is to scale, turned so the module screw terminals point up. The `VIN−` and `OUT−` sides may be swapped; check the module labels. Fan and buzzer output wires aren't shown.

- **Negative bar:** in the empty area above the buck converter, about 73 × 65 mm. It needs at least 7 positions: the 10 AWG wire, four zones, the fans and buzzer (daisy-chained, 18 AWG), and the buck.
- **Zones** use the four modules on the right in the photo, below the ESP32. Fans, buzzer, and spare use the other four. This differs from the drawing, which has the zones at the open end nearest the bar, so plan the zones' `VIN−` wires to the bar for that extra length. The modules are identical, so only the signal plugs decide which is which.
- **Power wires** enter at the end away from the ESP32. Probe, display, and signal wires stay at the ESP32's end.
- **Signal leads:** shorten them and run them down the gap beside the ESP32 board.

## 3. Heater zone (×4)

Each zone is one plate on one XY-MOS module. It has two 50 °C thermal switches in series, then 2 pads in parallel. Either switch opening turns off both pads. Why: [DESIGN.md, Decision: thermal switches](DESIGN.md#decision-thermal-switches).

```text
 FUSE A or B ───► SWITCH a ──► SWITCH b ──┬──► PAD a ──┐
 (split per zone                          │            │
  in the battery box)                     └──► PAD b ──┤
                                                       │ zone return
                  ┌──── XY-MOS (Zn) ────┐              │
                  │ OUT−  (connects to  │◄─────────────┘
                  │        VIN− when ON)│
 NEGATIVE BAR ───►│ VIN−                │
 ESP32 GPIO ─────►│ TRIG/PWM  (J1)      │
 ESP32 GND ──────►│ GND       (J1)      │     VIN+ and OUT+: leave empty
                  └─────────────────────┘
```

Plate 2 during assembly, seen from the underside. The two switches are at the top, in series, each at the end of a pad. The yellow cover between the pads holds the plate probe and the wires. The return wire wasn't connected yet:

![Underside of plate 2 with two heater pads, two thermal switches in series and the probe cover](heater-plate.jpg)

- **The pads and thermal switches are live at 12 V even when the zone is off,** because the module only opens the negative side. Pull that box's fuse (A or B) before working on its plates. Turning the zone off isn't enough. Pulling fuse B also shuts down the controller.
- **Keep the zone return wire (pads to `OUT−`) from touching ground.** If it does, the pads heat and the controller can't stop them; only the thermal switches limit them. Use loom or a grommet wherever it passes an edge.
- **VERIFY** before wiring: with the power off, `VIN+` to `OUT+` reads about 0 Ω. Then run one zone with nothing on `VIN+` before wiring the rest. If the module doesn't work that way, feed its `VIN+` from the heater positive too.
- **Use only the two `−` screws, and go by the labels on the module** (`IN−` and `OUT−` on the ones used here, called `VIN−` and `OUT−` in this document). The negative bar goes to `IN−` and the pads go to `OUT−`.
  - **Both wires on the `+` screws:** the pads are always on, whatever the software says. `IN+` and `OUT+` are joined inside the module, so nothing switches them. This happened on 2026-12-31: two plates started heating as soon as the 12 V came on, with every output off.
  - **`IN−` and `OUT−` swapped:** the pads also stay on, through the diode inside the MOSFETs.
  - Testing the outputs with no pads connected doesn't catch either one. The module's LED still works.
- **Check each module with a meter before connecting its pads,** with the power off, USB unplugged and both power wires off the module:
  - `IN−` beeps to the signal plug's `GND` pin.
  - In diode test, red on `IN−` and black on `OUT−` reads about 0.4 to 0.7. With the leads swapped it reads OL, though it may take a moment to settle.
- **Thermal switches (50 °C, two per zone, in series):** each one carries the whole zone's current, about 5 A at 14.4 V. Use switches rated for 10 A. Screw each one to the plate just beyond the end of its pad, metal face down on a thermal pad. Peel the liner off both sides of the thermal pad first.
- **Screws:** they must not stick up through the battery side of the plate, where they could wear into a battery case.
- **Terminals:** use insulated female spade connectors. A bare terminal is live at 12 V and sits close to the plate. Check that the terminals clear the foam when the plate is on its ledge, and cut a pocket in the foam if they don't.
- **VERIFY** every switch before fitting it. KSD301s come in normally-open and normally-closed versions that look the same. At room temperature a normally-closed one reads near 0 Ω. Also check the temperature marked on the case, because 50 °C and 80 °C ones look alike.
- Module `OUT−` to the point where the two pads join, and `VIN−` to the negative bar: 16 AWG (about 5 A at 14.4 V).
- Fused positive to the first switch, between the switches, and on to the pad split: 18 AWG or thicker (about 5 A). The 15 A fuse protects this wire, so don't go thinner than 18 AWG anywhere in the zone.
- The switches sit at the opposite end of the pads from the pad leads. Route the wires beside the pads, not over them.
- Each pad lead after the split: 18 AWG (about 2.5 A).
- Make the splits with solder and heat-shrink or lever connectors, not twist-and-tape.
- **VERIFY** at commissioning: with a zone on and both pads connected, measure DC volts from the module's `OUT−` to `VIN−`. Under 0.1 V is good. From 0.1 to 0.25 V, recheck after 10 minutes. Over 0.25 V means it isn't switching fully on, so use two modules for that zone, one per pad, driven by the same GPIO.
- Control wire (JST): any small gauge.

### Protecting the foam

A compartment before its plate goes in. The plate rests on the wood ledge, and the foil-faced insulation is cut out under each pad:

![Battery compartment with foil-faced insulation cut out under the two pads](battery-compartment.jpg)

One battery box during assembly, with a pair of batteries in one compartment and the probe connector board on the end:

![Battery box with two batteries in one compartment and the probe board on the end](battery-box.jpg)

The bottom foam is 1" pink XPS, which softens at around 165 °F.

- Keep an air gap between the pads and the foam, about 1/4" or more. Don't let a pad press into it.
- Cover the foam under the pads with aluminum foil tape. It spreads the heat if a pad sags or peels. Keep the foil clear of the switch terminals.

## 4. Fan channel (×2)

```text
 FUSE A, inline 3 A ────────────────────────► Fan red (+)

                  ┌──── XY-MOS (FANn) ───┐
 NEGATIVE BAR ───►│ VIN−            OUT− │◄─── Fan black (−)
 ESP32 GPIO ─────►│ TRIG/PWM             │
 ESP32 GND ──────►│ GND                  │     VIN+ and OUT+: leave empty
                  └──────────────────────┘
```

- The 2-wire fans for the whole bench are on/off only.
- **All the fans run from fan 2 (GPIO 18) since 2027-01-01.** Fan 1's output leaks: with GPIO 19 off, the fans on it kept turning slowly, with 7.7 V measured. Moved to fan 2's module, they stop fully when it's off. So the fault is in fan 1's module or its signal plug, which one wasn't checked. Leave fan 1's `OUT−` empty and its signal plug out, and don't reuse that module as a spare.
- Settings that go with this: `fan2On` 88 °F, `fan1Amps` 0, `fan2Amps` 0.28 (the increase the battery monitor showed).
- Fan wire: 22 AWG is fine (about 0.2–0.5 A each). Record each fan's rated current from its label; the power estimate uses it.
- The stand-alone temperature relay that runs the fans today is removed. The fans move to the controller.

### Buzzer

The buzzer uses the existing output on GPIO 13, which used to drive the solar relay. Feed it from fuse B, through the same 1 A inline fuse as the controller.

It's an XY-MOS module like the others, so wire it the same way as a fan:

```text
 FUSE B, inline 1 A ────────────────────────► Buzzer (+)

                  ┌──── XY-MOS (BUZ) ────┐
 NEGATIVE BAR ───►│ VIN−            OUT− │◄─── Buzzer (−)
 ESP32 GPIO 13 ──►│ TRIG/PWM             │
 ESP32 GND ──────►│ GND                  │     VIN+ and OUT+: leave empty
                  └──────────────────────┘
```

- **VERIFY:** HIGH turns the output on (the original firmware used HIGH = on), and it stays off while the ESP32 boots.
- Use a 12 V **active** buzzer. It beeps on DC alone, so the firmware only switches it on and off.
- The buzzer is polarized: red or the `+` mark goes to positive.
- Mount it where you'll hear it. Inside a closed bench it will sound much quieter.
- The charger relay output on GPIO 23 stays connected as a spare.

## 5. Temperature sensors (two 1-wire buses)

One bus per box, on the board's two existing sensor connectors. Box A stays on GPIO 4. Box B's connector moves to GPIO 15. Why: [DESIGN.md, Decision: sensor buses](DESIGN.md#decision-sensor-buses).

### Bus wiring

```text
                     CONTROLLER BOARD
 ESP32 3V3 ──┬─────────────────────────┬──────────────┬───────────────────┐
             │                         │              │                   │
           [4.7k] existing             │            [4.7k] NEW            │
             │                  ┌──────┴───────┐      │           ┌───────┴──────┐
 GPIO 4  ────┴──────────────────┤ 4-sensor     │      │           │ single-sensor│
                                │ connector    │      │           │ connector    │
 GPIO 15 ───────────────────────┼──────────────┼──────┴───────────┤ (DQ moved    │
                                │              │                  │  off GPIO 4) │
 ESP32 GND ─────────────────────┤ GND          ├──────────────────┤ GND          │
                                └──────┬───────┘                  └──────┬───────┘
                                       │                                 │
                              BUS A: box A cable                BUS B: box B cable
                                       │                                 │
                               junction in box A                 junction in box B
                             (4 battery, 2 plate,              (4 battery, 2 plate,
                                   1 air)                            1 air)
```

**Board change:**
1. Find where the single-sensor connector's DQ joins GPIO 4 and break that link. Check with a meter that the two connectors' DQ pins no longer have continuity.
2. Run a wire from the single-sensor connector's DQ to GPIO 15 (D15, two pins from D4 on the header, with D2 between them).
3. Fit a 4.7k resistor from that DQ to 3V3. If there's no room on the board, put it in box B's junction box, from DQ to VDD.

- Power every sensor from 3V3 (3-wire, powered mode). Don't use parasite power.
- 7 sensors per bus is well within 1-Wire's device limit. Cable length and star wiring, not sensor count, are what make a bus unreliable.

### Keeping a partly star bus reliable

- **One cable per box from the board to a junction in that box.** Put the junction near the middle of the box's batteries.
- **Short probe leads.** Cut each probe's lead so it just reaches the junction. Aim for 0.5–1 m, and keep the total cable on each bus under about 10 m.
- **Don't extend probe leads past 1 m.** If a probe is far from the junction, move the junction or add a second junction on the same box cable instead.
- **Good joints.** Solder and heat-shrink, or lever connectors in a small junction box. Twist-and-tape joints corrode and cause intermittent faults.
- **If errors show up** (rising error counts on the Probes page): add a second 4.7k from DQ to VDD inside that box's junction box. In parallel with the first it makes about 2.35k, which drives a longer bus better.

### Steel probe wire colors

Typical colors are red = VDD, black = GND, yellow (or white) = DQ. **VERIFY** each probe before connecting.

### Sensor mounting

| Sensor | Mounting |
| --- | --- |
| Plate | Probe on the plate's underside, midway between the two pads, on a thermal pad and held with Kapton tape. Tape the cable down too, so a tug doesn't pull the probe loose. |
| Battery | Probe flat against the case side wall at mid-height, away from the terminals and well above the aluminum plate. The 1/4" neoprene holds it in place and cuts it off from the air. A steel probe is about as thick as the neoprene, so cut a shallow slot for it to avoid a pressure point on the case. On each plate, use the left battery's left side and the right battery's right side. |
| Box air | In free air, high up and on the side nearest the chargers and inverters, not touching a battery, a wall, or the equipment. It runs the fans. |

## 6. OLED (SSD1306, I2C 0x3C)

| OLED pin | ESP32 |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SCL | GPIO 22 |
| SDA | GPIO 21 |

This module's header order is **SDA, SCL, GND, VCC**. Many other SSD1306 modules use VCC, GND, SCL, SDA, so check the board labels before swapping in a different display.

## 7. ESP32 pin map

```text
              ESP32 DevKit V1 (30-pin), USB at the left
   ┌────────────────────────────────────────────────────────────────────────────┐
   │ VIN  GND  D13  D12  D14  D27  D26  D25  D33  D32  D35  D34  VN   VP   EN   │
   │ 5V   gnd  BUZ  --   free Z1   Z2   Z3   Z4   free free free free free --   │
   │                                                                            │
   │ 3V3  GND  D15  D2   D4   RX2  TX2  D5   D18  D19  D21  RX0  TX0  D22  D23  │
   │ 3V3  gnd  1W-B LED  1W-A free free --   FAN2 FAN1 SDA  --   --   SCL  spare│
   └────────────────────────────────────────────────────────────────────────────┘
   1W-A = 1-wire bus A (box A)   1W-B = 1-wire bus B (box B)   RX2 = GPIO 16   TX2 = GPIO 17
   LED = the DevKit's own LED   VN = GPIO 39   VP = GPIO 36
```

| Function | GPIO | Board label | Notes |
| --- | --- | --- | --- |
| Zone 1 (box A) | 27 | D27 | Existing (was heater 1) |
| Zone 2 (box A) | 26 | D26 | Existing (was heater 2) |
| Zone 3 (box B) | 25 | D25 | Existing (was heater 3) |
| Zone 4 (box B) | 33 | D33 | Existing (was heater 4) |
| Fan 1 | 19 | D19 | Existing. Not used, its output leaks (§4) |
| Fan 2 | 18 | D18 | Existing. Runs all the fans |
| Buzzer | 13 | D13 | Existing (was solar relay) |
| Spare output | 23 | D23 | Existing (was charger relay) |
| 1-wire bus A (box A) | 4 | D4 | Existing 4-sensor connector |
| 1-wire bus B (box B) | 15 | D15 | Existing single-sensor connector, moved off GPIO 4, plus a 4.7k pull-up. Startup-setting pin, safe here (see the decision link in §5). |
| OLED SDA | 21 | D21 | Existing |
| OLED SCL | 22 | D22 | Existing |
| Free | 16, 17, 32 | RX2, TX2, D32 | Usable as outputs (no connector on the board). 16 and 17 read the battery shunt before 0.2.19 |
| Free (avoid for outputs) | 14 | D14 | Pulses briefly at boot |
| Free (input only) | 34, 35, 36, 39 | D34, D35, VP, VN | Reserved for future sensing |
| Board LED | 2 | | The DevKit's own LED, used for the BOOT button's factory reset steps. Nothing else may be wired to it |
| Do not use | 0, 5, 12 | | Strapping pins (0 is the BOOT button) |
| Do not use | 1, 3 | TX0, RX0 | USB serial |
| Do not use | 6–11 | | Flash; not on the header |

## 8. Zone assignment worksheet

Fill this in as you install. Get the ROM addresses from the bring-up firmware's bus scan. The firmware maps sensors by ROM address, so this table is for reference and troubleshooting.

| Zone | Box / bus | GPIO | Batteries | Battery serials | Battery sensor ROMs | Plate sensor ROM | Switches fitted (a, b) | Pad a Ω | Pad b Ω | Zone Ω (both) | Zone A (measured) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | A / bus A | 27 | 1-1, 1-2 | | 28EED0DF000000E1, 28BECEDC00000099 | 285B96DC000000F0 | ☐ ☐ | | | 3.1 | |
| 2 | A / bus A | 26 | 2-1, 2-2 | | 28E460E0000000B3, 28AFBADF0000000F | 2855BBDF0000007F | ☐ ☐ | | | 3.1 | |
| 3 | B / bus B | 25 | 3-1, 3-2 | | 28722B79A20103C4, 286AC479A201038B | 2811C3DF00000085 | ☐ ☐ | | | | |
| 4 | B / bus B | 33 | 4-1, 4-2 | | 28176379A20003FF, 28F7EBE20000000D | 28B8B1DC00000029 | ☐ ☐ | | | 3.1 | |
| Air A | A / bus A | — | — | — | 2837B4DC00000035 | — | — | — | — | — | — |
| Air B | B / bus B | — | — | — | 2823A479A2010379 | — | — | — | — | — | — |

| Fan | GPIO | Rated current (label) |
| --- | --- | --- |
| Fan 1 | 19 | |
| Fan 2 | 18 | |

Measure each pad's cold resistance before connecting it. A 25 W pad at 12 V is about 5.8 Ω. Then measure the finished zone from its fused positive to its return wire, through both switches, with the fuse out:

| Zone reading | Meaning |
| --- | --- |
| About 2.9 to 3.2 Ω | Good: both switches closed and both pads connected |
| About 6 Ω | One pad isn't connected |
| OL (open) | A switch is open, or the shared wire is broken |
| Under about 2.5 Ω | Possible short. Don't power it |

## 9. Pre-power checklist

- [ ] Fuses A and B (15 A) fitted, and the inline fuses for the fans (3 A) and the buzzer and controller (1 A).
- [ ] Buzzer fed from fuse B, not with the fans.
- [ ] Every zone module `VIN−` has its own 16 AWG wire to the negative bar, and the fan and buzzer modules are chained to it (§2).
- [ ] 10 AWG wire from the negative bar to the Loads negative bus bar is tight at both ends and secured (§2).
- [ ] `VIN+` to `OUT+` reads about 0 Ω on the modules, and one zone tested with nothing on `VIN+` (§3).
- [ ] Negative bar on `IN−` and pads on `OUT−` at every module, checked with a meter, with nothing on the `+` screws (§3).
- [ ] With the 12 V on, every output off and no batteries on the plates, no plate warms over 5 minutes (§3).
- [ ] Zone return wires protected wherever they pass an edge, with no continuity to ground while the zone is off (§3).
- [ ] The negative bar returns to the Loads negative bus bar (not the battery or Solar/Charge bus bar).
- [ ] Spare capacity confirmed on the 12 VDC fuse box's 80 A feed.
- [ ] Buck output measured at 5.0 V before connecting to ESP32 VIN.
- [ ] Every thermal switch confirmed as 50 °C, normally closed and rated for 10 A.
- [ ] Switch terminals insulated and clear of the plate, pads, and foam.
- [ ] Air gap between the pads and the XPS foam, with foil tape on the foam under them.
- [ ] Switch screws don't stick up through the battery side of the plate.
- [ ] Every pad fully bonded to its plate, with no lifted edges or bubbles.
- [ ] Each zone reads about 2.9 to 3.2 Ω through both switches (§8).
- [ ] No continuity from any pad wire or switch terminal to the aluminum plate.
- [ ] GPIO 13 output confirmed: HIGH = on, off during boot.
- [ ] Sensor VDD/DQ/GND checked against the pinout; no sensor reversed (a reversed DS18B20 gets hot fast).
- [x] Single-sensor connector's DQ separated from GPIO 4 and wired to GPIO 15 (no continuity between the two connectors' DQ pins).
- [x] 4.7k pull-up fitted on bus B.
- [ ] Probe leads trimmed to reach their box's junction; total cable on each bus under about 10 m.
- [ ] First power-up uses the bring-up firmware, not automatic control.
