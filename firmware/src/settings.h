#pragma once
#include <Arduino.h>

#include <vector>

// Settings come from two files on the shared LittleFS partition:
//   /config.json       - written by the stock firmware / vendor app. Read only,
//                        used as defaults (Wi-Fi, theme, brightness, 12/24h).
//   /oss/settings.json - this firmware's own settings. Everything changed in
//                        the web UI is written here and overrides config.json.
// Nothing outside /oss is ever written.
struct Settings {
  String ssid;
  String password;
  String theme = "NixieOY";
  bool hour24 = true;
  uint8_t brightness = 50;  // 0..100

  // POSIX TZ string, see README. Default: Central European Time with DST.
  String tz = "CET-1CEST,M3.5.0,M10.5.0/3";
  String tzName = "Europe/Berlin";  // IANA name, only for display in the UI
  String ntp1 = "pool.ntp.org";
  String ntp2 = "time.cloudflare.com";

  // RGB LEDs under the panels. Modes: off, static, breath, rainbow.
  String ledMode = "off";
  uint8_t ledBrightness = 60;  // 0..100
  uint8_t ledColors[6][3] = {{200, 0, 0}, {0, 200, 0}, {0, 0, 200}, {110, 100, 0}, {0, 200, 200}, {200, 0, 200}};

  // Night mode: between nightStart and nightEnd (minutes after local midnight)
  // the panels use nightBrightness (0 = off) and optionally the LEDs go dark.
  bool nightEnabled = false;
  uint16_t nightStart = 22 * 60 + 30;
  uint16_t nightEnd = 7 * 60;
  uint8_t nightBrightness = 5;
  bool nightLedsOff = true;

  // Climate (SHT30): correction and the temperature/humidity screen, shown
  // for climateDuration seconds every climateEvery seconds.
  float tempOffset = 0;  // added to the measured temperature, degrees C
  float humOffset = 0;   // added to the (temperature-corrected) humidity, % RH
  bool fahrenheit = false;
  bool climateShow = false;
  uint16_t climateEvery = 60;
  uint8_t climateDuration = 6;

  // Clock face. "hhmmss": six digits. "hhmm": [H][H][:][M][M][fun panel].
  String layout = "hhmmss";
  bool colonBlink = true;
  // Sixth panel in the "hhmm" layout: "fun" (animation + message), "text"
  // (message only), "off" (dark).
  String funMode = "fun";
  String funColors = "theme";  // "theme": colours of the clock theme, "own": colourful
  String funLang = "en";     // built-in messages: "en" or "de"
  uint8_t funEvery = 5;      // minutes between messages
  String funMessages;        // own messages, one per line
  String funDates;           // "MM-DD text" per line (birthdays, anniversaries)
  static bool validLayout(const String& v) { return v == "hhmmss" || v == "hhmm"; }
  static bool validFunMode(const String& v) { return v == "fun" || v == "text" || v == "off"; }

  // MQTT (Home Assistant discovery). Password stored in plain text, like the
  // Wi-Fi password; never returned by the API.
  bool mqttEnabled = false;
  String mqttHost;
  uint16_t mqttPort = 1883;
  String mqttUser;
  String mqttPass;
  String mqttBase = "nextube";  // topics: <base>/<device id>/...
  bool mqttDiscovery = true;    // publish homeassistant/... config topics

  // Web UI admin password: PBKDF2-HMAC-SHA256, hex. Empty = not set yet.
  String adminSalt;
  String adminHash;

  // Bumped on every change, so the main loop knows when to re-apply/redraw.
  uint32_t revision = 0;

 private:
  mutable std::vector<String> themeCache_;
  mutable std::vector<String> customCache_;
  mutable bool themesScanned_ = false;
  uint32_t saveDueMs_ = 0;

 public:

  void load();
  bool save();
  void changed() { revision++; }
  // Save a few seconds later (coalesces bursts, e.g. touch brightness steps).
  void saveSoon() { saveDueMs_ = millis() + 5000; }
  void loop();
  static bool validLedMode(const String& m);

  String digitPath(uint8_t digit) const;
  bool themeExists(const String& name) const;
  const std::vector<String>& themes() const;  // scanned once, then cached
  // Themes created through the web UI (marker file), the only deletable ones.
  bool isCustomTheme(const String& name) const;
  void rescanThemes() const;  // full rescan (~2 s)
  // Update the cached list without a rescan.
  void addTheme(const String& name, bool custom) const;
  void removeTheme(const String& name) const;
  static constexpr const char* kThemesDir = "/images/themes";
  static constexpr const char* kCustomMarker = ".oss-theme";
  bool hasAdminPassword() const { return adminHash.length() > 0; }
};

extern Settings settings;
