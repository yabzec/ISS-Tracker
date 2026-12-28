# ISS Tracker — firmware

Firmware for an e-paper ISS tracker mounted on a Lego ISS model. A Seeed XIAO
ESP32-C3 computes the station's position offline with SGP4 every 5 minutes,
draws it on a 2.13" e-paper world map and goes back to deep sleep. WiFi is used
only to sync the clock, refresh the orbital elements (TLE) and send a
low-battery alert to Home Assistant.

Wiring diagram: `schema-iss-tracker.svg`.

## Hardware

| Part | Notes |
|---|---|
| Seeed XIAO ESP32-C3 | external antenna |
| WeAct 2.13" e-paper, B/W, 250×122, SSD1680 | driven with `GxEPD2_213_B74` |
| 3.7 V LiPo with protection | on the BAT+/BAT− pads, charged via the XIAO USB-C |
| Battery divider | BAT+ → 470 kΩ → D0 → 470 kΩ → BAT−, 100 nF from D0 to GND |

| XIAO pin | GPIO | Connected to |
|---|---|---|
| D8 | 8 | display SCL (CLK) |
| D10 | 10 | display SDA (DIN) |
| D1 | 3 | display CS |
| D2 | 4 | display D/C |
| D3 | 5 | display RES |
| D4 | 6 | display BUSY |
| D0 | 2 | battery divider midpoint (ADC) |
| D9 | 9 | not connected (BOOT strapping pin) |

## Repository layout

```
platformio.ini              board, libraries, partition table, build flags
include/config.h            pins, thresholds, intervals, network
include/secrets.h           WiFi, webhook ID, OTA password, home position (not versioned)
include/world_map.h         250×100 1-bit world map (generated)
src/main.cpp                wake cycle, persistent state, SGP4 propagation
src/net.cpp                 WiFi, NTP, TLE download, low-battery webhook
src/battery.cpp             ADC reading, LiPo voltage → percent curve
src/ui.cpp                  screen layout and e-paper refresh
src/ota.cpp                 ArduinoOTA listen window
tools/ota.sh                OTA upload through the home server
tools/gen_map.py            regenerates include/world_map.h
homeassistant/iss_tracker.yaml   reference Home Assistant configuration
```

## How it works

Each wake-up runs `setup()` once and ends in deep sleep:

1. **Display init.** After a timer wake-up the last frame, kept in RTC memory,
   is loaded into the controller as the "previous" image so the partial
   refresh clears whatever moved.
2. **Battery.** Read with WiFi off (16-sample average). Below 3.4 V the
   "Batteria scarica" screen is shown and the device sleeps for 1 h. A reading
   under 1 V means no battery (USB only) and disables battery handling.
3. **Network, only when needed.** NTP every 2 h, TLE every 24 h, or a pending
   low-battery alert. Failed attempts are retried at most once per hour. With no
   valid time or TLE the "Nessuna rete" screen is shown and the device retries
   in 10 minutes.
4. **SGP4.** Current position plus a track from −30 to +60 minutes (2-minute
   steps), sunlight and visibility from home.
5. **Draw.** Partial refresh, full refresh every 12 cycles (~1 h).
6. **OTA window.** Only after a cold boot (power-on or RESET): ArduinoOTA
   listens for 60 s.
7. **Deep sleep** until 5 minutes after the start of the cycle.

State that must survive deep sleep (TLE, last sync times, wake counter, alert
state, last frame) lives in `RTC_DATA_ATTR` variables and is reset on every
cold boot.

### Screen

- Map: equirectangular, 80° N to 64° S. Small dots for the past track, larger
  dots for the future track, a cross for home, the ISS icon at the current
  position.
- Row 1: latitude/longitude, altitude (km), speed (km/h), battery.
- Row 2: `AL SOLE`, `IN OMBRA` or `VISIBILE DA CASA!`; time of the last update,
  prefixed with `!` when the TLE is older than 3 days.

### Network

- The TLE is downloaded over plain HTTP from Home Assistant
  (`http://server.home.arpa:8123/local/iss_tle.txt`) and accepted only if both
  line checksums are valid. TLS is compiled out (`HTTPCLIENT_NOSECURE`).
- Low-battery alert: below 10% the device connects right away and sends
  `POST /api/webhook/<HA_WEBHOOK_ID>` with `{"battery": <pct>, "mv": <mV>}`.
  It is sent once and re-armed when the charge goes back above 20%. If the
  network is down it is retried at most once per hour.

## Configuration

### `include/secrets.h`

Not versioned. Create it with:

```c
#pragma once
#define WIFI_SSID     "..."
#define WIFI_PASS     "..."
#define HA_WEBHOOK_ID "..."   // must match the Home Assistant automation trigger
#define OTA_PASSWORD  "..."
#define HOME_LAT      0.0     // home latitude, decimal degrees
#define HOME_LON      0.0     // home longitude, decimal degrees
```

### `include/config.h`

| Setting | Default | Meaning |
|---|---|---|
| `UPDATE_INTERVAL_S` | 5 min | screen update interval |
| `NTP_INTERVAL_S` | 2 h | clock resync |
| `TLE_INTERVAL_S` | 24 h | TLE refresh |
| `NET_RETRY_S` | 1 h | minimum delay between failed network attempts |
| `FULL_REFRESH_EVERY` | 12 | one full refresh every N cycles |
| `BAT_EMPTY_MV` | 3400 | "battery empty" screen threshold |
| `BAT_LOW_PCT` / `BAT_LOW_RESET_PCT` | 10 / 20 | alert threshold / re-arm threshold |
| `HOME_ALT_M` | 5 | home altitude (m), for visibility |
| `HA_BASE_URL` | `http://server.home.arpa:8123` | Home Assistant base URL |
| `HOSTNAME` | `iss-tracker` | DHCP and OTA hostname |
| `OTA_WINDOW_S` | 60 | OTA listen time after a cold boot |

### `.env` (project root, not versioned)

```
ISS_OTA_SSH=user@server.home.arpa
SERVER_PASSWORD=...
```

`ISS_OTA_SSH` is the SSH destination of the home server, required by
`tools/ota.sh`. `SERVER_PASSWORD` is optional and used through `sshpass`:
without it, ssh falls back to keys or an interactive prompt.

## Build

```bash
pio run
```

Libraries (fetched by PlatformIO): `zinggjm/GxEPD2`, `Hopperpop/Sgp4-Library`.
The partition table is `min_spiffs.csv` (two 1.875 MB app slots, needed for
OTA).

## Flashing

### OTA (normal way)

```bash
tools/ota.sh
```

The script builds the firmware, copies `firmware.bin` and `espota.py` to a
temporary directory on the server over SSH, and runs `espota.py` from there.
Press RESET on the tracker when asked: it listens for 60 s after a cold boot.
The tracker connects back to the server on TCP 40000 to download the image, so
that port must be open on the server for the tracker's address.

| Variable | Default |
|---|---|
| `ISS_OTA_SSH` | from `.env` |
| `ISS_OTA_HOST` | `iss-tracker.home.arpa` |
| `ISS_OTA_WAIT_S` | `120` |
| `ISS_OTA_PORT` | `40000` |

### USB

```bash
pio run -t upload
```

During deep sleep the USB port disappears. To enter download mode hold
**BOOT**, press and release **RESET**, then release BOOT; press RESET again
after flashing.

To flash from a machine without PlatformIO, build a single image and write it
at offset 0 with `esptool`:

```bash
B=.pio/build/xiao_esp32c3
~/.platformio/packages/tool-esptool/esptool --chip esp32c3 merge-bin \
  -o iss-tracker-full.bin --flash-mode dio --flash-freq 80m --flash-size 4MB \
  0x0 $B/bootloader.bin 0x8000 $B/partitions.bin \
  0xe000 ~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin \
  0x10000 $B/firmware.bin

esptool --chip esp32c3 --port /dev/ttyACM0 write-flash 0x0 iss-tracker-full.bin
```

The merged image embeds `secrets.h`, WiFi password included.

## Home Assistant

`homeassistant/iss_tracker.yaml` contains three blocks:

1. a `shell_command` for `configuration.yaml` that downloads the ISS TLE from
   Celestrak into `/config/www/iss_tle.txt` (served by HA at `/local/`);
2. an automation that runs it daily at 03:17 and at HA start;
3. an automation triggered by the webhook (`POST`, local only) that sends a
   push notification to the phone and a persistent notification.

`/config/www` must exist when Home Assistant starts, otherwise `/local/` is not
served.

## Regenerating the world map

```bash
pip install global-land-mask numpy pillow
python tools/gen_map.py
```

Writes `include/world_map.h`. Size and latitude range must match `MAP_W`,
`MAP_H`, `MAP_LAT_TOP` and `MAP_LAT_BOTTOM` in `config.h`.

## License

Copyright (C) 2026 yabzec

Released under the [GNU General Public License v3.0](LICENSE). Dependencies keep
their own licenses, among them GxEPD2 (GPL-3.0) and Sgp4-Library (MIT).
