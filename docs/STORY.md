# How it got built

This is the story of the project, including the parts that went wrong. For how it works, see [DESIGN.md](DESIGN.md). For how to wire one, see [WIRING.md](WIRING.md).

## The problem

My camp trailer runs on eight 12 V, 100 Ah lithium (LiFePO4) batteries. They hold a lot of energy for their weight, but charging them below freezing damages them. Winter camping off grid means cold batteries every morning, right when the solar panels start trying to charge them.

The fix is to keep the batteries warm. The hard part is doing it safely, with heater pads running right under expensive batteries, and without using up the power it's meant to protect.

## Version one

The first version was a single Arduino sketch in 2023: four heaters in one box, one string of temperature probes, two fans, and two relays to cut off the chargers. It worked, but changing a setting meant changing the code.

In December 2026 I started over. The new version has four heated zones in two boxes, a probe on every battery and every plate, and web pages for everything.

## The box

![Battery box with two batteries in one compartment and the probe board on the end](battery-box.jpg)

Each box has two compartments, and each compartment holds two batteries on an aluminum plate. The plate sits on a wood ledge with insulation under it.

![Battery compartment with foil-faced insulation cut out under the two pads](battery-compartment.jpg)

Two silicone pads heat each plate from below, and the aluminum spreads the heat across both batteries.

![Underside of plate 2 with two heater pads, two thermal switches in series and the probe cover](heater-plate.jpg)

The two round parts above the pads are 50 °C thermal switches. They're the last line of defense: if the software or a MOSFET fails with the heat on, they cut the power by themselves. The plan was one switch per pad. While building it I wired them in series instead, so if either one trips, the whole plate shuts off.

## The controller

![The controller plate with its eight modules labeled](controller-plate.jpg)

An ESP32 runs everything, with one MOSFET module for each zone and fan, one for the buzzer, and a spare. When it came time to label the modules, I didn't remember which was which. Turning them on one at a time from the software and writing on the wood sorted that out.

## What went wrong

**The WiFi that faded.** The signal would slowly drop over several minutes, then jump back. I suspected the power supply, the wiring and the antenna, and because the signal kept recovering, every change looked like a fix. The real cause was the ESP32 slowly turning its own transmitter down. Limiting its power stopped it.

**The probes that lied.** The newest temperature probes read about 5 °F colder than the older ones. A cup of ice water settled it, since that's 32 °F. The old ones were close, and the new ones were 5 to 6 °F low. Each probe now has its own correction saved in the controller.

**The probes that got hot.** Two plate probes went in with power and ground swapped. A probe wired backwards heats itself, and one was reading about 89 °F in a room around 70 °F when it came back. Both still seem to work.

**The plugs that kept breaking.** Wires kept snapping off at the back of the small white probe connectors. The insulation on my wire was too thick for them, so the crimps were too tight.

**The crashes.** The controller ran out of memory once and restarted. It has also hung once, and its watchdog timer restarted it. The first is fixed. The second is still being looked into, and no heater gets power until it's understood.

## Where it is now

As of December 31, 2026, all 14 probes are in place and all eight outputs have been tested with nothing connected. Next is heating one zone at a time, with someone watching. After that, the batteries go back in the trailer, and then it needs a properly cold night.

What's left is in [TODO.md](../TODO.md).
