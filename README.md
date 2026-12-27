# Freshwater pH Monitor v1.6.5

A pH logger for river water, built with an **ESP32** and a **PH-4502C** pH sensor, with a web dashboard that runs on a laptop or phone.

**[Open the dashboard](https://austurm.github.io/ph-monitor/)** in Chrome or Edge. Nothing to install on your computer.

Made for a 2026 school research project on river pH and dragonfly diversity near a concrete plant.

## Features

- Manual voltage compensation in 0.1 V steps (up to ±2.0 V). It changes pH, is saved on the board and cancels field readiness. Recalibrate after changing it.
- Live pH, temperature and voltage, interval zoom, gap markers and UTC crosshair.
- USB Web Serial and a self-contained Wi-Fi dashboard on the ESP32.
- Three-point calibration with independent polarity confirmation and an operator check before qualifying field data.
- Operator-checked or exploratory statistics, filtered PDF, CSV and JSON, and separate raw exports.
- Two-second nominal acquisition and a rolling 1,440-point minute history. Demo is isolated.

The inclusive pH 6–9 band is a screening reference from [PP 22/2021 Annex VI](https://lh.gunungkidulkab.go.id/wp-content/uploads/2024/08/97Lampiran-VI-Salinan-PP-Nomor-22-Tahun-2021.pdf#page=1), with an exception for naturally occurring peat-water conditions. pH alone cannot establish water safety. Three reported decimals do not establish accuracy.

## How to connect

| Where | How |
|---|---|
| First time (new ESP32) | Plug it in by USB, open the app in Chrome or Edge, then **Connect → Install firmware**. Only needed once. |
| Lab / at home | Plug the ESP32 into a laptop by USB-C, open the app in Chrome or Edge, then **Connect → USB cable** |
| In the field | Use **Show Wi-Fi password** on USB first. Join **pH-Monitor** and open **http://192.168.4.1/** directly. |

Choose the USB port manually and close other serial monitors first. The dashboard waits for valid readings before showing a connection. If readings stop for nine seconds, check diagnostics and copy the log. Use Reconnect if automatic recovery fails. Historical readings are separate from live values.

## Field workflow

1. Back up browser and board records separately. Check the computer or phone clock. USB initializes an unset clock automatically. Wi-Fi asks first. Inspect board time after power loss and before measuring.
2. Get **Show Wi-Fi password** over live USB. Copy it or reveal the offline QR code. The device generates its own password once. Normal updates and restarts preserve it in NVS. There is no edit key: **anyone on the same Wi-Fi can change the calibration or delete the history**. Use only trusted networks. The password is sensitive, including on the clipboard and in any external serial terminal. Never publish it. A physical USB operator can explicitly replace the hotspot password by sending the exact line `RESET_AP_PASSWORD_CONFIRM` at 115200 baud. This disconnects Wi-Fi clients. Retrieve it again over USB. A full device erase destroys all stored secrets and research data.
3. **Pause qualification before putting probes in buffers.** Record the previous calibration and check probe response and voltage direction independently using identified solutions. Follow the temperature instructions below. Capture 6.86, 4.01 and 9.18 in order within 30 minutes. Keep the probes still for about a minute in each buffer before capturing. Enter **rise** or **fall** according to the independently observed voltage trend as pH increases. Stop on mismatch. The previous set stays active until a complete set saves. A restart discards pending captures.
4. Choose **Check reference buffer** in a separate known 4.01 or 9.18 solution. Enter the bottle value only after your own acceptance criteria pass. The additional ±0.20 pH screen catches gross errors only. Complete field confirmation within ten minutes. Use an independent standard and record the expected and actual pH, temperature, uncertainty and acceptance criterion in your field log. Software cannot identify bottles or prove physical accuracy. Move to the field sample and let both probes settle. Only then choose **Confirm field readiness**. Repeat after restart, recalibration, clock discontinuity, flat signal or lost temperature (five missed readings in a row). Wait for the next stable measurements. Pause again before further checks.
5. The electrical screen uses six samples spanning at least eight seconds in the dashboard, a maximum 0.020 V span and a flat warning after 16 unchanged samples. A buffer capture also needs 30 samples (60 s) whose first and last six-sample averages differ by at most 0.010 V, so a slow probe has time to settle. It cannot detect every open, drifting or noisy probe. New calibration requires three temperatures within a 1 °C span, a consistency screen based on twice the [DS18B20 nominal ±0.5 °C accuracy](https://www.analog.com/media/en/technical-documentation/data-sheets/DS18B20.pdf) near 25 °C. This does not set a chemical acceptance tolerance. Missing, stale and suspect 85 °C conversions disable compensation.
6. Save raw observations, calibration notes, solution lot and temperature tables, site identity and reference checks independently. Export before leaving the site.

## Data and reports

- Append **#debug** to the current dashboard URL without refreshing to access Raw JSON and USB archive. Remove the fragment to hide them. At 20,000 unsaved readings USB stops. Save Raw JSON before closing the tab.
- **USB** appends individual rows to IndexedDB on this origin. The view shows the latest 20,000 (about 11 h 7 min at full cadence). **USB archive** downloads the combined stored rows, including valid legacy browser readings. Storage depends on browser quota, site retention and user settings. An export needs enough memory for the selected data. Avoid concurrent recording tabs. Concurrent writes append instead of replacing an entire history. Clear affects the v1.6 archive across tabs and leaves legacy storage untouched.
- **Wi-Fi** uses the board’s rolling minute log for count, extrema and reports. A minute row is one observation, not an average. The graph also overlays up to 1,800 recent live frames. Export frequently, since the oldest minute samples roll out after roughly a day. Missed ticks are skipped. USB and Wi-Fi therefore cover different observations.
- **Raw JSON** captures the current view including excluded readings, recent delayed diagnostics and unsaved USB rows, or the Wi-Fi minute, undated and live series separately. Pending rows may overlap the current view. Treat device, boot and sequence together as the observation key. Delayed diagnostics retain the latest 1,800. A malformed packet may be rejected before a row exists. Monitor rejected counts and sync warnings. Undated records also have a separate CSV.
- **Report** offers operator-checked rows or exploratory data including unverified rows. Neither includes pH outside 0–14. Operator-checked reports exclude missing checks, calibration, settling, temperature faults, missing clock, extrapolation, legacy records, repeated observations and flagged clock changes. USB adds its own stability screen. An operator confirmation is only an attestation. Do not leave measurement qualification enabled during buffer work.
- Overview statistics and chart cover the selected scope. Filtered row counts and sample mean describe the filter. CSV, JSON and PDF use the filtered sort order. The preview stops at 300. The arithmetic mean and percentages weight observations equally. They do not measure time spent in a band or the chemistry of mixed water. CSV timestamps are UTC. JSON adds local display time and Unix milliseconds. PDF data pages use UTC. Inspect acquisition order, boot and clock segments before analysis.
- Flags are additive. 1 unchecked, 2 calibration, 4 settling, 8 temperature fault, 16 flat, 32 unsynchronized at acquisition, 64 outside calibration, 128 legacy, 256 ATC active, 512 clock step. A retroactively dated point retains its unset-clock flag. Device ID is a random installation identifier. Revision fingerprints the stored calibration. Preserve a separate record of the actual voltages and conditions.
- Demo is available only inside the #debug panel while disconnected. Leaving debug mode stops simulation and restores the prior readings and calibration. Old sampling archives remain untouched and have no viewer. Export any older named sessions from an existing v1.4 tab before refreshing it.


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

The four-part installer on the default 4 MB ESP32 layout skips NVS and LittleFS. Confirm v1.6.5 over USB, retrieve the new hotspot password and forget the old network entry if necessary. Never use a merged image for this update. A changed partition layout or an explicit erase can destroy data.

The firmware reads existing calibration keys. It imports the newest 1,440 valid legacy rows into the active log while retaining the original file. Legacy rows are unverified. New 48-byte records include CRC, sequence and qualification metadata. A failed mount only formats an entirely blank known history partition. Partial tails and corrupt complete rows are skipped with a warning. Damaged modern files are copied and verified before replacement. If preservation fails, export volatile data before power loss. Active board clear leaves legacy and recovery files intact. If the board cannot use its storage, the Wi-Fi dashboard warns and **Clear** offers a repair instead. Repair erases all history storage, including legacy and recovery files, and keeps calibration and credentials. A downgrade cannot read the new format or merge intervening observations.

## Before field day

- **Calibration** — USB and WiFi use the ESP32’s saved calibration. Only a buffer capture or confirmed reset changes it. A calibration stored solely in an older browser is not copied automatically.
- **Temperature** — Use fresh buffers near 25 °C at the same stabilized temperature, with both probes immersed. Follow the buffer certificate. The firmware uses nominal 4.01, 6.86 and 9.18 values, so avoid calibrating where the certified values differ materially. Rinse between solutions. Verify compensation is on. Older calibrations without reference temperature can still display raw results.
- **Clock** — Open the dashboard over WiFi or connect over USB after every power cycle. Check your phone or laptop clock first, and use **Correct clock** if the board differs. The ESP32 dates earlier readings from the same boot once time is available. It cannot recover exact dates from a previous unsynchronized boot. Those samples are available on the WiFi dashboard as a separate CSV while retained in the rolling log.
- **Reports** — The USB view keeps browser samples. WiFi shows the board’s minute log. Save a report before the rolling log replaces older readings.

The firmware uses the ideal Nernst slope approximation around pH 7. It multiplies the difference from pH 7 by the calibration temperature in kelvin divided by the current temperature in kelvin. Without a valid DS18B20 reading or reference temperature, it uses the original calibrated result. This corrects the estimated electrode response at the sample temperature. It does not convert the water’s chemistry to 25 °C or adjust the certified buffer values. See [Hamilton’s description of real electrode behavior](https://www.hamiltoncompany.com/knowledge-base/article/the-isopotential-point-of-ph-sensor).

## Firmware build

The [Arduino sketch](firmware/ph_monitor/ph_monitor.ino) uses ESP32 Dev Module, Arduino ESP32 core 4.0.0, OneWire 2.3.8 and DallasTemperature 4.0.6. With those installed, run `python firmware/build.py` from the repository root using Python 3.10+ and Arduino CLI. It compresses index.html into the firmware, verifies image checksums and partition layout, and packages the four manifest files without flashing a device. It refuses to package a sketch with your own Wi-Fi filled in, because the install files are public.

### Regression tests

Run from the repository root. None of the scripts open a physical serial port. GitHub Actions runs all of them on every push.

- `python tests/firmware.py` uses a host C++17 compiler (or the ZIG environment variable pointing at Zig) with simulated storage and time.
- `python tests/dashboard.py` needs Chrome and Python packages playwright, pymupdf, pillow and zxing-cpp. It intercepts network requests and uses temporary browser contexts.
- `python tests/release.py` validates local packaging. Add `--live` to compare GitHub Pages after deployment.

The core dashboard and exports work locally without external libraries. First installation needs HTTPS, internet and ESP Web Tools. Physical sensor validation and real power interruption tests remain necessary.

## Authors

Made by [Austurm](https://github.com/Austurm), with help from Claude (Anthropic).

## Debug sessions

Append `#debug` to the dashboard URL before reproducing an issue. **Save diagnostics JSON** captures the current status, counters and up to 60 recent events in UTC. Resetting counters or leaving debug mode discards the session without clearing measurements. The counters cover this tab only.

- Compare frame age and interval with retries, repeated polls, invalid inputs and timeouts. A sequence gap estimates missed sequence numbers. It does not establish permanent data loss.
- Check pending browser writes, conflicts, board storage and recovery status before reloading. An open archive does not guarantee successful writes.
- For a bug report, include the diagnostics file, expected behavior and reproduction steps. The diagnostics file omits credentials, device identifiers, raw packets and measurement history. Raw JSON and USB archive are separate research data exports. Review them before sharing.
- Run `python tests/debug.py` with Playwright and Chrome to test the debug panel in an isolated browser.
