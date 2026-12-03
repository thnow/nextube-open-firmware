#pragma once
#include <Arduino.h>

// Settings are read (never written) from the shared LittleFS partition:
//   /config.json      - written by the stock firmware / vendor app
//                       (Wi-Fi credentials, theme, brightness, 12/24h)
//   /oss/settings.json - optional, this firmware only (timezone, NTP servers)
struct Settings {
  String ssid;
  String password;
  String theme = "NixieOY";
  bool hour24 = true;
  uint8_t brightness = 50;  // 0..100

  // POSIX TZ string, see README. Default: Central European Time with DST.
  String tz = "CET-1CEST,M3.5.0,M10.5.0/3";
  String ntp1 = "pool.ntp.org";
  String ntp2 = "time.cloudflare.com";

  void load();
  String digitPath(uint8_t digit) const;
};

extern Settings settings;
