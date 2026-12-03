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

  // Web UI admin password: PBKDF2-HMAC-SHA256, hex. Empty = not set yet.
  String adminSalt;
  String adminHash;

  // Bumped on every change, so the main loop knows when to re-apply/redraw.
  uint32_t revision = 0;

 private:
  mutable std::vector<String> themeCache_;
  mutable bool themesScanned_ = false;

 public:

  void load();
  bool save();
  void changed() { revision++; }

  String digitPath(uint8_t digit) const;
  bool themeExists(const String& name) const;
  const std::vector<String>& themes() const;  // scanned once, then cached
  bool hasAdminPassword() const { return adminHash.length() > 0; }
};

extern Settings settings;
