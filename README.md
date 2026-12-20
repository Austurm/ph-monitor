# Freshwater pH Monitor

A pH logger for river water, built with an **ESP32** and a **PH-4502C** pH sensor, with a web dashboard that runs on a laptop or phone.

**[Open the dashboard](https://austurm.github.io/ph-monitor/)** in Chrome or Edge. Nothing to install on your computer.

Made for a 2026 school research project on river pH and dragonfly diversity near a concrete plant.

## Features

- **Live pH chart** with timeframes (15m, 1h, 6h, 24h, all), scroll-to-zoom, drag to pan, and a crosshair that shows the exact pH and time of any reading
- **Current pH** shows whether the reading falls within the configured limits (6 to 9). pH alone cannot establish water safety. Reports exclude pH outside 0 to 14.
- **Three-point calibration** with pH 4.01, 6.86 and 9.18 buffers (separate acid and basic slopes), saved on the ESP32 whether you calibrate over USB or WiFi
- **Water temperature** from a DS18B20 and automatic electrode slope compensation when a calibration temperature is available
- **Fixed alert levels** at pH 6 and 9 (Indonesian standard PP No. 22/2021), drawn as dashed lines on the chart and counted in the report
- **Report** with summary stats, the full chart and a sortable, filterable table, downloadable as PDF, CSV (opens in Excel) or JSON
- **Works offline in the field:** the ESP32 makes its own WiFi hotspot, so a phone can connect without internet
- **Rolling history** of 1,440 samples in flash (one per minute). A storage warning means new data may be in memory only.
- **Demo mode** to try the dashboard without any hardware (demo readings are never saved)

## How to connect

| Where | How |
|---|---|
| First time (new ESP32) | Plug it in by USB, open the app in Chrome or Edge, then **Connect → Install firmware**. Only needed once. |
| Lab / at home | Plug the ESP32 into a laptop by USB-C, open the app in Chrome or Edge, then **Connect → USB cable** |
| In the field | Join the WiFi network **pH-Monitor** (password `phmonitor`) and open **http://192.168.4.1**, or use **Connect → WiFi** in the app |

Choose the USB port manually and close other serial monitors first. The dashboard waits for valid readings before showing a connection. If readings stop for nine seconds, check diagnostics and copy the log. Use Reconnect if automatic recovery fails. Historical readings are separate from live values.

## Sampling sessions

Start a session for each site. Enter the coordinates, date and field notes, select a sampling interval and keep the dashboard open. USB and WiFi sessions offer the same intervals. Watch the pH, voltage and temperature charts for changes. Stability and calibration quality are screening aids. Verify accuracy with known buffers.

End the session and export its report as PDF, CSV or JSON. Sessions stay in the browser on the site where you recorded them. Export before clearing browser storage or switching devices. Demo readings are isolated from field data.

### Version 1.4 field checklist

1. Back up reports first. Update without selecting **Erase device**. Older calibration values remain available for preview. Named research sessions require a dated three-point set from firmware 1.3 or later. Recalibrate if you changed the probe or adjusted the potentiometer.
2. Check the computer or phone clock. Wait for stable readings and capture 6.86, 4.01 and 9.18 in that order within 30 minutes. Starting with 6.86 clears any pending set. The board keeps the previous calibration active until the full new set passes voltage and slope checks. Restarting the board discards pending points. Repeat after adjusting the potentiometer.
3. Verify probe response with known buffers. An unchanged voltage for 16 consecutive samples over roughly 30 seconds triggers a flat-signal warning. The dashboard ends an active session on this warning or a calibration change. A flat signal can occur in steady water, and electrical noise can conceal a faulty probe.
4. For Wi-Fi calibration, clock correction or clearing board history, connect over USB first and choose **Wi-Fi edit key**. Keep this device-specific key private. Enter it when prompted on the board dashboard. USB edits and Wi-Fi viewing need no key. The board uses HTTP, so only use a trusted network. A full erase generates a new key.
5. Export named sessions before leaving the site. IndexedDB stores them in chunks of 128 readings, up to 20,000 per session. The dashboard can still read older local sessions. If storage fails, end the session and export the unsaved copy before closing the tab. Browser storage is finite and can be cleared by the browser.
6. Named reports carry the session calibration. General history reports mark calibration unknown. Wi-Fi charts share a live window of up to 1,800 samples over the older minute log. Lines break across gaps longer than 1.5 times the expected interval. The general Wi-Fi report uses the minute log.

### Data integrity in 1.4

- Update both the dashboard and firmware. A capture must match the current sample and calibration state. If a sample changes in transit, wait for stability and retry.
- Live and minute-log pH values use three decimal places. The limits include 6.000 and 9.000. The extra digit prevents contradictory labels and does not establish sensor accuracy.
- Opening the dashboard initializes an unset board clock. To override a running clock, finish sampling and use **Correct clock**. The board logs corrections over serial and saves the latest manual change. Sessions use elapsed time for scheduling and flag browser clock jumps over three seconds. Check affected dates before analysis.
- Invalid saved browser readings are copied to a separate recovery key when storage permits. If storage is blocked, export before closing. A partial final flash record is backed up with the original log in `/hist.bad` before recovery. An explicit board history clear also deletes that backup. If storage is unavailable, Clear fails and keeps the in-memory readings.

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

## Installing or updating

Save a report as a backup. Use the [current dashboard](https://austurm.github.io/ph-monitor/) in Chrome or Edge. Refresh an old tab before installing. Choose **Connect → Install firmware**. **Leave “Erase device” unchecked.** Cancel if the installer says all data will be erased.

Version 1.4 uses separate firmware parts. The normal update from 1.0, 1.1, 1.2 or 1.3 on the same default 4 MB ESP32 layout skips calibration (NVS) and history (LittleFS). An explicit erase, another partition layout or the old merged binary can still wipe data. The monitor reads existing calibration keys and 16-byte history records. A failed mount only initializes the known history partition if every byte is blank. If the storage warning appears, save a report before disconnecting power.

## Before field day

- **Calibration** — USB and WiFi use the ESP32’s saved calibration. Only a buffer capture or confirmed reset changes it. A calibration stored solely in an older browser is not copied automatically.
- **Temperature** — Place both probes in each buffer. Use fresh buffers at the same temperature near 25 °C and capture 6.86, 4.01 and 9.18 in order once stable. Rinse between buffers. Verify the dashboard shows compensation on. Existing calibrations without a reference temperature continue to work uncompensated until you recalibrate.
- **Clock** — Open the dashboard over WiFi or connect over USB after every power cycle. Check your phone or laptop clock first. The ESP32 dates earlier readings from the same boot once time is available. It cannot recover exact dates from a previous unsynchronized boot. Those samples are available on the WiFi dashboard as a separate CSV while retained in the rolling log.
- **Reports** — The USB view keeps browser samples. WiFi shows the board’s minute log. Save a report before the rolling log replaces older readings.

The firmware uses the ideal Nernst slope approximation around pH 7. It multiplies the difference from pH 7 by the calibration temperature in kelvin divided by the current temperature in kelvin. Without a valid DS18B20 reading or reference temperature, it uses the original calibrated result. This corrects the estimated electrode response at the sample temperature. It does not convert the water’s chemistry to 25 °C or adjust the certified buffer values. See [Hamilton’s description of real electrode behavior](https://www.hamiltoncompany.com/knowledge-base/article/the-isopotential-point-of-ph-sensor).

## Firmware build

The [Arduino sketch](firmware/ph_monitor/ph_monitor.ino) uses ESP32 Dev Module, Arduino ESP32 core 4.0.0, OneWire 2.3.8 and DallasTemperature 4.0.6. With those installed, run `python firmware/build.py` from the repository root using Python 3.10+ and Arduino CLI. It generates the embedded dashboard from index.html, verifies image checksums and partition layout, and packages the four manifest files without flashing a device.

## Authors

Made by [Austurm](https://github.com/Austurm), with help from Claude (Anthropic).
