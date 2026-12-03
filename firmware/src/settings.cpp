#include "settings.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

#include <algorithm>

Settings settings;

static constexpr const char* kOwnDir = "/oss";
static constexpr const char* kOwnFile = "/oss/settings.json";

static int parseHhMm(const char* s) {
  int h, m;
  if (!s || sscanf(s, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return -1;
  return h * 60 + m;
}

static String fmtHhMm(uint16_t minutes) {
  char b[6];
  snprintf(b, sizeof(b), "%02u:%02u", minutes / 60, minutes % 60);
  return b;
}

static void readColors(JsonArrayConst arr, uint8_t (&out)[6][3]) {
  for (size_t i = 0; i < 6 && i < arr.size(); i++)
    for (size_t k = 0; k < 3; k++) out[i][k] = arr[i][k] | out[i][k];
}

static bool readJson(const char* path, JsonDocument& doc) {
  if (!LittleFS.exists(path)) return false;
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
    // Stock LED settings: backlight_onoff ON/OFF, backlight_mode Solid/Breath/
    // Spectrum, backlight_RGB = 6 colours, led_brightness 0..100.
    const bool on = strcmp(stock["backlight_onoff"] | "OFF", "ON") == 0;
    const char* mode = stock["backlight_mode"] | "Solid";
    ledMode = !on ? "off" : strcmp(mode, "Breath") == 0 ? "breath" : "static";
    ledBrightness = constrain(stock["led_brightness"] | 60, 0, 100);
    fahrenheit = strcmp(stock["temperature_formate"] | "Celsius", "Fahrenheit") == 0;
    readColors(stock["backlight_RGB"], ledColors);
  } else {
    log_w("no /config.json");
  }

  JsonDocument own;
  if (readJson(kOwnFile, own)) {
    tz = own["tz"] | tz.c_str();
    tzName = own["tz_name"] | tzName.c_str();
    ntp1 = own["ntp"][0] | ntp1.c_str();
    ntp2 = own["ntp"][1] | ntp2.c_str();
    theme = own["theme"] | theme.c_str();
    if (own["brightness"].is<int>()) brightness = constrain(own["brightness"].as<int>(), 0, 100);
    if (own["hour24"].is<bool>()) hour24 = own["hour24"];
    if (own["wifi"]["ssid"].is<const char*>()) {
      ssid = own["wifi"]["ssid"].as<const char*>();
      password = own["wifi"]["password"] | "";
    }
    if (own["leds"].is<JsonObject>()) {
      const String m = own["leds"]["mode"] | ledMode.c_str();
      if (validLedMode(m)) ledMode = m;
      ledBrightness = constrain(own["leds"]["brightness"] | (int)ledBrightness, 0, 100);
      readColors(own["leds"]["colors"], ledColors);
    }
    if (own["night"].is<JsonObject>()) {
      nightEnabled = own["night"]["enabled"] | false;
      const int s = parseHhMm(own["night"]["start"]), e = parseHhMm(own["night"]["end"]);
      if (s >= 0) nightStart = s;
      if (e >= 0) nightEnd = e;
      nightBrightness = constrain(own["night"]["brightness"] | (int)nightBrightness, 0, 100);
      nightLedsOff = own["night"]["leds_off"] | true;
    }
    if (own["climate"].is<JsonObject>()) {
      tempOffset = constrain(own["climate"]["temp_offset"] | 0.0f, -20.0f, 20.0f);
      humOffset = constrain(own["climate"]["hum_offset"] | 0.0f, -30.0f, 30.0f);
      fahrenheit = own["climate"]["fahrenheit"] | fahrenheit;
      climateShow = own["climate"]["show"] | false;
      climateEvery = constrain(own["climate"]["every"] | 60, 10, 3600);
      climateDuration = constrain(own["climate"]["duration"] | 6, 2, 60);
    }
    if (own["mqtt"].is<JsonObject>()) {
      JsonObject m = own["mqtt"];
      mqttEnabled = m["enabled"] | false;
      mqttHost = m["host"] | "";
      mqttPort = m["port"] | 1883;
      mqttUser = m["user"] | "";
      mqttPass = m["password"] | "";
      mqttBase = m["base"] | "nextube";
      mqttDiscovery = m["discovery"] | true;
    }
    if (own["layout"].is<JsonObject>()) {
      JsonObject l = own["layout"];
      const String m = l["mode"] | layout.c_str();
      if (validLayout(m)) layout = m;
      colonBlink = l["colon_blink"] | colonBlink;
      const String f = l["panel6"] | funMode.c_str();
      if (validFunMode(f)) funMode = f;
      const String fc = l["colors"] | funColors.c_str();
      if (fc == "theme" || fc == "own") funColors = fc;
      const String lang = l["lang"] | funLang.c_str();
      if (lang == "en" || lang == "de") funLang = lang;
      funEvery = constrain(l["every"] | (int)funEvery, 1, 60);
      funMessages = l["messages"] | "";
      funDates = l["dates"] | "";
    }
    adminSalt = own["admin"]["salt"] | "";
    adminHash = own["admin"]["hash"] | "";
  }
  themes();  // scan the theme folders once, at boot
  if (!themeExists(theme)) {
    log_w("theme %s not found", theme.c_str());
    const auto all = themes();
    if (!all.empty()) theme = all.front();
  }

  log_i("theme=%s 24h=%d brightness=%u tz=%s ntp=%s,%s ssid=%s admin=%s", theme.c_str(), hour24,
        brightness, tz.c_str(), ntp1.c_str(), ntp2.c_str(), ssid.length() ? "<set>" : "<none>",
        hasAdminPassword() ? "<set>" : "<none>");
}

bool Settings::save() {
  JsonDocument doc;
  doc["tz"] = tz;
  doc["tz_name"] = tzName;
  doc["ntp"][0] = ntp1;
  doc["ntp"][1] = ntp2;
  doc["theme"] = theme;
  doc["brightness"] = brightness;
  doc["hour24"] = hour24;
  if (ssid.length()) {
    doc["wifi"]["ssid"] = ssid;
    doc["wifi"]["password"] = password;
  }
  doc["leds"]["mode"] = ledMode;
  doc["leds"]["brightness"] = ledBrightness;
  for (uint8_t i = 0; i < 6; i++)
    for (uint8_t k = 0; k < 3; k++) doc["leds"]["colors"][i][k] = ledColors[i][k];
  doc["night"]["enabled"] = nightEnabled;
  doc["night"]["start"] = fmtHhMm(nightStart);
  doc["night"]["end"] = fmtHhMm(nightEnd);
  doc["night"]["brightness"] = nightBrightness;
  doc["night"]["leds_off"] = nightLedsOff;
  doc["climate"]["temp_offset"] = serialized(String(tempOffset, 1));
  doc["climate"]["hum_offset"] = serialized(String(humOffset, 1));
  doc["climate"]["fahrenheit"] = fahrenheit;
  doc["climate"]["show"] = climateShow;
  doc["climate"]["every"] = climateEvery;
  doc["climate"]["duration"] = climateDuration;
  doc["layout"]["mode"] = layout;
  doc["layout"]["colon_blink"] = colonBlink;
  doc["layout"]["panel6"] = funMode;
  doc["layout"]["colors"] = funColors;
  doc["layout"]["lang"] = funLang;
  doc["layout"]["every"] = funEvery;
  doc["layout"]["messages"] = funMessages;
  doc["layout"]["dates"] = funDates;
  doc["mqtt"]["enabled"] = mqttEnabled;
  doc["mqtt"]["host"] = mqttHost;
  doc["mqtt"]["port"] = mqttPort;
  doc["mqtt"]["user"] = mqttUser;
  doc["mqtt"]["password"] = mqttPass;
  doc["mqtt"]["base"] = mqttBase;
  doc["mqtt"]["discovery"] = mqttDiscovery;
  if (hasAdminPassword()) {
    doc["admin"]["salt"] = adminSalt;
    doc["admin"]["hash"] = adminHash;
  }

  if (!LittleFS.exists(kOwnDir)) LittleFS.mkdir(kOwnDir);
  // Write to a temp file and rename, so a power cut never leaves a broken file.
  const String tmp = String(kOwnFile) + ".tmp";
  File f = LittleFS.open(tmp, "w");
  if (!f) {
    log_e("cannot write %s", tmp.c_str());
    return false;
  }
  const size_t n = serializeJsonPretty(doc, f);
  f.close();
  if (n == 0) return false;
  // LittleFS replaces the target atomically. Only if that fails, fall back
  // to remove + rename (which has a short window without a settings file).
  if (!LittleFS.rename(tmp, kOwnFile)) {
    LittleFS.remove(kOwnFile);
    if (!LittleFS.rename(tmp, kOwnFile)) {
      log_e("rename to %s failed", kOwnFile);
      return false;
    }
  }
  log_i("settings saved");
  return true;
}

void Settings::loop() {
  if (saveDueMs_ && (int32_t)(millis() - saveDueMs_) >= 0) {
    saveDueMs_ = 0;
    save();
  }
}

bool Settings::isCustomTheme(const String& name) const {
  themes();
  return std::find(customCache_.begin(), customCache_.end(), name) != customCache_.end();
}

void Settings::addTheme(const String& name, bool custom) const {
  themes();
  if (std::find(themeCache_.begin(), themeCache_.end(), name) == themeCache_.end()) {
    themeCache_.push_back(name);
    std::sort(themeCache_.begin(), themeCache_.end(), [](const String& a, const String& b) { return a < b; });
  }
  if (custom && !isCustomTheme(name)) customCache_.push_back(name);
}

void Settings::removeTheme(const String& name) const {
  themeCache_.erase(std::remove(themeCache_.begin(), themeCache_.end(), name), themeCache_.end());
  customCache_.erase(std::remove(customCache_.begin(), customCache_.end(), name), customCache_.end());
}

void Settings::rescanThemes() const {
  themesScanned_ = false;
  themes();
}

bool Settings::validLedMode(const String& m) {
  return m == "off" || m == "static" || m == "breath" || m == "rainbow";
}

String Settings::digitPath(uint8_t digit) const {
  return String(kThemesDir) + "/" + theme + "/Numbers/" + String(digit) + ".jpg";
}

bool Settings::themeExists(const String& name) const {
  if (name.isEmpty() || name.indexOf('/') >= 0 || name.indexOf("..") >= 0) return false;
  if (themesScanned_) return std::find(themeCache_.begin(), themeCache_.end(), name) != themeCache_.end();
  return LittleFS.exists(String(kThemesDir) + "/" + name + "/Numbers/0.jpg");
}

const std::vector<String>& Settings::themes() const {
  // Listing the theme folders on LittleFS takes ~2 s, so the result is cached
  // until rescanThemes().
  if (themesScanned_) return themeCache_;
  std::vector<String>& out = themeCache_;
  out.clear();
  customCache_.clear();
  File dir = LittleFS.open(kThemesDir);
  if (!dir || !dir.isDirectory()) return out;
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
    if (!e.isDirectory()) continue;
    const String name = e.name();  // basename in Arduino-ESP32 2.x
    if (!themeExists(name)) continue;
    out.push_back(name);
    if (LittleFS.exists(String(kThemesDir) + "/" + name + "/" + kCustomMarker)) customCache_.push_back(name);
  }
  std::sort(out.begin(), out.end(), [](const String& a, const String& b) { return a < b; });
  themesScanned_ = true;  // set last: themeExists() above must still check the FS
  return out;
}
