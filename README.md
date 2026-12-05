# Nextube Open Firmware: alternative firmware for the Rotrics Nextube

![Nextube running the open firmware with the NixieOY theme](docs/nextube.jpg)

An open-source replacement firmware for the **Rotrics Nextube**, the ESP32
desk clock with six small IPS displays under glass domes that imitate Nixie
tubes ("the first hackable Nixie clock inspired modern display").

Rotrics no longer maintains the device. The desktop app *Nextube Studio*
(Windows/macOS) is outdated, there is no Linux version, the HTTP API has no
authentication, and the clock is one hour off after every daylight saving time
change. This firmware fixes that and needs no desktop app: everything runs in
the browser.

It installs **next to** the stock firmware, so you can switch back (see
[Going back to the stock firmware](#going-back-to-the-stock-firmware)).

> **Status:** in daily use on the author's device. All features below run on
> real hardware. This project is not affiliated with Rotrics. Use at your own
> risk, and make a full flash backup first.

### Problems this solves

- *The Nextube shows the wrong time / is one hour off after the clock change
  (DST, summer time, winter time).* Time zones with DST rules, NTP with checks.
- *The Nextube is a few seconds off / drifts.* Own NTP client with round-trip
  compensation and drift correction; typically within a few milliseconds.
- *Nextube Studio doesn't work, or there is no app for Linux.* Setup, themes
  and updates in the browser; install from any OS with Python.
- *The Nextube has to move to a new Wi-Fi network.* Setup network with a QR
  code on the displays.
- *I want the Nextube in Home Assistant.* MQTT with auto-discovery.
- *I want my own clock theme, a dimmer clock at night, or an HH:MM display.*
  Theme editor, night mode, clock faces.

---

## Contents

- [Features](#features)
- [Installation](#installation)
- [First setup](#first-setup)
- [Web UI](#web-ui)
- [Time accuracy](#time-accuracy)
- [Clock face and fun panel](#clock-face-and-fun-panel)
- [Touch pads, LEDs and night mode](#touch-pads-leds-and-night-mode)
- [Temperature and humidity](#temperature-and-humidity)
- [MQTT and Home Assistant](#mqtt-and-home-assistant)
- [Custom themes](#custom-themes)
- [Updates](#updates)
- [Going back to the stock firmware](#going-back-to-the-stock-firmware)
- [Security](#security)
- [HTTP API](#http-api)
- [Configuration files](#configuration-files)
- [Development](#development)
- [Roadmap](#roadmap)
- [Legal](#legal)

Hardware details, pinout, flash layout and the analysis of the stock firmware
are in [docs/hardware-and-stock-firmware.md](docs/hardware-and-stock-firmware.md).

---

## Features

- **Accurate time:** own NTP client that compensates the network delay,
  smooths small corrections instead of jumping, learns the clock's drift and
  sets the RTC to the true second. Time zones are POSIX TZ strings, so daylight
  saving time switches by itself. See [Time accuracy](#time-accuracy).
- **All stock themes**, theme switching by touch, 12/24 h, brightness
- **Two clock faces:** `HH MM SS`, or `HH : MM` with a blinking colon and a
  sixth panel with little animations and friendly messages
- **Web UI** with password, Wi-Fi setup through its own access point with a QR
  code on the displays (no app or desktop client needed)
- **Touch pads:** theme, brightness, LEDs, displays off, setup Wi-Fi
- **RGB LEDs:** static colours, breathing, rainbow
- **Night mode:** dim or switch off displays and LEDs at night
- **Temperature and humidity** with calibration, shown on the displays every
  few seconds if you want
- **MQTT** with Home Assistant discovery, including messages on the clock
- **Custom themes** made in the browser, from a font or your own images
- **Updates over Wi-Fi** (browser upload or PlatformIO) with automatic rollback
- `http://nextube.local/` via mDNS

Not implemented (yet): weather, YouTube/Bilibili counters, alarm, timer and the
other stock "apps", sound.

---

## Installation

You need the Nextube, a **USB-A → USB-C cable** (a USB-C ↔ USB-C cable is not
detected; the board lacks the resistors a C-to-C connection needs) and a
computer with Python 3. The USB chip is a CH340: Linux has the driver built in;
on Windows and older macOS versions you may have to install the CH340 driver.

The serial port is `/dev/ttyUSB0` on Linux, `/dev/cu.wchusbserial…` on macOS,
`COM3` or similar on Windows. Replace it in the commands below.

### 1. Back up the whole flash

The backup contains the stock firmware, the stock bootloader and all themes,
so you can always restore the exact original state.

```sh
pip install esptool
python -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 921600 \
    read_flash 0 0x1000000 nextube_full_backup.bin
```

This takes about 4 minutes. **The backup contains your Wi-Fi password and the
stock API keys in plain text. Never publish it.** Keep it somewhere safe outside
any git repository.

Full restore, should you ever need it:

```sh
python -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 921600 \
    write_flash 0 nextube_full_backup.bin
```

### 2. Install the firmware

**Option A: download a release** (no build tools needed). From the
[releases page](../../releases), download `nextube-oss-<version>.bin`,
`nextube_slot.py` and `SHA256SUMS`, then:

```sh
sha256sum -c SHA256SUMS        # optional: check the download
python nextube_slot.py --port /dev/ttyUSB0 flash app1 nextube-oss-<version>.bin
```

**Option B: build it yourself** with [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)
(or the VS Code extension):

```sh
cd firmware
cp secrets.ini.example secrets.ini   # optional: OTA password for `pio` updates
pio run -t upload                    # build, flash into slot app1, boot it
pio device monitor                   # serial log, 115200 baud
```

Both ways write only two things: the firmware into the free second app slot
(**app1**) and the boot selection (`otadata`). The stock firmware in app0, its
bootloader, the settings and the filesystem with the themes stay as they are.
`pio run -t upload` is overridden in `platformio.ini` to do exactly that
through [`tools/nextube_slot.py`](tools/nextube_slot.py); a plain esptool upload
would overwrite the bootloader and the stock firmware.

After the restart the displays show `1 2 3 4 5 6` for a moment, then the time.

---

## First setup

**Coming from the stock firmware**, the Nextube takes over the Wi-Fi network,
theme, brightness, 12/24 h and LED settings from the stock `config.json` and
joins your network right away. Open `http://nextube.local/` (or the IP address
from your router) and **set an admin password first**: until you do, anyone in
your network can.

**Without a configured network**, or if the configured one is not reachable
within 60 s after a restart, the Nextube opens its own Wi-Fi network and shows:

| Panel | Shows |
|---|---|
| 1 | `WiFi Setup` |
| 2 | Wi-Fi QR code: scan it with the phone camera to join |
| 3 | network name `Nextube-XXXX` |
| 4 | the 8-digit key (new each time the setup network opens) |
| 5 | `192.168.4.1` |

Join it, and the phone opens the setup page by itself (otherwise open
`http://192.168.4.1/`). Set an admin password, press **Scan**, pick your
network, enter its password and press **Connect**. The page shows the new
address. The setup network turns off 30 s after the connection works, or right
away with **Finish setup**.

You can also open the setup network later: hold the **middle pad for 8 s**. Tap
any pad to close it again; it also closes after 10 minutes without a phone.

If your home network goes away later (router restart), the clock keeps
running. After 60 s the setup network opens in the background, and the Nextube
retries your network every 3 minutes while no phone is connected to it. The
setup screen only replaces the clock if the Nextube hasn't been connected since
it was switched on.

---

## Web UI

Open `http://nextube.local/`, user name `admin`.

| Section | |
|---|---|
| Status | time, NTP offset and round trip, NTP server, clock drift, RTC, Wi-Fi, firmware version and slot, uptime, sensor, MQTT |
| Clock | theme, 12/24 h, brightness (live preview) |
| Clock face | layout, colon, fun panel, own messages, special days, send a message |
| Custom themes | editor with preview, list, use, delete |
| LEDs | effect, colour per LED, brightness |
| Temperature & humidity | current values, calibration, °C/°F, display interval |
| Night mode | time window, display brightness at night, LEDs off |
| MQTT / Home Assistant | broker, login, base topic, discovery, connection state |
| Time | time zone (preselected from your browser) or any POSIX TZ string, NTP servers |
| Wi-Fi | scan and connect |
| Firmware update | upload a `firmware.bin` |
| Device | admin password, restart |

---

## Time accuracy

The displays change on the second, typically within a few milliseconds of
true time (on a normal home network). How:

- **NTP done properly.** The firmware has its own NTP client instead of the
  ESP-IDF one, which ignores the network delay. Each poll sends four requests
  and uses the one with the shortest round trip; the offset is calculated from
  all four timestamps like `ntpd` does. Replies are checked strictly (origin
  timestamp, mode, stratum, leap indicator, Kiss-o'-Death), and the second
  server is used when the first fails.
- **No jumps.** Offsets below 128 ms are slewed (the clock runs slightly faster
  or slower until it is right); only larger ones, and the first sync after
  boot, set the time directly.
- **Drift correction.** The ESP32's crystal is off by some ppm. The firmware
  learns this error, corrects it continuously and keeps it across restarts.
  The poll interval grows from 64 s to 1024 s once the clock is stable.
- **RTC on the second.** The battery-backed RTC (PCF8563) only counts whole
  seconds. It is set after the first sync and every 6 hours, with its clock
  released so that it ticks on the true second boundary (the firmware measures
  and learns the exact moment). At boot the time is taken on the RTC's tick,
  so it is right to a few ms even without Wi-Fi. Before each write it
  measures how far the RTC drifted.
- **Wi-Fi power saving is off**, as it delays packets and would spoil the
  measurement.

The Status section shows the last offset and round trip, the server, the
learned drift and the RTC's error. A nearby server (your router, or a
regional `pool.ntp.org` zone such as `de.pool.ntp.org`) gives the best results.

---

## Clock face and fun panel

**Layouts:** `HH MM SS` (six digits) or `HH : MM` + fun panel. The colon uses
the theme's own images (`AMPM/colon.jpg` and the empty tube `AMPM/blank.jpg`,
which every stock theme has) and can blink every second.

**Fun panel.** The sixth panel shows a small animation and a short message
that changes every few minutes (adjustable) and fits the time of day:

| When | For example |
|---|---|
| Morning | steaming coffee cup "Good morning!", sun with sunglasses, rocket "Let's go!" |
| Noon | glass of water with bubbles "Drink some water", "Lunch time!" |
| During the day | winking smiley "Smile!", beating heart "You're awesome", cat "Meow!", star "Believe in yourself" |
| Friday, weekend | "Almost weekend!", "Weekend!" |
| Evening, night | "Time to relax", sleeping moon or cat with rising "Zzz" |
| 11:11 and 22:22 | shooting star "Make a wish!" |
| Holidays | Christmas tree with blinking lights (Dec 24–26), confetti (New Year's Eve, New Year's Day) |

Settings:

- **Colours:** *match the clock theme* (default) or *colourful*. Matching
  takes the theme's empty tube as background and draws everything in shades of
  the theme's main colour: orange glow for NixieOY, ink on paper for
  RetroPaper, yellow for DotMatrixY. The colours are read from the theme's
  images whenever the theme changes.
- **Language** of the built-in messages: English or German.
- **Own messages**, one per line; `|` forces a line break.
- **Special days**, one per line as `MM-DD text` (e.g. `12-03 Happy
  birthday, Anna!`): shown all day with a cake and a flickering candle.
- **Sixth panel:** animation + message, message only, or off.

**Messages.** Send a text from the web UI, `POST /api/message` or MQTT
(`<base>/message/set`, a *Message* text entity in Home Assistant, e.g. for
"Dinner is ready!" or "The washing machine is done"). It shows for 10 minutes
with a ringing bell; the clock switches to `HH : MM` meanwhile.

The built-in fonts only have ASCII characters, so German umlauts are drawn as
the base letter plus two dots. Animations run at about 12 frames per second
and pause while the panels are dark (night mode at 0 %, displays off).

---

## Touch pads, LEDs and night mode

### Touch pads

The three metal inlays in the wood in front of the displays are touch pads.

| Pad | Tap | Hold |
|---|---|---|
| Left | previous theme | darker (5 % steps, repeats while held) |
| Middle | LEDs on/off | 1 s: displays off/on · **8 s: open the setup Wi-Fi** |
| Right | next theme | brighter |

While the displays are off, or dimmed by night mode, the first touch only
wakes them (for 30 s in night mode) and does nothing else. Changes made by
touch are saved after 5 s.

Measured on one device: a finger on a pad lowers the ESP32 touch reading by
45–85 % (idle noise below 3 %). The firmware counts a press at 30 % below the
pad's own baseline and a release only once the reading is back within 12 % for
100 ms; a resting finger gives a weaker, noisier signal than a tap, and with a
tighter release threshold a hold broke up into several taps. The baseline
follows slow drift while the pad is not touched. If your pads behave
differently, `POST /api/debug/touchviz` shows the signal on the LEDs (red =
signal strength, green = counted as pressed).

### LEDs

Six RGB LEDs under the displays. Effects: off, static colours (one per LED),
breathing, rainbow. Brightness is perceptual (quadratic). The stock "Spectrum"
(music) mode is not implemented.

### Night mode

Between two times (the window may wrap past midnight) the displays use their
own brightness (0 = off), and the LEDs can go dark. It only takes effect once
the time is known (RTC or NTP).

---

## Temperature and humidity

The SHT30 sensor is read every 5 s.

**Calibration.** The sensor sits inside the case, next to the ESP32 and the
backlights, so it reads warm. On the author's device the reading was 1.9 °C
too high once the case had warmed up. Compare with a good reference after the
clock has been running for a while, then set in the web UI:

- **Temperature correction:** reference minus the raw value, e.g. `-1.9`.
- **Humidity correction:** the relative humidity is first recomputed for the
  corrected temperature (same absolute humidity, Magnus formula). Raw 37.6 %
  at 25.0 °C becomes 42.2 % at 23.1 °C. Compare that with the reference
  (40.5 % here, so `-1.7`).

**Display.** Optional, every N seconds for M seconds (default every 60 s for
6 s, shifted so it doesn't hide the minute change). Uses the theme's big digits
and its own `°C` and `%` symbols. Themes without those symbols (all custom
themes, and the stock `Custom*` ones) show plain text instead.

---

## MQTT and Home Assistant

Enter the broker in the web UI (for Home Assistant usually the Mosquitto
add-on: host `homeassistant.local`, port 1883, a Home Assistant user). With
discovery on, a device **Nextube** with these entities appears:

| Entity | Type | |
|---|---|---|
| Temperature, Humidity | sensor | calibrated values |
| LEDs | light | on/off, colour (all six LEDs), brightness, effect `static`/`breath`/`rainbow` |
| Display brightness | number | 1–100 |
| Theme | select | all themes on the device |
| Message | text | shown on the sixth panel for 10 minutes |
| Displays | switch | panels on/off |
| Night mode | switch | night mode enabled |
| Wi-Fi signal | sensor (diagnostic) | dBm |
| Restart | button | |

Topics (`<base>` = `nextube/nextube_xxxxxx`, the last three bytes of the MAC
address):

| Topic | |
|---|---|
| `<base>/status` | `online`/`offline`, retained, last will |
| `<base>/state` | JSON, on every change and every 60 s |
| `<base>/leds/state` | JSON light state |
| `<base>/{leds,brightness,theme,displays,night,restart}/set` | commands |
| `<base>/message/set` | text for the fun panel, or `{"text": "…", "minutes": 10}`; empty clears |
| `homeassistant/<component>/<id>/<object>/config` | discovery, retained; sent again when Home Assistant publishes `homeassistant/status = online` |

```sh
mosquitto_pub -h homeassistant.local -u USER -P PASS -t nextube/nextube_xxxxxx/theme/set -m FlipClock
```

If the broker is unreachable, the clock keeps running and reconnects with a
backoff from 5 s to 2 min. If the broker host doesn't answer at all, the
seconds can stutter once per attempt (a connection attempt blocks for up to
about 5 s). No TLS: a broker in the local network is assumed.

Tested with Home Assistant and its Mosquitto add-on, and against Mosquitto 2.0
with a scripted client (every command, wrong password, broker outage,
reconnect).

---

## Custom themes

The web UI has a theme editor. Everything is rendered in the browser; the
Nextube only stores the finished images.

- **Generate from a font:** any font installed on the computer or phone,
  digit colour, background gradient, glow, size, optional frame.
- **Own images:** 10 images in any format and size. A file with a digit in its
  name (`3.png`) becomes that digit; the rest are used in alphabetical order.
  Fill (crop), fit (bars in a chosen colour) or stretch.

A theme is a folder `/images/themes/<name>/Numbers/` with `0.jpg` … `9.jpg`,
80×160 pixels, **baseline** JPEG (the decoder can't read progressive JPEGs).
The Nextube checks every upload (JPEG, baseline, exact size, max. 100 KB)
before it replaces anything. Only themes made this way (marked by a file
`.oss-theme`) can be changed or deleted; **the stock themes are read only.**
Generated themes also get a colon and an empty tube (`AMPM/colon.jpg`,
`AMPM/blank.jpg`) for the `HH : MM` layout; with own images the clock draws two
grey dots instead.

**Space is limited.** The stock themes use 6.5 of the 7.3 MB filesystem. About
700 KB are free, 300 KB of which stay reserved for settings. A generated theme
needs roughly 50–100 KB, so a few fit.

---

## Updates

**In the browser:** *Firmware update* in the web UI, upload a `firmware.bin`
(from a release, or `firmware/.pio/build/nextube/firmware.bin`). About 12 s for
1 MB.

**With PlatformIO** (only for builds with an OTA password, see
[Development](#development)):

```sh
cd firmware
pio run -e ota -t upload   # build and send to nextube.local
```

The panels show `UPDATE` and the progress while uploading.

**Slots.** An update always writes the *inactive* app slot and then boots it.
The first update after the USB install therefore **overwrites the stock
firmware in app0**. From then on the firmware alternates between app0 and
app1, and the previous version stays in the other slot.

**Rollback.** A freshly installed version runs *on trial*. If it restarts three
times before it has been up for 60 seconds, the Nextube switches back to the
previous version by itself. (The stock bootloader has no rollback support, so
the firmware does this itself.) A version that hangs without restarting, or
crashes before its setup code runs, still needs USB:
`python tools/nextube_slot.py boot app0` (or `app1`).

---

## Going back to the stock firmware

**Before the first update** the stock firmware is still in app0:

```sh
python tools/nextube_slot.py --port /dev/ttyUSB0 status      # which slot boots
python tools/nextube_slot.py --port /dev/ttyUSB0 boot app0   # stock firmware
python tools/nextube_slot.py --port /dev/ttyUSB0 boot app1   # open firmware
```

**After an update** it has been overwritten. Restore your full backup (see
[Installation](#1-back-up-the-whole-flash)), or flash the official stock
`firmware.bin` into app0:
`python tools/nextube_slot.py --port /dev/ttyUSB0 flash app0 firmware.bin`.

Notes:

- The stock firmware keeps **local** time in the RTC, this firmware keeps
  **UTC**. Right after switching, the clock can be off by the UTC offset until
  the first NTP sync, a few seconds after Wi-Fi is up.
- The open firmware never writes outside its own folder `/oss` (and the custom
  theme folders), so the stock settings in `/config.json` are unchanged.
- A stock firmware update (desktop client or `/api/update_firmware`) running
  from app0 writes into app1 and replaces this firmware.

---

## Security

The stock firmware has no authentication at all. This one:

- **Admin password** with HTTP Basic auth, stored as PBKDF2-HMAC-SHA256 (random
  salt, 4096 iterations) in `/oss/settings.json`. Failed logins are slowed down.
- **No password set yet:** from the local network only the status and "set
  password" work (trust on first use). Set it right after installing.
- **Setup network = physical access.** Clients of the setup network are always
  trusted, because its key is only shown on the displays. **This is also the
  password reset:** hold the middle pad for 8 s, join the setup network and set
  a new password.
- **Cross-site requests are blocked:** every `POST` needs the header
  `X-Nextube: 1`. A web page in your browser can't send it to the clock, so it
  can't change settings or upload firmware, even while you are logged in. The
  page can't be embedded in frames.
- **OTA through PlatformIO** needs its own password, compiled into the
  firmware. Release builds have it switched off; updates through the web UI
  need the admin password.

Limits you should know:

- Plain HTTP. In your own network that is the usual trade-off for a device like
  this, but anyone who can read your network traffic can read the password.
- The Wi-Fi and MQTT passwords are stored in plain text in
  `/oss/settings.json`, like the stock firmware does in `config.json`. Anyone
  with USB access can read them.
- The setup network key has 8 digits. Someone close by who records a phone
  joining could crack it offline and then use the setup network while it is
  open. Keep setup sessions short (**Finish setup**).
- MQTT commands are trusted: whoever may publish to the Nextube's topics on
  your broker can switch displays, LEDs, theme, brightness and night mode and
  restart it, but not change Wi-Fi, passwords or firmware.
- A device in your network can make the Nextube unresponsive with large or many
  requests. It recovers after a restart.

---

## HTTP API

JSON in and out (`Content-Type: application/json`), HTTP Basic auth with user
`admin`. Every `POST` needs the header `X-Nextube: 1`.

| Method | Path | |
|---|---|---|
| GET | `/api/status` | time (`ntp`: `server`, `ip`, `stratum`, `offset_ms`, `delay_ms`, `ppm`, `poll_s`, `last_sync_s_ago`, `steps`, `error`; `rtc`: `present`, `error_ms`, `ppm`, `tick_ms`), Wi-Fi, setup network, version, slot, uptime, `climate` (corrected and raw values), `mqtt` (`connected`, `error`, `topic`), `fun` (`text` on the panel now, `message`) |
| GET | `/api/settings` | `theme` (+ `themes`), `hour24`, `brightness`, `tz`, `tz_name`, `ntp`, `leds` (`mode`, `brightness`, `colors` as `#rrggbb`), `night` (`enabled`, `start`, `end` as `HH:MM`, `brightness`, `leds_off`), `climate` (`temp_offset`, `hum_offset`, `fahrenheit`, `show`, `every`, `duration`), `layout` (`mode` `hhmmss`/`hhmm`, `colon_blink`, `panel6` `fun`/`text`/`off`, `colors` `theme`/`own`, `lang` `en`/`de`, `every` (minutes), `messages`, `dates`), `mqtt` (`enabled`, `host`, `port`, `user`, `password_set`, `base`, `discovery`) |
| POST | `/api/settings` | any subset of the above (`mqtt.password` is write only); `"save": false` applies without saving. All or nothing: if any field is invalid, nothing changes. |
| GET | `/api/wifi/scan` | `{"scanning":true}` while a scan runs, then `{"networks":[…]}` |
| POST | `/api/wifi` | `{"ssid","password"}`: save and connect |
| POST | `/api/password` | `{"password"}`: set or change the admin password (8–64 characters) |
| POST | `/api/setup/finish` | close the setup network now |
| POST | `/api/reboot` | restart |
| POST | `/api/message` | `{"text","minutes"}`: show a message on the fun panel (default 10 min); empty text clears |
| POST | `/api/update` | multipart upload of a `firmware.bin` |
| GET | `/api/themes` | all themes (`custom` flag), current theme, filesystem `total`/`used` |
| POST | `/api/themes/create` | `{"name"}`: new custom theme (letters, digits, `-`, `_`; max. 24) |
| POST | `/api/themes/upload?name=&digit=` | multipart field `file`: one image, 80×160 baseline JPEG, max. 100 KB; `digit` = `0`…`9`, `colon` or `blank` |
| POST | `/api/themes/finish` | `{"name","use"}`: check that all ten digits exist, make the theme visible |
| POST | `/api/themes/delete` | `{"name"}`: custom themes only |
| GET | `/api/debug/touch` | raw touch readings, baselines, pressed state |
| POST | `/api/debug/touchviz` | `{"seconds"}`: LEDs show live how strongly each pad reacts |
| POST | `/api/debug/leds` | `{"colors":[[r,g,b]×6],"seconds"}`: set the LEDs directly |

```sh
curl -u admin:PASSWORD http://nextube.local/api/status
curl -u admin:PASSWORD -H 'X-Nextube: 1' -H 'Content-Type: application/json' \
     -d '{"theme":"FlipClock"}' http://nextube.local/api/settings
curl -u admin:PASSWORD -H 'X-Nextube: 1' -F firmware=@firmware.bin http://nextube.local/api/update
```

---

## Configuration files

Normally everything is set in the web UI. Under the hood:

1. `/config.json`: the stock settings. **Read only.** Used as defaults (Wi-Fi,
   theme, brightness, 12/24 h, LEDs, °C/°F), so a device coming from the stock
   firmware works right away.
2. `/oss/settings.json`: this firmware's settings. The web UI writes only this
   file (atomically, through a temporary file), and its values override
   `config.json`.

```json
{
  "tz": "CET-1CEST,M3.5.0,M10.5.0/3",
  "tz_name": "Europe/Berlin",
  "ntp": ["pool.ntp.org", "time.cloudflare.com"],
  "theme": "NixieOY",
  "brightness": 31,
  "hour24": true,
  "wifi": { "ssid": "…", "password": "…" },
  "leds": { "mode": "static", "brightness": 60, "colors": [[255, 80, 0], …] },
  "night": { "enabled": true, "start": "01:00", "end": "05:00", "brightness": 0, "leds_off": true },
  "layout": { "mode": "hhmm", "colon_blink": true, "panel6": "fun", "colors": "theme", "lang": "de", "every": 5, "messages": "", "dates": "12-03 Happy birthday!" },
  "climate": { "temp_offset": -1.9, "hum_offset": -1.7, "fahrenheit": false, "show": true, "every": 60, "duration": 6 },
  "mqtt": { "enabled": true, "host": "homeassistant.local", "port": 1883, "user": "…", "password": "…", "base": "nextube", "discovery": true },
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

## Development

```
firmware/            PlatformIO project (Arduino-ESP32 2.0.x / ESP-IDF 4.4)
  src/main.cpp       setup, main loop, clock and climate screens, touch actions
  src/web.cpp        HTTP server and API;  src/web_ui.h: the single-page UI
  src/net.cpp        Wi-Fi, setup network, captive portal, mDNS
  src/ota.cpp        ArduinoOTA and the trial/rollback logic
  src/settings.cpp   /config.json import, /oss/settings.json
  src/funpanel.cpp   sixth panel: animations, messages, theme colours
  src/…              displays, touch, leds, power (night mode), climate, mqtt, themes
tools/nextube_slot.py  flash a slot / select the boot slot without touching the rest
docs/                hardware and stock firmware notes
```

**OTA password.** `firmware/secrets.ini` (git-ignored, copy it from
`secrets.ini.example`) holds the password for `pio run -e ota -t upload`. It is
compiled into the firmware; a build without it has PlatformIO OTA switched off.
Device and upload must use the same password, so the USB install must already
contain it. The upload uses `espota` (port 3232); the Nextube connects back to
your computer on a random TCP port, so a host firewall must allow that.

**Test builds:**

```sh
# open the setup network on every boot, as if no Wi-Fi were configured
PLATFORMIO_BUILD_FLAGS=-DNEXTUBE_FORCE_SETUP pio run -e ota -t upload
# same, but also join the configured network (setup network closes 30 s later)
PLATFORMIO_BUILD_FLAGS="-DNEXTUBE_FORCE_SETUP -DNEXTUBE_FORCE_SETUP_KEEP_STA" pio run -e ota -t upload
# abort 3 s into every boot: tests the rollback (3 boots, then back to the previous slot)
PLATFORMIO_BUILD_FLAGS=-DNEXTUBE_CRASH_TEST pio run -e ota -t upload
```

With plain `NEXTUBE_FORCE_SETUP` the Nextube leaves your network on every
restart, so the next update has to go through the setup network or USB.

**Releases** are built by GitHub Actions ([`.github/workflows/build.yml`](.github/workflows/build.yml))
when a tag `v*` is pushed, without `secrets.ini`. Don't publish a
`firmware.bin` from your own build directory: it contains your OTA password.

---

## Roadmap

- [x] Side-by-side installation with slot switching
- [x] All stock themes, correct local time including DST
- [x] Web UI and HTTP API with authentication
- [x] Wi-Fi setup without the stock firmware (setup network, QR code, captive portal)
- [x] Updates over Wi-Fi with automatic rollback
- [x] Touch pads, LED effects, night mode
- [x] Temperature and humidity with calibration and display
- [x] MQTT with Home Assistant discovery
- [x] Custom themes in the browser
- [x] `HH : MM` clock face with a fun panel and messages
- [x] Millisecond time: own NTP client, drift correction, RTC on the second
- [ ] Weather
- [ ] Optional HTTPS

---

## Legal

This repository contains **no** vendor code, binaries, themes or audio. You need
your own device; the themes come from its filesystem. "Rotrics" and "Nextube"
are trademarks of their respective owners. This project is independent and not
endorsed by them.

License: [MIT](LICENSE). This covers the code and documentation in this
repository only, not the vendor firmware, themes or audio.
