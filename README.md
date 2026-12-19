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

![Schematic showing the DS18B20 adapter connected to 3V3, GPIO4 and ground. The pH output goes through 20 kΩ to GPIO34, then 10 kΩ to ground.](docs/wiring.webp)

![830-point breadboard with row 1 at the top. The ESP32 sits pins up with USB-C down. The pH circuit uses the right half of rows 18 to 33. The temperature adapter connects directly to the ESP32.](docs/breadboard.png)

Unplug USB before wiring. Follow the printed pin labels. With the ESP32 pins facing up and USB-C at the bottom, the temperature connections are on the left and the pH connections are on the right. Leave both pairs of power rails empty.

| Part | Pin or component | Connection |
|---|---|---|
| ESP32 | VIN / right GND / D34 | f18 / f33 / f28 respectively. Connect D34 last. |
| PH-4502C | V+ / Po | j18 / j23 |
| PH-4502C | G beside Po / G beside V+ | g33 / j33. Leave To and Do open. |
| Divider | 20 kΩ | h23 to h28 (Po to D34) |
| Divider | 10 kΩ | i28 to i33 (D34 to ground) |
| DS18B20 adapter | VCC / DAT / GND | ESP32 3V3 / D4 / left GND |
| DS18B20 probe | VDD / data / ground | Adapter VCC / DAT / GND. Verify the probe’s color code. |

Check for a 4.7 kΩ pull-up between DAT and VCC on the adapter. Add one only if missing. Confirm VIN supplies about 5 V over USB before connecting the pH board.

**Check the divider before connecting D34.** With the circuit powered and D34 disconnected, measure f28 relative to ground. It should read one third of Po (about 1.67 V for 5 V at Po). Unplug USB before connecting D34. The firmware multiplies the ADC voltage by 3. If switching from the old divider, change the wiring and firmware together and recalibrate using all three buffers.

## Before field day

- Calibrate with all three buffers. A healthy probe gives about 55–60 mV per pH unit.
- Make a report before re-installing the firmware: installing wipes the readings saved on the ESP32.

## Authors

Made by [Austurm](https://github.com/Austurm), with help from Claude (Anthropic).
