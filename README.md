# Freshwater pH Monitor

A pH logger for river water, built with an **ESP32** and a **PH-4502C** pH sensor, with a web dashboard that runs on a laptop or phone.

**[Open the dashboard](https://austurm.github.io/ph-monitor/)** in Chrome or Edge. Nothing to install on your computer.

Made for a 2026 school research project on river pH and dragonfly diversity near a concrete plant.

## Features

- **Live pH chart** with timeframes (15m, 1h, 6h, 24h, all), scroll-to-zoom, drag to pan, and a crosshair that shows the exact pH and time of any reading
- **Current pH** with an indicator-colour swatch, a 0–14 indicator strip and a status: drinking-water range (6.5–8.5), freshwater safe (6–9) or outside 6–9
- **Three-point calibration** with pH 4.01, 6.86 and 9.18 buffers (separate acid and basic slopes), saved on the ESP32 whether you calibrate over USB or WiFi
- **Water temperature** from a DS18B20 sensor
- **Fixed alert levels** at pH 6 and 9 (Indonesian standard PP No. 22/2021), drawn as dashed lines on the chart and counted in the report
- **Report** with summary stats, the full chart and a sortable, filterable table, downloadable as PDF, CSV (opens in Excel) or JSON
- **Works offline in the field:** the ESP32 makes its own WiFi hotspot, so a phone can connect without internet
- **Keeps the last 24 hours** of readings on the ESP32, even if the power bank runs out
- **Demo mode** to try the dashboard without any hardware (demo readings are never saved)

## How to connect

| Where | How |
|---|---|
| First time (new ESP32) | Plug it in by USB, open the app in Chrome or Edge, then **Connect → Install firmware**. Only needed once. |
| Lab / at home | Plug the ESP32 into a laptop by USB-C, open the app in Chrome or Edge, then **Connect → USB cable** |
| In the field | Join the WiFi network **pH-Monitor** (password `phmonitor`) and open **http://192.168.4.1**, or use **Connect → WiFi** in the app |

## Wiring

![Wiring schematic: the PH-4502C pH board, the ESP32 DevKit V1 and the DS18B20 temperature probe. V+ goes to VIN (5 V). Po reaches GPIO34 through a 10 kΩ and 20 kΩ voltage divider. The DS18B20 takes 3.3 V, its data line goes to GPIO4 with a 4.7 kΩ pull-up, and every ground is shared.](docs/wiring.webp)

![Breadboard layout: the ESP32 lies beside the breadboard, upside down with its pins up, and female-to-male jumper wires connect its VIN, GND, 3V3, D4 and D34 pins to the board. The DS18B20's yellow wire goes to c25, with D4 wired to e25 and a 4.7 kΩ resistor from a25 to the upper + rail. The pH board's Po goes to g28, a 10 kΩ resistor joins h28 to h33, D34 is wired to f33 and a 20 kΩ resistor runs from j33 to the lower − rail. The top rails carry 3.3 V and the bottom rails 5 V.](docs/breadboard.png)

The USB-C ESP32 is too wide for an 830-point breadboard: its pin rows cover every hole on one side. So it sits next to the board, and five female-to-male jumper wires push onto its pins. Tape it to the breadboard so the wires don't pull off.

| Part | Pin | ESP32 |
|---|---|---|
| PH-4502C | V+ / G | VIN (5 V) / GND |
| PH-4502C | Po | GPIO34, through a 10 kΩ (to Po) and 20 kΩ (to GND) divider |
| DS18B20 | VDD (red) / GND (black) | 3V3 / GND |
| DS18B20 | DQ (yellow) | GPIO4, with a 4.7 kΩ pull-up to 3.3 V (built into DS18B20 adapter kits) |

The divider passes ⅔ of the pH board's output to GPIO34, so keep Po below 4.65 V. Check your probe's wire colours against its seller's pinout.

## Before field day

- Calibrate with all three buffers. A healthy probe gives about 55–60 mV per pH unit.
- Make a report before re-installing the firmware: installing wipes the readings saved on the ESP32.

## Authors

Made by [Austurm](https://github.com/Austurm), with help from Claude (Anthropic).
