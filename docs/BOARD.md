# Circuit board notes

Ideas for a custom board to replace the hand-wired one. Nothing has been designed yet. Finish the wiring and test it with the MOSFET modules first, because measured currents and temperatures will make this a better design.

## Goal

One board with the ESP32, all the MOSFETs, and every plug, so the 8 separate modules don't need wiring.

## Plan

- **Two halves:** heater current on one side with wide copper (2 oz or thicker), and the ESP32 and probes on the other.
- **ESP32:** socketed, with its antenna past the board's edge and no copper, wires, or plugs near it. The weak signal on the hand-wired board was mostly the ESP32 turning its own transmitter down, fixed in 0.2.22 (see [LESSONS.md](LESSONS.md)). A WROOM-32U with an external antenna is the fallback if the signal isn't enough in the trailer.
- **MOSFETs:** fully on from 3.3 V, or with a driver chip. The AOD4184s on the current modules are specified at 4.5 V. Aim for well under 0.5 W of heat at 5 A per zone.
- **Off by default:** a pull-down on every gate, so outputs stay off while the ESP32 starts, restarts, or is missing.
- **Protection:** a fuse for each zone and fan, reverse polarity and surge protection on the 12 V input, and a diode across each fan and buzzer output.
- **Master cutoff** on the heater supply, so the controller can cut all heater power if a MOSFET fails on. Needs one more ESP32 pin and a firmware change.
- **Thermal switches stay** in series with every pad. They still work if a MOSFET fails on.
- **Plugs:** screw terminals sized for the heater wire, and plugs for probe buses A and B (each with its 4.7k resistor), the display, the fans, and the buzzer.
- **A status light** for each output.

## Still to decide

- Taller headers or an external antenna
- Size, mounting holes, and which side the cables leave from
- Which plugs to keep. The ESP32 board and buck converter must be measured, because they vary between sellers
- Soldered by hand or assembled by the manufacturer

## Before ordering

1. Approve the schematic and parts list, then do the layout in KiCad.
2. Pass KiCad's electrical and design rule checks. They don't prove the board works.
3. Test-fit a 1:1 paper print with the real parts.
4. Have someone with PCB experience review it. With all four zones on, it carries about 20 A.
5. Check part stock and prices.

## First board

1. Power it from a current-limited supply with no loads.
2. Test each output with a small load, then one zone at full load.
3. Run all four zones at full load and check for hot spots.
4. Only then connect it to the batteries. Keep a spare board.
