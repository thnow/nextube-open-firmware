# Nextube Open Firmware

An open replacement firmware and documentation for the **Rotrics Nextube**, an
ESP32-based desk clock with six small IPS displays that imitate Nixie tubes.

Rotrics no longer actively maintains the device. The official desktop clients
(Windows/macOS) are outdated, there is no Linux client, and the clock does not
handle daylight saving time. This project documents what the stock
firmware does, based on reverse engineering of firmware 1.2.1. It also provides
a firmware that runs **side by side** with the stock one. You can switch back
at any time.

> **Status: early, but working.** Clock with the stock themes, correct local
> time with DST, a web UI with Wi-Fi setup, touch pads, LEDs, night mode and
> OTA updates with rollback run on real hardware. No desktop client is needed.
> This project is not affiliated with Rotrics. Use at your own risk. Make a full
> flash backup first (see below).

---

## Contents

- [Hardware](#hardware)
- [Flash layout](#flash-layout)
- [What is wrong with the stock firmware](#what-is-wrong-with-the-stock-firmware)
- [Stock firmware internals](#stock-firmware-internals)
- [Stock HTTP API](#stock-http-api)
- [Back up your device first](#back-up-your-device-first)
- [Building and flashing this firmware](#building-and-flashing-this-firmware)
- [First setup and web UI](#first-setup-and-web-ui)
- [Touch pads, LEDs and night mode](#touch-pads-leds-and-night-mode)
- [Temperature and humidity](#temperature-and-humidity)
- [MQTT and Home Assistant](#mqtt-and-home-assistant)
- [Custom themes](#custom-themes)
- [Updates over Wi-Fi (OTA)](#updates-over-wi-fi-ota)
- [Configuration](#configuration)
- [Switching between stock and open firmware](#switching-between-stock-and-open-firmware)
- [Roadmap](#roadmap)
- [How this was reverse engineered](#how-this-was-reverse-engineered)
- [Legal](#legal)

---

## Hardware

| Part | Details |
|---|---|
| MCU | ESP32-D0WD-V3 (dual core, 240 MHz, Wi-Fi + BT), 40 MHz crystal |
| Flash | 16 MB, DIO, 80 MHz |
| USB | USB-C with a **CH340** USB-serial bridge (`1a86:7523`) |
| Displays | 6 × ST7735 IPS, **80 × 160** px, portrait |
| RTC | PCF8563 (I²C) |
| Sensor | SHT30 temperature / humidity (I²C) |
| LEDs | 6 × WS2812 RGB under the displays |
| Audio | Speaker on the ESP32 internal DAC |
| Buttons | 3 capacitive touch pads |

> **USB-C cable:** use a USB-A → USB-C cable. A USB-C ↔ USB-C cable is not
> detected at all. The board most likely lacks the CC pull-down resistors a
> C-to-C connection needs.

### Pinout

All values were recovered from stock firmware 1.2.1 (see
[How this was reverse engineered](#how-this-was-reverse-engineered)).

| Function | GPIO | Notes |
|---|---|---|
| SPI SCLK | 12 | shared by all six displays |
| SPI MOSI | 13 | |
| SPI MISO | (34) | not connected. **Must not be `-1`**: Arduino-ESP32 then falls back to the VSPI default MISO = GPIO19 (the backlight pin!) and makes it an input, so the backlight stays dark. Stock fw passes 34 (input-only, unused). |
| Display DC | 14 | |
| Display RST | 27 | shared |
| Display CS 1…6 | 33, 26, 21, 0, 5, 18 | one per display, driven manually (`TFT_CS = -1`) |
| Backlight | 19 | LEDC PWM, 25 kHz, 8 bit, **active low** |
| I²C SDA / SCL | 23 / 22 | 100 kHz; PCF8563 RTC + SHT30 |
| WS2812 data | 32 | 6 LEDs, GRB order, left to right |
| Speaker | 25 | internal DAC1 (`i2s_set_dac_mode(I2S_DAC_CHANNEL_RIGHT_EN)`) |
| Touch buttons | 4, 2, 15 | left, middle, right (T0, T2, T3): the metal inlays in the wood in front of the displays. Stock fw: Button2 with `isCapacitive = true` |

Display driver details: TFT_eSPI `ST7735_DRIVER`, `tft.begin(INITR_REDTAB160x80)`
(24 px column offset), rotation 0, SPI at 40 MHz. All panels are initialised at
once with every chip select pulled low.

Backlight: stock firmware computes `duty = 255 − brightness × 2.55`
(brightness 0…100; values above 100 are replaced with 60).

---

## Flash layout

Stock partition table (identical in this project's `firmware/partitions.csv`):

| Name | Type | Offset | Size | Content |
|---|---|---|---|---|
| nvs | data/nvs | `0x009000` | 20 KB | ESP-IDF NVS |
| otadata | data/ota | `0x00e000` | 8 KB | selects the boot slot |
| app0 | app/ota_0 | `0x010000` | 4.5 MB | **stock firmware** |
| app1 | app/ota_1 | `0x490000` | 4.5 MB | empty on stock devices, **used by this firmware** |
| spiffs | data/spiffs | `0x910000` | 6.9 MB | actually **LittleFS** (block size 4096) |

The filesystem contains:

- `/config.json`: all settings, including Wi-Fi SSID/password and API keys in **plain text**
- `/images/themes/<Theme>/…`: one pre-rendered **80×160 baseline JPEG per digit**
  (`Numbers/0.jpg` … `9.jpg`), plus `AMPM/`, `MutiInfo/` etc. 16 themes ship
  with the device (NixieOY, FlipClock, LightFuture, DotMatrix…, …).
- `/images/system/…`: boot animation, setting icons
- `/audio/…`: alarm and timer sounds (MP3/WAV)

---

## What is wrong with the stock firmware

### Time zone and daylight saving time

The desktop client sends the time zone as a **fixed number of seconds**:

```js
time_zone: new Date().getTimezoneOffset() * -60   // e.g. 3600 in winter in Central Europe
```

The firmware stores that value in `config.json` and has **no notion of DST
rules**. Each NTP sync writes `UTC + time_zone` into the RTC, as local time.
The clock is one hour off after every DST change, until someone saves the
settings again from a computer that already switched.

### NTP without validation

The stock firmware uses the Arduino [`NTPClient`](https://github.com/arduino-libraries/NTPClient)
library (server `pool.ntp.org`, local port 1337). `forceUpdate()` reads bytes
40–43 of whatever UDP packet arrives and reports success. There is no check of
packet length, mode, stratum, leap indicator or Kiss-o'-Death. A rate-limited or
broken reply can therefore write a bogus time into the RTC, for example year
2036 for an all-zero timestamp. The wrong time stays there until the next
successful sync.

Sync schedule: first sync 8 s after boot, then every **10 minutes**. A failed
sync is retried after 30 s. A failed sync also logs the misleading message
`xQueueSend to xQueueButton failed.` (copy & paste bug).

### Security

The HTTP API (below) has **no authentication**. Anyone on the same network can
upload or delete files, read `config.json` (Wi-Fi password, API keys), and
install new firmware.

### Desktop client

The Electron client (v0.0.2, Electron 16, Vue 3) finds the device by
TCP-connecting to port 80 on every address of the local /24 network. It ships
shared YouTube Data API and OpenWeatherMap keys that are compiled into the app.
Those are likely to hit their quotas or be revoked.

---

## Stock firmware internals

Firmware 1.2.1 (build date 2022-06-12) is an **Arduino-ESP32 2.0.x / ESP-IDF
v4.4** application built with PlatformIO. It uses these libraries:

| Purpose | Library |
|---|---|
| Displays | TFT_eSPI (ST7735) + JPEG decoding |
| Time | NTPClient, RTClib (PCF8563; a second RTC type is selectable via `rtc_type`) |
| Buttons | Button2 (capacitive) |
| Audio | ESP8266Audio (`AudioOutputI2S` in internal-DAC mode) |
| Wi-Fi setup | AutoConnect (captive portal) |
| Config | ArduinoJson |
| Filesystem | LittleFS |

It runs one FreeRTOS task per function (`Task Display`, `Task Ntp`,
`Task Weather`, `Task YoutubeAndBili`, `Task Audio`, `Task Button`, `Task IIC`,
`Task Led`, `Task WifiServer`, `Task Configs`). They exchange data through
single-item queues ("mailboxes").

External services:

- Weather: `http://api.openweathermap.org/data/2.5/weather?q=…` (plain HTTP)
- YouTube subscribers: `https://www.googleapis.com/youtube/v3/channels?part=statistics&id=…`
- Bilibili followers: `https://api.bilibili.com/x/web-interface/card?mid=…`

### `config.json` keys

`ssid`, `password`, `rtc_type`, `apps` (list of `{name, app, theme, type, …}`),
`default_app_name`, `video_site`, `youtube_id`, `youtube_key`, `bili_uid`,
`weather_api_key`, `City`, `time_zone` (seconds), `temperature_formate`,
`clock_mode`, `volume`, `lcd_brightness`, `led_brightness`, `backlight_onoff`,
`backlight_mode`, `backlight_RGB`, `music_file`, `bell_file`, `tone_file`,
`timer_file`, `alarm_time`, `countdown_time`, `album_switch_time`,
`album_switch_step`, `pdro_len`, `pdro_sb_len`, `pdro_lb_len`, `pdro_lb_ival`
(Pomodoro), `info_du`, `info_lst`, `theme`.

---

## Stock HTTP API

Port 80, no authentication, JSON responses (`{"status": "OK"}` / `{"status": "FAIL"}`).

| Method | Path | Purpose |
|---|---|---|
| POST | `/api/ping` | liveness check (`{"status":"OK","msg":"I am Nextube."}`) |
| GET | `/api/firmwareVersion` | firmware version |
| GET | `/api/hardwareVersion` | hardware version |
| POST | `/api/settings` | update settings, JSON body |
| POST | `/api/button` | simulate a button, body `{"btn": …}` |
| POST | `/api/reset` | reboot |
| POST | `/api/update_firmware` | OTA update, multipart field `file` |
| GET | `/api/file/ls?path=…` | list directory |
| POST | `/api/file/upload?path=…` | upload, multipart field `file` |
| GET | `/api/file/download?path=…` | download |
| DELETE | `/api/file/delete?path=…` | delete |
| GET | `/api/file/df` | filesystem usage (`totalBytes`, `usedBytes`) |

`/api/settings` **merges**: the handler checks each key with `containsKey` and
only applies the keys that are present. So you can fix the DST offset on a
stock device without a desktop client:

```sh
# summer time in Central Europe (UTC+2)
curl -X POST http://<nextube-ip>/api/settings -d '{"time_zone": 7200}'
```

Run that from a cron job at each DST change if you stay on stock firmware.

---

## Back up your device first

Before you flash anything, dump the complete 16 MB flash. It contains the stock
firmware, the stock bootloader and all themes, so you can always restore the
exact original state. **The dump contains your Wi-Fi password and API keys.
Never publish it, and keep it outside this repository** (`.gitignore` also
excludes `backup/` and `*_full_*.bin` as a safety net).

```sh
# esptool >= 3 (pip install esptool, or the copy shipped with PlatformIO)
esptool.py --chip esp32 --port /dev/ttyUSB0 flash_id
esptool.py --chip esp32 --port /dev/ttyUSB0 --baud 921600 \
    read_flash 0 0x1000000 nextube_full_backup.bin
sha256sum nextube_full_backup.bin > nextube_full_backup.bin.sha256
```

Reading takes about 4 minutes at 921600 baud. To verify the dump, compare the
app slot with the official firmware image: `dd if=nextube_full_backup.bin
bs=1 skip=$((0x10000)) count=<size of firmware.bin>` must be byte-identical.

Full restore:

```sh
esptool.py --chip esp32 --port /dev/ttyUSB0 --baud 921600 \
    write_flash 0 nextube_full_backup.bin
```

---

## Building and flashing this firmware

Requirements: [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)
(or the VS Code extension) and Python 3.

```sh
cd firmware
pio run                 # build
pio run -t upload       # flash into slot app1 and boot it
pio device monitor      # serial log, 115200 baud
```

`pio run -t upload` is **overridden** in `platformio.ini`. It does not run
the usual esptool upload, which would overwrite the bootloader, the partition
table and the stock firmware in app0. Instead it calls
[`tools/nextube_slot.py`](tools/nextube_slot.py), which writes only:

- the app image to **app1** (`0x490000`)
- a fresh `otadata` (`0xe000`) that boots app1

The stock firmware, NVS and the filesystem are untouched.

### Features

- Initialises all six displays and the backlight
- Mounts the existing LittleFS **without ever formatting it**; reads defaults
  (Wi-Fi, theme, brightness, 12/24 h) from the stock `config.json`
- At boot, shows `1 2 3 4 5 6` on the displays for 1.5 s (display order check)
- Gets the time: RTC first, then **ESP-IDF SNTP** (validated replies, hourly
  resync, two servers). Local time comes from a **POSIX TZ string**, so DST
  switches automatically. Writes **UTC** back to the RTC after every sync.
- Shows HH MM SS using the theme's digit JPEGs (only changed digits are redrawn)
- Web UI with password, Wi-Fi setup access point with captive portal
- Touch pads (theme, brightness, LEDs, displays off, setup Wi-Fi), RGB LED
  effects, night mode
- Temperature and humidity (SHT30) with calibration, shown on the displays at
  an adjustable interval
- MQTT with Home Assistant discovery
- Custom themes: generate digits from a font or upload own images, in the browser
- OTA updates (browser upload or `pio`) with automatic rollback
- mDNS: `http://nextube.local/`

---

## First setup and web UI

### Setup access point

If no Wi-Fi network is configured, or the configured one can't be reached
within 60 s after a restart, the Nextube opens its own Wi-Fi network:

| Panel | Shows |
|---|---|
| 1 | `WiFi Setup` |
| 2 | Wi-Fi QR code (scan it with the phone camera to join) |
| 3 | network name `Nextube-XXXX` |
| 4 | the 8-digit key (new on every start of the AP) |
| 5 | `192.168.4.1` |

Join it, and the phone opens the setup page as a captive portal (otherwise
open `http://192.168.4.1/`). Set an admin password, press **Scan**, pick your
network, enter its password and press **Connect**. The page shows the new IP
address. The setup network turns off 30 s after the connection works, or
immediately with **Finish setup**.

While the AP serves a phone, the firmware does not scan or retry the home
network, because that makes the radio hop channels and drops the phone. The
network list on the setup page is scanned once, right before the AP opens.

If the home network goes away later (router restart), the clock keeps running.
After 60 s the setup AP opens in the background, and the firmware retries the
home network every 3 minutes while no phone is connected to the AP. The setup
screen only replaces the clock if the Nextube has not been connected since its
last restart.

### Web UI

Open `http://nextube.local/` (or the IP address). User name `admin`.

- Status: time, NTP, Wi-Fi, firmware version and slot, uptime
- Clock: theme, 12/24 h, brightness (live preview)
- LEDs: effect, colour per LED, brightness
- Night mode: time window, display brightness at night, LEDs off
- Temperature & humidity: current values, calibration, °C/°F, display interval
- MQTT / Home Assistant: broker, login, base topic, discovery, connection state
- Custom themes: editor with preview, list, use, delete
- Time: time zone (preselected from your browser) or any POSIX TZ string, NTP servers
- Wi-Fi: scan and connect
- Firmware update: upload a `firmware.bin`; it runs on trial with rollback
  (see [OTA](#updates-over-wi-fi-ota)). About 12 s for 1 MB.
- Admin password, restart

**Security model.** Plain HTTP on the local network, HTTP Basic auth. The
password is stored as a PBKDF2-HMAC-SHA256 hash (random salt, 4096 iterations)
in `/oss/settings.json`. Failed logins are slowed down.

- No password set yet: from the LAN only the status page and "set password"
  work (trust on first use). Set it right after installing.
- Clients connected through the setup AP are always trusted: they had to read
  the AP key off the panels, so they have physical access. **This is also the
  password reset:** if you forget the password, make the Nextube open its setup
  AP (for example, start it where your Wi-Fi is out of reach).
- The Wi-Fi password is stored in plain text in `/oss/settings.json`, like the
  stock firmware does in `config.json`. Anyone with USB access can read it.

### HTTP API

All endpoints take and return JSON (`Content-Type: application/json`).
Basic auth as above.

| Method | Path | |
|---|---|---|
| GET | `/api/status` | time, Wi-Fi, AP, version, slot, uptime, `climate` (corrected and raw temperature/humidity), `mqtt` (`connected`, `error`, `topic`) |
| GET | `/api/settings` | theme (+ list of themes), `hour24`, `brightness`, `tz`, `tz_name`, `ntp`, `leds` (`mode`, `brightness`, `colors` as `#rrggbb`), `night` (`enabled`, `start`, `end` as `HH:MM`, `brightness`, `leds_off`), `climate` (`temp_offset`, `hum_offset`, `fahrenheit`, `show`, `every`, `duration`), `mqtt` (`enabled`, `host`, `port`, `user`, `password` (write only; GET returns `password_set`), `base`, `discovery`) |
| POST | `/api/settings` | any subset of the above; `"save": false` applies without saving (brightness preview). All or nothing: if any field is invalid, nothing changes. |
| GET | `/api/wifi/scan` | `{"scanning":true}` while a scan runs, then `{"networks":[…]}` |
| POST | `/api/wifi` | `{"ssid","password"}`: save and connect |
| POST | `/api/password` | `{"password"}`: set or change the admin password (min. 8 characters) |
| POST | `/api/setup/finish` | close the setup AP now |
| POST | `/api/reboot` | restart |
| POST | `/api/update` | multipart upload of a `firmware.bin` |
| GET | `/api/themes` | all themes (`custom` flag), current theme, filesystem `total`/`used` |
| POST | `/api/themes/create` | `{"name"}`: new custom theme (letters, digits, `-`, `_`; max. 24) |
| POST | `/api/themes/upload?name=&digit=` | multipart field `file`: one digit, 80×160 baseline JPEG, max. 100 KB |
| POST | `/api/themes/finish` | `{"name","use"}`: check that all ten digits exist, make the theme visible |
| POST | `/api/themes/delete` | `{"name"}`: custom themes only |
| GET | `/api/debug/touch` | raw touch readings, baselines, pressed state |
| POST | `/api/debug/touchviz` | `{"seconds"}`: LEDs show live how strongly each pad reacts |
| POST | `/api/debug/leds` | `{"colors":[[r,g,b]×6],"seconds"}`: set the LEDs directly |

```sh
curl -u admin:PASSWORD http://nextube.local/api/status
curl -u admin:PASSWORD -H 'Content-Type: application/json' \
     -d '{"theme":"FlipClock"}' http://nextube.local/api/settings
curl -u admin:PASSWORD -F firmware=@firmware.bin http://nextube.local/api/update
```

### Test builds

```sh
# open the setup AP on every boot, as if no Wi-Fi were configured
PLATFORMIO_BUILD_FLAGS=-DNEXTUBE_FORCE_SETUP pio run -e ota -t upload
# same, but also join the configured network (AP closes 30 s later)
PLATFORMIO_BUILD_FLAGS="-DNEXTUBE_FORCE_SETUP -DNEXTUBE_FORCE_SETUP_KEEP_STA" pio run -e ota -t upload
```

Careful: with plain `NEXTUBE_FORCE_SETUP` the Nextube leaves your network on
every restart, so the next update has to go through the setup AP or USB.

---

## Touch pads, LEDs and night mode

### Touch pads

The three metal inlays in front of the displays are capacitive touch pads.

| Pad | Tap | Hold |
|---|---|---|
| Left | previous theme | darker (5 % steps, repeats while held) |
| Middle | LEDs on/off | 1 s: displays off/on · **8 s: open the setup Wi-Fi** |
| Right | next theme | brighter |

While the displays are off, or dimmed by night mode, the first touch only
wakes them (for 30 s in night mode) and does nothing else. A setup Wi-Fi opened
by touch shows the setup screen; tap any pad to close it again. It also closes
after 10 minutes without a connected phone. Changes made by touch are saved
after 5 s.

Measured on one device: a finger on a pad lowers the ESP32 touch reading by
45-85 % (idle noise below 3 %). The firmware counts a press at 30 % below the
pad's own baseline and a release only once the reading is back within 12 % for
100 ms. A resting finger gives a weaker, noisier signal than a tap, and with a
tighter release threshold a hold broke up into several taps. The baseline
follows slow drift while the pad is not touched. `POST /api/debug/touchviz`
shows the signal on the LEDs (red = signal, green = counted as pressed), which
helps if another device behaves differently.

### LEDs

Six WS2812 LEDs under the displays. Effects: off, static colours (one per LED),
breathing, rainbow. Brightness is perceptual (quadratic). The first start takes
over the stock settings (`backlight_onoff`, `backlight_mode`, `backlight_RGB`,
`led_brightness`). The stock "Spectrum" (music) mode is not implemented.

### Night mode

Between two times (the window may wrap past midnight) the displays use their
own brightness (0 = off), and the LEDs can go dark. It only takes effect once
the time is known (RTC or NTP).

---

## Temperature and humidity

An SHT30 on the I2C bus (address 0x44, or 0x45 on some boards) is read every
5 s (single shot, high repeatability, CRC checked).

**Calibration.** The sensor sits inside the case, next to the ESP32 and the
backlights, so it reads warm. On the author's device the reading was 1.9 °C
too high once the case had warmed up (the case was already warm, so readings
were stable a few minutes after a restart). Compare with a good reference
after the clock has been running for a while, then set:

- **Temperature correction**: reference minus displayed raw value, e.g. `-1.9`.
- **Humidity correction**: the relative humidity is first recomputed for the
  corrected temperature (same absolute humidity, Magnus formula). Raw 37.6 %
  at 25.0 °C becomes 42.2 % at 23.1 °C. Compare that with the reference
  (40.5 % here, so `-1.7`).

**Display.** Optional, every N seconds for M seconds (default 60/6, phase
shifted so it doesn't hide the minute change). Uses the theme's big digits and
its `MutiInfo` symbols: `[T][T][°C] [H][H][%]`. The % symbol is only 13×36
pixels, so it is enlarged three times. Themes without `MutiInfo` (Custom*)
fall back to plain text.

---

## MQTT and Home Assistant

Enter the broker in the web UI (for Home Assistant usually the Mosquitto
add-on: host `homeassistant.local`, port 1883, a Home Assistant user). With
discovery on, a device **Nextube** with these entities appears:

| Entity | Type | |
|---|---|---|
| Temperature, Humidity | sensor | calibrated values |
| LEDs | light (JSON schema) | on/off, RGB colour (applied to all six LEDs), brightness, effect `static`/`breath`/`rainbow` |
| Display brightness | number | 1-100 |
| Theme | select | all themes on the device |
| Displays | switch | panels on/off |
| Night mode | switch | night mode enabled |
| Wi-Fi signal | sensor (diagnostic) | dBm |
| Restart | button | |

Topics (`<base>` = `nextube/nextube_xxxxxx`, last three MAC bytes):

| Topic | |
|---|---|
| `<base>/status` | `online`/`offline`, retained, last will |
| `<base>/state` | JSON, on every change and every 60 s |
| `<base>/leds/state` | JSON light state |
| `<base>/{leds,brightness,theme,displays,night,restart}/set` | commands |
| `homeassistant/<component>/<id>/<object>/config` | discovery, retained; re-sent when Home Assistant publishes `homeassistant/status = online` |

```sh
mosquitto_pub -h homeassistant.local -u USER -P PASS -t nextube/nextube_xxxxxx/theme/set -m FlipClock
```

If the broker is unreachable the clock keeps running. Reconnects back off from
5 s to 2 min. A connection attempt blocks the main loop for at most about 2 s
(TCP connect) plus 3 s (MQTT handshake). If the broker host doesn't answer at
all, the seconds can stutter once per attempt. The MQTT password is stored in
plain text in `/oss/settings.json` (like the Wi-Fi password) and is never
returned by the API. No TLS (local broker assumed).

Tested with Home Assistant and its Mosquitto add-on: the device and
all entities appear automatically and sort into Controls, Sensors,
Configuration and Diagnostic. Also tested against Mosquitto 2.0 with a
scripted client: every command, a wrong password ("login rejected"), broker
outage and automatic reconnect.

---

## Custom themes

The web UI has a theme editor. Everything is rendered in the browser; the
Nextube only stores the finished images.

- **Generate from a font:** any font installed on the computer or phone,
  digit colour, background gradient, glow, size, optional frame.
- **Own images:** 10 images in any format and size. A file with a digit in its
  name (`3.png`) becomes that digit; the rest are used in alphabetical order.
  Fill (crop), fit (bars in a chosen colour) or stretch.

A theme is `/images/themes/<name>/Numbers/0.jpg … 9.jpg`, 80×160 pixels,
**baseline** JPEG (the decoder can't read progressive JPEGs). The device checks
every upload (JPEG, baseline, exact size, max. 100 KB) before it replaces
anything. Digit 0 is uploaded last, so a theme only shows up once it is
complete. Themes created this way carry a marker file `.oss-theme`. **Only
those can be changed or deleted. The stock themes are read only.** Custom
themes have no `MutiInfo` symbols, so the temperature screen shows plain text
symbols with them.

**Space.** The stock themes use 6.5 of the 7.3 MB filesystem. About 700 KB are
free, 300 KB of which stay reserved for settings, which is enough for a few
custom themes (a generated one needs roughly 50–100 KB). Counting the used
space with `LittleFS.usedBytes()` takes about 4.5 s and blocks the filesystem,
so the firmware counts once in the background at boot and then keeps the
number up to date itself.

---

## Updates over Wi-Fi (OTA)

The first install of an OTA-capable build needs USB (see above). After that:

```sh
cd firmware
cp secrets.ini.example secrets.ini   # once; set your own password
pio run -e ota -t upload             # build and upload to nextube.local
```

- `secrets.ini` is git-ignored. The password is compiled into the firmware.
  **A build without a password has OTA disabled.** Device and upload must use
  the same password, so the first USB install must already contain it.
- The upload uses `espota` (ArduinoOTA, UDP/TCP 3232). The device connects
  back to your computer on a random TCP port, so a host firewall must allow
  incoming connections from the Nextube.
- Filesystem uploads over OTA are refused, so the themes can't be overwritten.
- The panels show `UPDATE` and the progress while uploading.

**Slots.** An OTA update always writes the *inactive* slot and then boots it.
Running from app1, the first OTA update therefore **overwrites the stock
firmware in app0**. After that, the open firmware alternates between app0 and
app1, and the previous version is always kept in the other slot. To get the
stock firmware back, flash the official `firmware.bin` over USB:
`tools/nextube_slot.py flash app0 firmware.bin`.

**Rollback.** The stock bootloader has no rollback support, so the firmware
does it itself: a freshly uploaded image runs *on trial*. If it reboots three
times before it has been up for 60 seconds, it switches back to the other slot
(the previous version) and restarts. This covers crashes and boot loops after
`setup()` has started. An image that hangs without rebooting, or crashes before
`setup()`, still needs USB (`nextube_slot.py boot app0|app1`).

To test the rollback, upload a build that aborts three seconds into every boot:

```sh
PLATFORMIO_BUILD_FLAGS=-DNEXTUBE_CRASH_TEST pio run -e ota -t upload
```

It should boot three times (`on trial, boot 1/3` … `3/3`) and then log
`trial failed, rolling back to <previous slot>`.

---

## Configuration

Normally everything is set in the [web UI](#web-ui). Under the hood:

1. `/config.json`: the stock settings. **Read only.** Used as defaults (Wi-Fi,
   theme, brightness, 12/24 h), so a device coming from the stock firmware
   works right away.
2. `/oss/settings.json`: this firmware's settings. The web UI writes only this
   file (atomically, via a temp file), and its values override `config.json`.
   Nothing outside `/oss` is ever written.

```json
{
  "tz": "CET-1CEST,M3.5.0,M10.5.0/3",
  "tz_name": "Europe/Berlin",
  "ntp": ["pool.ntp.org", "time.cloudflare.com"],
  "theme": "NixieOY",
  "brightness": 31,
  "hour24": true,
  "wifi": { "ssid": "…", "password": "…" },
  "admin": { "salt": "…", "hash": "…" }
}
```

`tz` is a POSIX TZ string, for example:

| Zone | TZ string |
|---|---|
| Europe/Berlin, Paris, Vienna, … | `CET-1CEST,M3.5.0,M10.5.0/3` (default) |
| Europe/London | `GMT0BST,M3.5.0/1,M10.5.0` |
| America/New_York | `EST5EDT,M3.2.0,M11.1.0` |
| America/Los_Angeles | `PST8PDT,M3.2.0,M11.1.0` |
| Asia/Shanghai | `CST-8` |

The web UI knows about 50 common zones. For anything else, choose "Custom" and
take the string from [posix_tz_db](https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv).

---

## Switching between stock and open firmware

```sh
python tools/nextube_slot.py --port /dev/ttyUSB0 status      # which slot boots
python tools/nextube_slot.py --port /dev/ttyUSB0 boot app0   # stock firmware*
python tools/nextube_slot.py --port /dev/ttyUSB0 boot app1   # open firmware*
python tools/nextube_slot.py --port /dev/ttyUSB0 flash app1 firmware.bin
```

\* As long as no OTA update of this firmware has been made; see
[Updates over Wi-Fi](#updates-over-wi-fi-ota).

Notes:

- The stock firmware stores **local** time in the RTC, this firmware stores
  **UTC**. Right after switching, the clock can be off by the UTC offset until
  the first NTP sync, which takes a few seconds once Wi-Fi is up.
- If you run a stock OTA update (`/api/update_firmware` or the desktop client)
  while the stock firmware runs from app0, it writes into **app1** and replaces
  this firmware. Flash it again afterwards.

---

## Roadmap

- [x] Hardware map, flash layout, stock API documented
- [x] Side-by-side installation with slot switching
- [x] Six displays with stock themes, correct local time incl. DST
- [x] OTA updates with password and automatic rollback
- [x] mDNS (`nextube.local`)
- [x] Web UI and HTTP API with authentication (settings, Wi-Fi, firmware upload)
- [x] Wi-Fi setup without the stock firmware (setup AP, QR code, captive portal)
- [x] Custom themes through the web UI (font generator, own images)
- [x] Touch pads, WS2812 LED effects, night mode
- [x] SHT30 temperature/humidity with calibration and display
- [ ] Weather
- [x] MQTT with Home Assistant discovery
- [ ] Optional HTTPS

---

## How this was reverse engineered

No source code was available, only the official `firmware.bin` (1.2.1) and the
desktop client installers.

- **Desktop client:** the NSIS installer contains an Electron `app.asar`.
  Its preload script contains all HTTP API calls and the esptool invocations
  (`write_flash 0x10000` for the app, `0x910000` for the filesystem image).
- **Firmware:** the ESP32 app image was split into segments (`esptool
  image_info`) and disassembled with [Capstone](https://www.capstone-engine.org/)
  6 (Xtensa). A small script finds functions by their `entry` instruction,
  resolves `l32r` literals to strings and builds call graphs. Pins were read
  from constant arguments at the call sites of `pinMode`, `digitalWrite`,
  `Wire.begin`, `SPI.begin`, `ledcSetup`/`ledcAttachPin` and the Button2
  constructor. The NTP behaviour was read directly from the `NTPClient` and
  `Task Ntp` code.
- **Device:** chip, flash size and partition table were read with esptool, and
  the filesystem was mounted from a flash dump with
  [littlefs-python](https://github.com/jrast/littlefs-python).

---

## Legal

This repository contains **no** vendor code, binaries, themes or audio. You need
your own device and, for restoring, your own flash backup. "Rotrics" and
"Nextube" are trademarks of their respective owners. This project is
independent and not endorsed by them.

License: [MIT](LICENSE). This covers the code and documentation in this
repository only, not the vendor firmware, themes or audio.
