#include "settings.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

Settings settings;

static bool readJson(const char* path, JsonDocument& doc) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  const DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) {
    log_w("%s: %s", path, err.c_str());
    return false;
  }
  return true;
}

void Settings::load() {
  JsonDocument stock;
  if (readJson("/config.json", stock)) {
    ssid = stock["ssid"] | "";
    password = stock["password"] | "";
    brightness = stock["lcd_brightness"] | brightness;
    if (brightness > 100) brightness = 60;  // same clamp as stock fw

    // The clock app is one entry of "apps"; pick the default one.
    const char* defName = stock["default_app_name"] | "";
    for (JsonObject app : stock["apps"].as<JsonArray>()) {
      const char* name = app["name"] | "";
      const char* kind = app["app"] | "";
      if (strcmp(kind, "Clock") != 0) continue;
      if (*defName && strcmp(name, defName) != 0) continue;
      theme = app["theme"] | theme.c_str();
      hour24 = strcmp(app["type"] | "24H", "12H") != 0;
      break;
    }
  } else {
    log_w("no /config.json - Wi-Fi not configured");
  }

  JsonDocument own;
  if (readJson("/oss/settings.json", own)) {
    tz = own["tz"] | tz.c_str();
    ntp1 = own["ntp"][0] | ntp1.c_str();
    ntp2 = own["ntp"][1] | ntp2.c_str();
    theme = own["theme"] | theme.c_str();
    if (own["brightness"].is<int>()) brightness = own["brightness"];
  }

  log_i("theme=%s 24h=%d brightness=%u tz=%s ntp=%s,%s ssid=%s", theme.c_str(), hour24,
        brightness, tz.c_str(), ntp1.c_str(), ntp2.c_str(), ssid.length() ? "<set>" : "<none>");
}

String Settings::digitPath(uint8_t digit) const {
  return "/images/themes/" + theme + "/Numbers/" + String(digit) + ".jpg";
}
