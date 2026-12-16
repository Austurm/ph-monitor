# Freshwater pH Monitor

A pH logger for river water, built with an **ESP32** and a **PH-4502C** pH sensor, with a web dashboard that runs on a laptop or phone.

**Open the app:** https://austurm.github.io/ph-monitor/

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

## Hardware

| Part | Connection |
|---|---|
| PH-4502C V+ / G | ESP32 5V (VIN) / GND |
| PH-4502C Po | GPIO 34 through a 10 kΩ / 20 kΩ voltage divider |
| DS18B20 data | GPIO 4, with a 4.7 kΩ pull-up to 3.3 V (built into DS18B20 adapter kits) |

Calibrate with all three buffers before each field trip. A healthy probe gives about 55–60 mV per pH unit.

## Authors

Made by [Austurm](https://github.com/Austurm), with help from Claude (Anthropic).
