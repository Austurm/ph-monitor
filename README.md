# Freshwater pH Monitor

A pH logger for river water, built with an **ESP32** and a **PH-4502C** pH sensor, with a web dashboard that runs on a laptop or phone.

**Open the app:** https://austurm.github.io/ph-monitor/

Made for a 2026 school research project on river pH and dragonfly diversity near a concrete plant.

## Features

- **Live pH chart** with the readings from the whole session
- **Three-point calibration** with pH 4.01, 6.86 and 9.18 buffers (separate acid and basic slopes)
- **Water temperature** from a DS18B20 sensor
- **Alerts** when pH goes below 6 or above 9 (Indonesian standard PP No. 22/2021)
- **Report** with summary stats, chart and a sortable table, downloadable as a PDF
- **Works offline in the field:** the ESP32 makes its own WiFi hotspot, so a phone can connect without internet
- **Demo mode** to try the dashboard without any hardware

## How to connect

| Where | How |
|---|---|
| First time (new ESP32) | Plug it in by USB, open the app in Chrome or Edge, then **Connect → Install firmware**. Only needed once. |
| Lab / at home | Plug the ESP32 into a laptop by USB, open the app in Chrome or Edge, then **Connect → USB cable** |
| In the field | Join the WiFi network **pH-Monitor** (password `phmonitor`) and open **http://192.168.4.1** |

## Hardware

| Part | Connection |
|---|---|
| PH-4502C V+ / G | ESP32 5V (VIN) / GND |
| PH-4502C Po | GPIO 34 through a 10 kΩ / 20 kΩ voltage divider |
| DS18B20 data | GPIO 4, with a 4.7 kΩ pull-up resistor |

Calibrate with all three buffers before each field trip. A healthy probe gives about 55–60 mV per pH unit.

## Authors

Made by [Austurm](https://github.com/Austurm), with help from Claude (Anthropic).
