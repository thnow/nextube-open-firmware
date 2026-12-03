#include "settings.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

#include <algorithm>

Settings settings;

static constexpr const char* kOwnDir = "/oss";
static constexpr const char* kOwnFile = "/oss/settings.json";
static constexpr const char* kThemesDir = "/images/themes";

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
  LittleFS.remove(kOwnFile);
  if (!LittleFS.rename(tmp, kOwnFile)) {
    log_e("rename to %s failed", kOwnFile);
    return false;
  }
  log_i("settings saved");
  return true;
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
  // Listing the theme folders on LittleFS takes ~2 s; they never change at runtime.
  if (themesScanned_) return themeCache_;
  std::vector<String>& out = themeCache_;
  File dir = LittleFS.open(kThemesDir);
  if (!dir || !dir.isDirectory()) return out;
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
    if (!e.isDirectory()) continue;
    const String name = e.name();  // basename in Arduino-ESP32 2.x
    if (themeExists(name)) out.push_back(name);
  }
  std::sort(out.begin(), out.end(), [](const String& a, const String& b) { return a < b; });
  themesScanned_ = true;  // set last: themeExists() above must still check the FS
  return out;
}
