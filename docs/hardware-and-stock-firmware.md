# Hardware and stock firmware

Reference notes for the Rotrics Nextube and its stock firmware 1.2.1, collected
while writing the [open firmware](../README.md). You don't need any of this to
install or use the open firmware.

- [Hardware](#hardware)
- [Flash layout](#flash-layout)
- [What is wrong with the stock firmware](#what-is-wrong-with-the-stock-firmware)
- [Stock firmware internals](#stock-firmware-internals)
- [Stock HTTP API](#stock-http-api)
- [How this was reverse engineered](#how-this-was-reverse-engineered)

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

Stock partition table (identical in this project's [`firmware/partitions.csv`](../firmware/partitions.csv)):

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

The HTTP API ([below](#stock-http-api)) has **no authentication**. Anyone on the same network can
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

