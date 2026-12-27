# Wiring reference

The wiring for the battery bench temperature controller. One controller serves two boxes: box A holds batteries 1–4 and box B holds batteries 5–8. Each box has 2 aluminum plates with 2 batteries on each, and each plate is one heated zone. One pair of fans serves the whole bench. The design and control logic are in [DESIGN.md](DESIGN.md).

Status: wiring for the rebuilt firmware. Items marked **VERIFY** must be checked on the real hardware before power is applied.

## 1. Power distribution

### Where it connects in the trailer system

The trailer's DC system (from the owner's solar project schematic):

- **Positive side:** each battery connects to the main positive bus bar through an 80 A fuse. Branches leave that bus bar through their own fuses: the 3000 W inverter (300 A), the 700 W inverter (80 A), and the **12 VDC fuse box (80 A)**.
- **Negative side:** the battery negative bus bar runs through the **state-of-charge shunt (Junctek KG-F)** to a junction. From there, the **outgoing shunt** goes to the **Loads negative bus bar**, and the **incoming shunt** goes to the **Solar/Charge negative bus bar**.

The heater system is a 12 V load, so:

- **Positive:** take its feeds from the 12 VDC fuse box, as new fused circuits F1A, F1B, F2, and F3.
- **Negative:** return all of it to the **Loads negative bus bar**, or to the fuse box's negative bus if that returns there.

```text
 12 VDC FUSE BOX (fed by the 80 A fuse from the main + bus bar)
        │
        ├──[ F1A 15 A ]──── 14 AWG ────► BOX A, split to the 4 switches of Z1, Z2   (§3)
        │
        ├──[ F1B 15 A ]──── 14 AWG ────► BOX B, split to the 4 switches of Z3, Z4   (§3)
        │
        ├──[ F2   3 A ]──── 18 AWG ────► FAN 1 +, FAN 2 +, BUZZER +                 (§4)
        │
        └──[ F3   1 A ]──── 20 AWG ────► BUCK IN+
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

- **One heater fuse per box.** Each box's 2 zones (4 pads) draw about 9–10 A. A short in one box blows only that box's fuse, and the other box keeps heating.

Notes:

- **Return every negative to the Loads negative bus bar.** The wrong bus bar breaks the shunt readings:
  - **Battery negative bus bar:** the current skips all three shunts, so the state-of-charge reading slowly drifts away from the real charge.
  - **Solar/Charge negative bus bar:** the incoming shunt counts the heaters as negative charging, which corrupts the incoming and outgoing totals.
- **Check the fuse box's 80 A feed has room.** The heater system adds up to about 20 A (all zones on while charging) on top of the existing 12 V loads: LEDs, vent fans, and devices.
- **Fuse at the source end.** F1A, F1B, F2, and F3 are fuse-box circuits. If the fuse box has no free slots, use inline fuses as close to the fuse box as practical.
- **Pads run above their 12 V rating.** The bus reaches about 14.4 V while charging. At that voltage a 25 W pad draws about 2.5 A and makes about 36 W, so a zone makes about 72 W. The firmware's plate-temperature control and the thermal switches limit how hot the pads get, so this is expected.
- **Heater positives skip the controller.** The module's `VIN+` and `OUT+` are tied together and it switches only the negative side, so each box's positive goes straight from the fuse to the box and splits there to its four switches. The only 12 V positive on the controller plate is the buck's.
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

![Power layout on the controller plate](power-layout.png)

The plate and boards stay where they are. The drawing is to scale, turned so the module screw terminals point up. The `VIN−` and `OUT−` sides may be swapped; check the module labels. Fan and buzzer output wires aren't shown.

- **Negative bar:** in the empty area above the buck converter, about 73 × 65 mm. It needs at least 7 positions: the 10 AWG wire, four zones, the fans and buzzer (daisy-chained, 18 AWG), and the buck.
- **Zones** use the four modules at the open end of the plate, nearest the bar. Fans, buzzer, and spare use the other four. The modules are identical, so only the signal plugs move, and the firmware doesn't change. Label each plug by its output first.
- **Power wires** enter at the end away from the ESP32. Probe, display, and signal wires stay at the ESP32's end.
- **Signal leads:** shorten them and run them down the gap beside the ESP32 board.

## 3. Heater zone (×4)

Each zone is one plate on one XY-MOS module. It has 2 pads in parallel, each in series with its own 50 °C thermal switch. Why: [DESIGN.md, Decision: thermal switches](DESIGN.md#decision-thermal-switches).

```text
 F1A or F1B + ──┬──► SWITCH a ──► PAD a ──┐
 (split in the  │                         │
  battery box)  └──► SWITCH b ──► PAD b ──┤
                                          │ zone return
                  ┌──── XY-MOS (Zn) ────┐ │
                  │ OUT−  (connects to  │◄┘
                  │        VIN− when ON)│
 NEGATIVE BAR ───►│ VIN−                │
 ESP32 GPIO ─────►│ TRIG/PWM  (J1)      │
 ESP32 GND ──────►│ GND       (J1)      │     VIN+ and OUT+: leave empty
                  └─────────────────────┘
```

- **The pads and thermal switches are live at 12 V even when the zone is off,** because the module only opens the negative side. Pull that box's heater fuse (F1A or F1B) before working on its plates. Turning the zone off isn't enough.
- **Keep the zone return wire (pads to `OUT−`) from touching ground.** If it does, the pads heat and the controller can't stop them; only the thermal switches limit them. Use loom or a grommet wherever it passes an edge.
- **VERIFY** before wiring: with the power off, `VIN+` to `OUT+` reads about 0 Ω. Then run one zone with nothing on `VIN+` before wiring the rest. If the module doesn't work that way, feed its `VIN+` from the heater positive too.
- **VERIFY** which terminal block is `VIN` and which is `OUT` from the labels on the module.
- **Thermal switches (50 °C, one per pad):** screw each one to the plate just beyond the end of its pad, metal face down on a thermal pad. Peel the liner off both sides of the thermal pad first.
- **Screws:** they must not stick up through the battery side of the plate, where they could wear into a battery case.
- **Terminals:** use insulated female spade connectors. A bare terminal is live at 12 V and sits close to the plate. Check that the terminals clear the foam when the plate is on its ledge, and cut a pocket in the foam if they don't.
- **VERIFY** every switch before fitting it. KSD301s come in normally-open and normally-closed versions that look the same. At room temperature a normally-closed one reads near 0 Ω. Also check the temperature marked on the case, because 50 °C and 80 °C ones look alike.
- Module `OUT−` to the point where the two pads join, and `VIN−` to the negative bar: 16 AWG (about 5 A at 14.4 V).
- The switches sit at the opposite end of the pads from the pad leads, so one lead of each pad has to come back around to its switch. Route it beside the pad, not over it.
- Each pad lead after the split: 18 AWG (about 2.5 A).
- Make the splits with solder and heat-shrink or lever connectors, not twist-and-tape.
- **VERIFY** at commissioning: with a zone on and both pads connected, measure DC volts from the module's `OUT−` to `VIN−`. Under 0.1 V is good. From 0.1 to 0.25 V, recheck after 10 minutes. Over 0.25 V means it isn't switching fully on, so use two modules for that zone, one per pad, driven by the same GPIO.
- Control wire (JST): any small gauge.

### Protecting the foam

The bottom foam is 1" pink XPS, which softens at around 165 °F.

- Keep an air gap between the pads and the foam, about 1/4" or more. Don't let a pad press into it.
- Cover the foam under the pads with aluminum foil tape. It spreads the heat if a pad sags or peels. Keep the foil clear of the switch terminals.

## 4. Fan channel (×2)

```text
 F2 + ──────────────────────────────────────► Fan red (+)

                  ┌──── XY-MOS (FANn) ───┐
 NEGATIVE BAR ───►│ VIN−            OUT− │◄─── Fan black (−)
 ESP32 GPIO ─────►│ TRIG/PWM             │
 ESP32 GND ──────►│ GND                  │     VIN+ and OUT+: leave empty
                  └──────────────────────┘
```

- One pair of 2-wire fans for the whole bench, on/off only, on their original outputs (GPIO 19 and 18).
- Fan wire: 22 AWG is fine (about 0.2–0.5 A each). Record each fan's rated current from its label; the power estimate uses it.
- The stand-alone temperature relay that runs the fans today is removed. The fans move to the controller.

### Buzzer

The buzzer uses the existing output on GPIO 13, which used to drive the solar relay. Feed it from F2.

It's an XY-MOS module like the others, so wire it the same way as a fan:

```text
 F2 + ──────────────────────────────────────► Buzzer (+)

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
   │ 3V3  gnd  1W-B --   1W-A SH-R SH-T --   FAN2 FAN1 SDA  --   --   SCL  spare│
   └────────────────────────────────────────────────────────────────────────────┘
   1W-A = 1-wire bus A (box A)   1W-B = 1-wire bus B (box B)   RX2 = GPIO 16   TX2 = GPIO 17
   SH-R / SH-T = battery shunt receive / transmit   VN = GPIO 39   VP = GPIO 36
```

| Function | GPIO | Board label | Notes |
| --- | --- | --- | --- |
| Zone 1 (box A) | 27 | D27 | Existing (was heater 1) |
| Zone 2 (box A) | 26 | D26 | Existing (was heater 2) |
| Zone 3 (box B) | 25 | D25 | Existing (was heater 3) |
| Zone 4 (box B) | 33 | D33 | Existing (was heater 4) |
| Fan 1 | 19 | D19 | Existing |
| Fan 2 | 18 | D18 | Existing |
| Buzzer | 13 | D13 | Existing (was solar relay) |
| Spare output | 23 | D23 | Existing (was charger relay) |
| 1-wire bus A (box A) | 4 | D4 | Existing 4-sensor connector |
| 1-wire bus B (box B) | 15 | D15 | Existing single-sensor connector, moved off GPIO 4, plus a 4.7k pull-up. Startup-setting pin, safe here (see the decision link in §5). |
| OLED SDA | 21 | D21 | Existing |
| OLED SCL | 22 | D22 | Existing |
| Battery shunt receive | 16 | RX2 | New, from the RS-485 adapter's RO / RXD output |
| Battery shunt transmit | 17 | TX2 | New, to the RS-485 adapter's DI / TXD input |
| Free | 32 | D32 | Usable as an output (no connector on the board) |
| Free (avoid for outputs) | 14 | D14 | Pulses briefly at boot |
| Free (input only) | 34, 35, 36, 39 | D34, D35, VP, VN | Reserved for future sensing |
| Board LED | 2 | | The DevKit's own LED, used for the BOOT button's factory reset steps. Nothing else may be wired to it |
| Do not use | 0, 5, 12 | | Strapping pins (0 is the BOOT button) |
| Do not use | 1, 3 | TX0, RX0 | USB serial |
| Do not use | 6–11 | | Flash; not on the header |

## 8. Zone assignment worksheet

Fill this in as you install. Get the ROM addresses from the bring-up firmware's bus scan. The firmware maps sensors by ROM address, so this table is for reference and troubleshooting.

| Zone | Box / bus | GPIO | Batteries | Battery serials | Battery sensor ROMs | Plate sensor ROM | Switches fitted (pad a, pad b) | Pad a Ω | Pad b Ω | Zone Ω (both) | Zone A (measured) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | A / bus A | 27 | 1, 2 | | | | ☐ ☐ | | | | |
| 2 | A / bus A | 26 | 3, 4 | | | | ☐ ☐ | | | | |
| 3 | B / bus B | 25 | 5, 6 | | | | ☐ ☐ | | | | |
| 4 | B / bus B | 33 | 7, 8 | | | | ☐ ☐ | | | | |
| Air A | A / bus A | — | — | — | | — | — | — | — | — | — |
| Air B | B / bus B | — | — | — | | — | — | — | — | — | — |

| Fan | GPIO | Rated current (label) |
| --- | --- | --- |
| Fan 1 | 19 | |
| Fan 2 | 18 | |

Measure each pad's cold resistance through its thermal switch before connecting it. A 25 W pad at 12 V is about 5.8 Ω. A reading of OL (open) means a bad pad or an open switch. With both pads connected, a zone should read about 2.9 Ω; about 5.8 Ω means one pad or its switch is open.

## 9. Pre-power checklist

- [ ] Fuses F1A, F1B, F2, and F3 fitted, with the correct ratings.
- [ ] Every zone module `VIN−` has its own 16 AWG wire to the negative bar, and the fan and buzzer modules are chained to it (§2).
- [ ] 10 AWG wire from the negative bar to the Loads negative bus bar is tight at both ends and secured (§2).
- [ ] `VIN+` to `OUT+` reads about 0 Ω on the modules, and one zone tested with nothing on `VIN+` (§3).
- [ ] Zone return wires protected wherever they pass an edge, with no continuity to ground while the zone is off (§3).
- [ ] The negative bar returns to the Loads negative bus bar (not the battery or Solar/Charge bus bar).
- [ ] Spare capacity confirmed on the 12 VDC fuse box's 80 A feed.
- [ ] Buck output measured at 5.0 V before connecting to ESP32 VIN.
- [ ] Every thermal switch confirmed as 50 °C and normally closed.
- [ ] Switch terminals insulated and clear of the plate, pads, and foam.
- [ ] Air gap between the pads and the XPS foam, with foil tape on the foam under them.
- [ ] Switch screws don't stick up through the battery side of the plate.
- [ ] Every pad fully bonded to its plate, with no lifted edges or bubbles.
- [ ] Each pad reads about 5.8 Ω through its switch, and each zone about 2.9 Ω with both pads.
- [ ] GPIO 13 output confirmed: HIGH = on, off during boot.
- [ ] Sensor VDD/DQ/GND checked against the pinout; no sensor reversed (a reversed DS18B20 gets hot fast).
- [x] Single-sensor connector's DQ separated from GPIO 4 and wired to GPIO 15 (no continuity between the two connectors' DQ pins).
- [x] 4.7k pull-up fitted on bus B.
- [ ] Probe leads trimmed to reach their box's junction; total cable on each bus under about 10 m.
- [ ] First power-up uses the bring-up firmware, not automatic control.
- [ ] Shunt link uses an isolated RS-485 adapter, with no ground wire run between the Junctek and the ESP32 (§10).

## 10. Battery shunt (RS-485)

The controller reads the Junctek KG-F through its RS-485 "Link" port. The heaters work without it, so it can be added last. The protocol is in [DESIGN.md, Battery shunt](DESIGN.md#battery-shunt-junctek-kg-f).

```text
 ESP32                      ISOLATED RS-485 ADAPTER              JUNCTEK KG-F
                         ┌────────────┬─────────────┐            "Link" port
 3V3 ───────────────────►│ VCC        │           A │◄──────────► A
 GND ───────────────────►│ GND        │           B │◄──────────► B
 GPIO 16 (RX2) ◄─────────│ RO / RXD   │   isolated  │
 GPIO 17 (TX2) ─────────►│ DI / TXD   │  side GND   │◄──────────► GND
                         └────────────┴─────────────┘             NC: leave open
```

- **Use an isolated adapter.** The Junctek and the ESP32 sit on opposite sides of the shunts. A plain ground wire between them would carry some of the trailer's load current around the shunts, which skews their readings. If a main negative cable ever came loose, that thin wire could carry the full load and burn.
- **Adapter type:** 3.3 V logic with automatic direction control. Other types need one more ESP32 pin. Label names vary between adapters, and some swap RXD and TXD.
- **Cable:** one twisted pair for A and B, plus GND.
- **Board wires:** 3V3, GND, GPIO 16, and GPIO 17.
- **Use the Link port,** which is free, not the Display port beside it. The Display port has +5 V where Link has NC. The label gives the Link pins in order as B, A, GND, NC.
- **Adding more KG-F units later:** run A and B from one unit to the next, not in a star, and give each unit its own address first. Connect the adapter's GND to one unit only. Don't link the units' GND pins together, because they may sit on different sides of the shunts.
- **VERIFY** each wire of the cable with a meter before connecting. If there's no reply, swap A and B; that's harmless and the labels are often reversed.
