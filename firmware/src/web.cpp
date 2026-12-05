#include "jsonutil.h"
#include "web.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <mbedtls/base64.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/sha256.h>

#include "leds.h"
#include "mqtt.h"
#include "net.h"
#include "ota.h"
#include "power.h"
#include "board.h"
#include "climate.h"
#include "funpanel.h"
#include "settings.h"
#include "themes.h"
#include "timekeeping.h"
#include "touch.h"
#include "version.h"
#include "web_ui.h"

namespace web {
namespace {

constexpr const char* kRealm = "Nextube";
constexpr const char* kUser = "admin";
constexpr unsigned kPbkdf2Iterations = 4096;
constexpr size_t kMinPasswordLen = 8;

WebServer server(80);
uint8_t authCache[32];  // SHA-256 of the last Authorization header that passed
bool authCacheValid = false;
uint32_t rebootAtMs = 0;

// ---------------------------------------------------------------- helpers --

String toHex(const uint8_t* b, size_t n) {
  static const char* h = "0123456789abcdef";
  String s;
  s.reserve(n * 2);
  for (size_t i = 0; i < n; i++) {
    s += h[b[i] >> 4];
    s += h[b[i] & 15];
  }
  return s;
}

bool fromHex(const String& s, uint8_t* out, size_t n) {
  if (s.length() != n * 2) return false;
  for (size_t i = 0; i < n; i++) {
    char buf[3] = {s[2 * i], s[2 * i + 1], 0};
    char* end;
    out[i] = strtoul(buf, &end, 16);
    if (*end) return false;
  }
  return true;
}

void pbkdf2(const String& pw, const uint8_t* salt, size_t saltLen, uint8_t out[32]) {
  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
  mbedtls_pkcs5_pbkdf2_hmac(&ctx, (const uint8_t*)pw.c_str(), pw.length(), salt, saltLen,
                            kPbkdf2Iterations, 32, out);
  mbedtls_md_free(&ctx);
}

bool equalConstTime(const uint8_t* a, const uint8_t* b, size_t n) {
  uint8_t d = 0;
  for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
  return d == 0;
}

void setAdminPassword(const String& pw) {
  uint8_t salt[16], hash[32];
  esp_fill_random(salt, sizeof(salt));
  pbkdf2(pw, salt, sizeof(salt), hash);
  settings.adminSalt = toHex(salt, sizeof(salt));
  settings.adminHash = toHex(hash, sizeof(hash));
  authCacheValid = false;
}

bool checkAdminPassword(const String& pw) {
  uint8_t salt[16], want[32], got[32];
  if (!fromHex(settings.adminSalt, salt, sizeof(salt))) return false;
  if (!fromHex(settings.adminHash, want, sizeof(want))) return false;
  pbkdf2(pw, salt, sizeof(salt), got);
  return equalConstTime(got, want, sizeof(got));
}

// Checks "Authorization: Basic ..." without sending anything.
bool basicAuthOk() {
  if (!settings.hasAdminPassword()) return false;
  const String h = server.header("Authorization");
  if (!h.startsWith("Basic ")) return false;
  const String b64 = h.substring(6);

  uint8_t digest[32];
  mbedtls_sha256((const uint8_t*)b64.c_str(), b64.length(), digest, 0);
  if (authCacheValid && equalConstTime(digest, authCache, sizeof(digest))) return true;

  uint8_t buf[160];
  size_t len = 0;
  if (mbedtls_base64_decode(buf, sizeof(buf) - 1, &len, (const uint8_t*)b64.c_str(), b64.length()) != 0)
    return false;
  buf[len] = 0;
  const String cred((const char*)buf);
  const int colon = cred.indexOf(':');
  if (colon < 0 || cred.substring(0, colon) != kUser || !checkAdminPassword(cred.substring(colon + 1))) {
    log_w("web login failed from %s", server.client().remoteIP().toString().c_str());
    delay(500);  // slow down guessing
    return false;
  }
  memcpy(authCache, digest, sizeof(digest));
  authCacheValid = true;
  return true;
}

// Cross-site request forgery guard. A browser attaches cached Basic auth
// credentials to requests that other web pages send to the clock, and forms or
// "simple" fetches need no CORS preflight. Requiring a custom header on every
// POST forces a preflight, which this server never answers, so only the web
// UI itself (and tools like curl) can change anything.
constexpr const char* kCsrfHeader = "X-Nextube";

bool csrfOk() { return server.method() != HTTP_POST || server.header(kCsrfHeader) == "1"; }

bool isAuthorized(bool allowWithoutPassword) {
  if (!csrfOk()) return false;
  WiFiClient c = server.client();
  if (net::isSetupClient(c)) return true;
  if (!settings.hasAdminPassword()) return allowWithoutPassword;
  return basicAuthOk();
}

void sendJson(int code, JsonDocument& doc) {
  String out;
  serializeJson(doc, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", out);
}

void sendError(int code, const char* error) {
  JsonDocument doc;
  doc["error"] = error;
  sendJson(code, doc);
}

// Sends 401/403 if needed. Returns true if the request may proceed.
bool requireAuth(bool allowWithoutPassword = false) {
  if (isAuthorized(allowWithoutPassword)) return true;
  if (!csrfOk()) {
    sendError(403, "missing_x_nextube_header");
  } else if (!settings.hasAdminPassword()) {
    sendError(403, "no_password");
  } else {
    server.requestAuthentication(BASIC_AUTH, kRealm);
  }
  return false;
}

bool parseBody(JsonDocument& doc) {
  if (deserializeJson(doc, server.arg("plain"))) {
    sendError(400, "bad_json");
    return false;
  }
  return true;
}

// --------------------------------------------------------------- handlers --

void handleRoot() {
  if (!requireAuth(true)) return;
  server.sendHeader("Cache-Control", "no-store");
  // No framing by other pages (clickjacking).
  server.sendHeader("X-Frame-Options", "DENY");
  server.sendHeader("Content-Security-Policy", "frame-ancestors 'none'");
  server.send_P(200, "text/html; charset=utf-8", kIndexHtml);
}

void handleStatus() {
  if (!requireAuth(true)) return;
  WiFiClient c = server.client();
  JsonDocument doc;
  doc["version"] = FW_VERSION;
  doc["build"] = __DATE__ " " __TIME__;
  const esp_partition_t* running = esp_ota_get_running_partition();
  doc["slot"] = running ? running->label : "?";
  doc["uptime_s"] = millis() / 1000;
  doc["heap_free"] = ESP.getFreeHeap();
  doc["has_password"] = settings.hasAdminPassword();
  doc["setup_client"] = net::isSetupClient(c);

  const time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  char buf[40];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %Z", &lt);
  doc["time"]["local"] = timekeeping::valid() ? buf : "";
  doc["time"]["epoch"] = (uint32_t)now;
  doc["time"]["ntp_synced"] = timekeeping::ntpSynced();
  {
    const timekeeping::Status ts = timekeeping::status();
    JsonObject n = doc["time"]["ntp"].to<JsonObject>();
    n["server"] = ts.server;
    n["ip"] = ts.ip;
    n["stratum"] = ts.stratum;
    n["offset_ms"] = jnum(ts.offsetUs / 1000.0, 3);
    n["delay_ms"] = jnum(ts.delayUs / 1000.0, 3);
    n["ppm"] = jnum(ts.ppm, 2);
    n["poll_s"] = ts.pollS;
    n["last_sync_s_ago"] = ts.lastSync ? (int32_t)(now - ts.lastSync) : -1;
    n["steps"] = ts.steps;
    n["error"] = ts.lastError;
    JsonObject r = doc["time"]["rtc"].to<JsonObject>();
    r["present"] = ts.rtcOk;
    if (ts.rtcMeasured) {
      r["error_ms"] = jnum(ts.rtcErrorMs, 1);
      r["ppm"] = jnum(ts.rtcPpm, 2);
      r["tick_ms"] = jnum(ts.rtcAlignUs / 1000.0, 2);
    }
  }

  JsonObject w = doc["wifi"].to<JsonObject>();
  w["configured"] = settings.ssid.length() > 0;
  w["connected"] = net::staConnected();
  if (isAuthorized(false)) w["ssid"] = settings.ssid;
  if (net::staConnected()) {
    w["ip"] = WiFi.localIP().toString();
    w["rssi"] = WiFi.RSSI();
  }
  if (climate::valid()) {
    doc["climate"]["temperature"] = jnum(climate::temperature(), 1);
    doc["climate"]["humidity"] = jnum(climate::humidity(), 1);
    doc["climate"]["raw_temperature"] = jnum(climate::rawTemperature(), 2);
    doc["climate"]["raw_humidity"] = jnum(climate::rawHumidity(), 1);
  }
  doc["night_active"] = power::nightActive();
  doc["mqtt"]["enabled"] = settings.mqttEnabled;
  doc["mqtt"]["connected"] = mqtt::connected();
  doc["mqtt"]["error"] = mqtt::lastError();
  doc["mqtt"]["topic"] = mqtt::baseTopic();
  doc["displays_off"] = power::displaysOff();
  doc["fun"]["text"] = funpanel::currentText();
  doc["fun"]["message"] = funpanel::hasMessage();
  doc["ap"]["active"] = net::apActive();
  doc["ap"]["ssid"] = net::apSsid();
  sendJson(200, doc);
}

void fillSettings(JsonDocument& doc) {
  doc["theme"] = settings.theme;
  JsonArray t = doc["themes"].to<JsonArray>();
  for (const String& name : settings.themes()) t.add(name);
  doc["hour24"] = settings.hour24;
  doc["brightness"] = settings.brightness;
  doc["tz"] = settings.tz;
  doc["tz_name"] = settings.tzName;
  doc["ntp"][0] = settings.ntp1;
  doc["ntp"][1] = settings.ntp2;
  JsonObject l = doc["leds"].to<JsonObject>();
  l["mode"] = settings.ledMode;
  l["brightness"] = settings.ledBrightness;
  for (uint8_t i = 0; i < 6; i++) {
    char hex[8];
    const uint8_t* c = settings.ledColors[i];
    snprintf(hex, sizeof(hex), "#%02x%02x%02x", c[0], c[1], c[2]);
    l["colors"].add(hex);
  }
  JsonObject cl = doc["climate"].to<JsonObject>();
  cl["temp_offset"] = jnum(settings.tempOffset, 1);
  cl["hum_offset"] = jnum(settings.humOffset, 1);
  cl["fahrenheit"] = settings.fahrenheit;
  cl["show"] = settings.climateShow;
  cl["every"] = settings.climateEvery;
  cl["duration"] = settings.climateDuration;
  cl["present"] = climate::present();
  JsonObject mq = doc["mqtt"].to<JsonObject>();
  mq["enabled"] = settings.mqttEnabled;
  mq["host"] = settings.mqttHost;
  mq["port"] = settings.mqttPort;
  mq["user"] = settings.mqttUser;
  mq["password_set"] = settings.mqttPass.length() > 0;  // never sent back
  mq["base"] = settings.mqttBase;
  mq["discovery"] = settings.mqttDiscovery;
  JsonObject ly = doc["layout"].to<JsonObject>();
  ly["mode"] = settings.layout;
  ly["colon_blink"] = settings.colonBlink;
  ly["panel6"] = settings.funMode;
  ly["colors"] = settings.funColors;
  ly["lang"] = settings.funLang;
  ly["every"] = settings.funEvery;
  ly["messages"] = settings.funMessages;
  ly["dates"] = settings.funDates;
  JsonObject n = doc["night"].to<JsonObject>();
  char hhmm[6];
  n["enabled"] = settings.nightEnabled;
  snprintf(hhmm, sizeof(hhmm), "%02u:%02u", settings.nightStart / 60, settings.nightStart % 60);
  n["start"] = hhmm;
  snprintf(hhmm, sizeof(hhmm), "%02u:%02u", settings.nightEnd / 60, settings.nightEnd % 60);
  n["end"] = hhmm;
  n["brightness"] = settings.nightBrightness;
  n["leds_off"] = settings.nightLedsOff;
}

int parseTime(const char* s) {
  int h, m;
  if (!s || sscanf(s, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return -1;
  return h * 60 + m;
}

bool parseHexColor(const char* s, uint8_t out[3]) {
  if (!s || s[0] != '#' || strlen(s) != 7) return false;
  char* end;
  const uint32_t v = strtoul(s + 1, &end, 16);
  if (*end) return false;
  out[0] = v >> 16;
  out[1] = v >> 8;
  out[2] = v;
  return true;
}

void handleGetSettings() {
  if (!requireAuth()) return;
  JsonDocument doc;
  fillSettings(doc);
  sendJson(200, doc);
}

bool validHostOrTz(const char* s) { return s && *s && strlen(s) < 64; }

// Own messages: up to 30 lines of up to 80 bytes (40 characters with umlauts).
bool validMessages(const String& s) {
  if (s.length() > 1500) return false;
  int lines = 0, from = 0;
  while (from <= (int)s.length()) {
    int nl = s.indexOf('\n', from);
    if (nl < 0) nl = s.length();
    if (nl - from > 80 || ++lines > 30) return false;
    from = nl + 1;
  }
  return true;
}

// Special days: "MM-DD text" per line, empty lines allowed.
bool validDates(const String& s) {
  if (!validMessages(s)) return false;
  int from = 0;
  while (from <= (int)s.length()) {
    int nl = s.indexOf('\n', from);
    if (nl < 0) nl = s.length();
    String l = s.substring(from, nl);
    l.trim();
    from = nl + 1;
    if (l.isEmpty()) continue;
    int m, d;
    if (l.length() < 7 || l[2] != '-' || l[5] != ' ' || sscanf(l.c_str(), "%d-%d", &m, &d) != 2 || m < 1 ||
        m > 12 || d < 1 || d > 31)
      return false;
  }
  return true;
}

void handlePostSettings() {
  if (!requireAuth()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  // Apply to a copy: a request with any invalid field changes nothing.
  Settings next = settings;

  if (in["theme"].is<const char*>()) {
    const String th = in["theme"].as<const char*>();
    if (!settings.themeExists(th)) return sendError(400, "unknown_theme");
    next.theme = th;
  }
  if (in["hour24"].is<bool>()) next.hour24 = in["hour24"];
  if (in["brightness"].is<int>()) next.brightness = constrain(in["brightness"].as<int>(), 0, 100);
  if (!in["tz"].isNull()) {
    if (!validHostOrTz(in["tz"])) return sendError(400, "bad_tz");
    const char* name = in["tz_name"] | "";
    if (strlen(name) >= 64) return sendError(400, "bad_tz");
    next.tz = in["tz"].as<const char*>();
    next.tzName = name;
  }
  if (in["ntp"].is<JsonArray>()) {
    const char* a = in["ntp"][0];
    const char* b = in["ntp"][1] | "";
    if (!validHostOrTz(a) || strlen(b) >= 64) return sendError(400, "bad_ntp");
    next.ntp1 = a;
    next.ntp2 = *b ? b : a;
  }
  if (in["leds"].is<JsonObject>()) {
    JsonObject l = in["leds"];
    if (l["mode"].is<const char*>()) {
      const String m = l["mode"].as<const char*>();
      if (!Settings::validLedMode(m)) return sendError(400, "bad_led_mode");
      next.ledMode = m;
    }
    if (l["brightness"].is<int>()) next.ledBrightness = constrain(l["brightness"].as<int>(), 0, 100);
    if (l["colors"].is<JsonArray>()) {
      uint8_t c[6][3];
      memcpy(c, next.ledColors, sizeof(c));
      JsonArray arr = l["colors"];
      for (size_t i = 0; i < 6 && i < arr.size(); i++)
        if (!parseHexColor(arr[i], c[i])) return sendError(400, "bad_color");
      memcpy(next.ledColors, c, sizeof(c));
    }
  }
  if (in["climate"].is<JsonObject>()) {
    JsonObject c = in["climate"];
    if (!c["temp_offset"].isNull()) {
      const float o = c["temp_offset"].as<float>();
      if (!c["temp_offset"].is<float>() || !(o >= -20 && o <= 20)) return sendError(400, "bad_offset");
      next.tempOffset = roundf(o * 10) / 10;
    }
    if (!c["hum_offset"].isNull()) {
      const float o = c["hum_offset"].as<float>();
      if (!c["hum_offset"].is<float>() || !(o >= -30 && o <= 30)) return sendError(400, "bad_offset");
      next.humOffset = roundf(o * 10) / 10;
    }
    if (c["fahrenheit"].is<bool>()) next.fahrenheit = c["fahrenheit"];
    if (c["show"].is<bool>()) next.climateShow = c["show"];
    if (c["every"].is<int>()) next.climateEvery = constrain(c["every"].as<int>(), 10, 3600);
    if (c["duration"].is<int>()) next.climateDuration = constrain(c["duration"].as<int>(), 2, 60);
    if (next.climateDuration >= next.climateEvery) return sendError(400, "duration_too_long");
  }
  if (in["mqtt"].is<JsonObject>()) {
    JsonObject m = in["mqtt"];
    if (m["enabled"].is<bool>()) next.mqttEnabled = m["enabled"];
    if (m["host"].is<const char*>()) {
      const char* h = m["host"];
      if (strlen(h) > 63 || strchr(h, ' ')) return sendError(400, "bad_host");
      next.mqttHost = h;
    }
    if (!m["port"].isNull()) {
      const int p = m["port"] | 0;
      if (p < 1 || p > 65535) return sendError(400, "bad_port");
      next.mqttPort = p;
    }
    if (m["user"].is<const char*>()) {
      if (strlen(m["user"]) > 64) return sendError(400, "bad_user");
      next.mqttUser = m["user"].as<const char*>();
    }
    if (m["password"].is<const char*>()) {
      if (strlen(m["password"]) > 128) return sendError(400, "bad_password");
      next.mqttPass = m["password"].as<const char*>();
    }
    if (m["base"].is<const char*>()) {
      const String b = m["base"].as<const char*>();
      if (b.isEmpty() || b.length() > 32 || b.indexOf('#') >= 0 || b.indexOf('+') >= 0 || b.startsWith("/") ||
          b.endsWith("/"))
        return sendError(400, "bad_topic");
      next.mqttBase = b;
    }
    if (m["discovery"].is<bool>()) next.mqttDiscovery = m["discovery"];
    if (next.mqttEnabled && next.mqttHost.isEmpty()) return sendError(400, "bad_host");
  }
  if (in["layout"].is<JsonObject>()) {
    JsonObject l = in["layout"];
    if (l["mode"].is<const char*>()) {
      const String v = l["mode"].as<const char*>();
      if (!Settings::validLayout(v)) return sendError(400, "bad_layout");
      next.layout = v;
    }
    if (l["colon_blink"].is<bool>()) next.colonBlink = l["colon_blink"];
    if (l["panel6"].is<const char*>()) {
      const String v = l["panel6"].as<const char*>();
      if (!Settings::validFunMode(v)) return sendError(400, "bad_panel6");
      next.funMode = v;
    }
    if (l["colors"].is<const char*>()) {
      const String v = l["colors"].as<const char*>();
      if (v != "theme" && v != "own") return sendError(400, "bad_colors");
      next.funColors = v;
    }
    if (l["lang"].is<const char*>()) {
      const String v = l["lang"].as<const char*>();
      if (v != "en" && v != "de") return sendError(400, "bad_lang");
      next.funLang = v;
    }
    if (l["every"].is<int>()) next.funEvery = constrain(l["every"].as<int>(), 1, 60);
    if (l["messages"].is<const char*>()) {
      const String v = l["messages"].as<const char*>();
      if (!validMessages(v)) return sendError(400, "bad_messages");
      next.funMessages = v;
    }
    if (l["dates"].is<const char*>()) {
      const String v = l["dates"].as<const char*>();
      if (!validDates(v)) return sendError(400, "bad_dates");
      next.funDates = v;
    }
  }
  if (in["night"].is<JsonObject>()) {
    JsonObject n = in["night"];
    if (n["enabled"].is<bool>()) next.nightEnabled = n["enabled"];
    if (!n["start"].isNull() || !n["end"].isNull()) {
      const int s = parseTime(n["start"] | ""), e = parseTime(n["end"] | "");
      if (s < 0 || e < 0) return sendError(400, "bad_time");
      next.nightStart = s;
      next.nightEnd = e;
    }
    if (n["brightness"].is<int>()) next.nightBrightness = constrain(n["brightness"].as<int>(), 0, 100);
    if (n["leds_off"].is<bool>()) next.nightLedsOff = n["leds_off"];
  }
  // Brightness previews are not persisted on every slider move.
  const bool persist = in["save"] | true;
  next.changed();
  settings = next;
  if (persist && !settings.save()) return sendError(500, "save_failed");

  JsonDocument out;
  fillSettings(out);
  sendJson(200, out);
}

void handleScan() {
  if (!requireAuth()) return;
  JsonDocument doc;
  if (net::apActive()) {
    JsonArray list = doc["networks"].to<JsonArray>();
    for (const auto& r : net::setupScanResults()) {
      JsonObject o = list.add<JsonObject>();
      o["ssid"] = r.ssid;
      o["rssi"] = r.rssi;
      o["open"] = r.open;
    }
    return sendJson(200, doc);
  }
  const int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    doc["scanning"] = true;
  } else if (n < 0) {
    WiFi.scanNetworks(true);
    doc["scanning"] = true;
  } else {
    JsonArray list = doc["networks"].to<JsonArray>();
    for (int i = 0; i < n; i++) {
      const String ssid = WiFi.SSID(i);
      if (ssid.isEmpty()) continue;
      bool dup = false;  // results are sorted by signal; keep the strongest
      for (JsonObject o : list) dup |= (ssid == o["ssid"].as<const char*>());
      if (dup) continue;
      JsonObject o = list.add<JsonObject>();
      o["ssid"] = ssid;
      o["rssi"] = WiFi.RSSI(i);
      o["open"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
    }
    WiFi.scanDelete();
  }
  sendJson(200, doc);
}

void handleWifi() {
  if (!requireAuth()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  const char* ssid = in["ssid"] | "";
  const char* pass = in["password"] | "";
  if (!*ssid || strlen(ssid) > 32 || strlen(pass) > 63) return sendError(400, "bad_wifi");
  settings.ssid = ssid;
  settings.password = pass;
  if (!settings.save()) return sendError(500, "save_failed");
  net::connect(settings.ssid, settings.password);
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

void handlePassword() {
  // Setting the first password needs no auth (trust on first use);
  // changing it needs the current one (or the setup AP).
  if (!requireAuth(true)) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  const String pw = in["password"] | "";
  if (pw.length() < kMinPasswordLen || pw.length() > 64) return sendError(400, "password_length");
  setAdminPassword(pw);
  if (!settings.save()) return sendError(500, "save_failed");
  log_i("admin password %s", "changed");
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

void handleMessage() {
  if (!requireAuth()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  const String text = in["text"] | "";
  if (text.length() > 128) return sendError(400, "too_long");
  funpanel::showMessage(text, constrain(in["minutes"] | 10, 1, 1440));
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

void handleFinishSetup() {
  if (!requireAuth()) return;
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
  net::finishSetup();
}

// --- hardware diagnostics (used to map pads and LEDs) ---
void handleDebugTouch() {
  if (!requireAuth()) return;
  JsonDocument doc;
  for (uint8_t i = 0; i < touch::kNumPads; i++) {
    JsonObject o = doc["pads"].add<JsonObject>();
    o["gpio"] = board::kTouchPins[i];
    o["raw"] = touch::raw(i);
    o["baseline"] = touch::baseline(i);
    o["down"] = touch::down(i);
  }
  sendJson(200, doc);
}

void handleDebugLeds() {
  if (!requireAuth()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  uint8_t c[board::kNumLeds][3] = {};
  JsonArray arr = in["colors"];
  for (uint8_t i = 0; i < board::kNumLeds && i < arr.size(); i++)
    for (uint8_t k = 0; k < 3; k++) c[i][k] = arr[i][k] | 0;
  leds::showOverride(c, constrain(in["seconds"] | 30, 1, 600) * 1000);
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

void handleDebugTouchViz() {
  if (!requireAuth()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  leds::touchViz(constrain(in["seconds"] | 300, 1, 3600) * 1000);
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

// ---------------------------------------------------------------- themes --

void handleThemes() {
  if (!requireAuth()) return;
  JsonDocument doc;
  doc["current"] = settings.theme;
  for (const String& t : settings.themes()) {
    JsonObject o = doc["themes"].add<JsonObject>();
    o["name"] = t;
    o["custom"] = settings.isCustomTheme(t);
  }
  doc["fs"]["total"] = themes::fsTotal();
  if (themes::fsUsed() >= 0) doc["fs"]["used"] = themes::fsUsed();
  sendJson(200, doc);
}

// Keep this much free so settings can always be written.
constexpr int64_t kFsReserve = 300 * 1024;

bool fsNearlyFull(int64_t needed) {
  return themes::fsUsed() >= 0 && (int64_t)themes::fsTotal() - themes::fsUsed() < kFsReserve + needed;
}

void handleThemeCreate() {
  if (!requireAuth()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  const String name = in["name"] | "";
  if (fsNearlyFull(0)) return sendError(507, "filesystem_full");
  String err;
  if (!themes::create(name, err)) return sendError(400, err.c_str());
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

String themeUploadError;
String themeUploadTmp;
File themeUploadFile;

void handleThemeUploadData() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    themeUploadError = "";
    const String name = server.arg("name");
    const String which = server.arg("digit");  // 0-9, or "colon" / "blank"
    String target;
    if (which.length() == 1 && isdigit((unsigned char)which[0])) target = themes::digitPath(name, which[0] - '0');
    else if (which == "colon" || which == "blank") target = themes::ampmPath(name, which);
    if (!isAuthorized(false)) {
      themeUploadError = "unauthorized";
    } else if (!themes::writable(name) || target.isEmpty()) {
      themeUploadError = "bad_target";
    } else if (fsNearlyFull(themes::kMaxJpegBytes)) {
      themeUploadError = "filesystem_full";
    } else {
      themeUploadTmp = target;
      themeUploadTmp.replace(".jpg", ".tmp");
      themeUploadFile = LittleFS.open(themeUploadTmp, "w");
      if (!themeUploadFile) themeUploadError = "fs_error";
    }
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (themeUploadError.length()) return;
    if (up.totalSize > themes::kMaxJpegBytes) {
      themeUploadError = "too_large";
    } else if (themeUploadFile.write(up.buf, up.currentSize) != up.currentSize) {
      themeUploadError = "fs_full";
    }
  } else if (up.status == UPLOAD_FILE_END || up.status == UPLOAD_FILE_ABORTED) {
    if (themeUploadFile) themeUploadFile.close();
    if (up.status == UPLOAD_FILE_ABORTED && themeUploadError.isEmpty()) themeUploadError = "aborted";
    if (themeUploadError.isEmpty()) {
      String err;
      if (!themes::checkJpeg(themeUploadTmp, err)) {
        themeUploadError = err;
      } else {
        String target = themeUploadTmp;
        target.replace(".tmp", ".jpg");
        File old = LittleFS.open(target, "r");  // replacing a digit frees the old file
        if (old) {
          themes::adjustUsed(-themes::blocks(old.size()));
          old.close();
          LittleFS.remove(target);
        }
        themes::adjustUsed(themes::blocks(up.totalSize));
        if (!LittleFS.rename(themeUploadTmp, target)) themeUploadError = "fs_error";
      }
    }
    if (themeUploadError.length() && themeUploadTmp.length()) LittleFS.remove(themeUploadTmp);
    themeUploadTmp = "";
  }
}

void handleThemeUploadDone() {
  if (themeUploadError == "unauthorized") {
    requireAuth();
    return;
  }
  if (themeUploadError.length()) return sendError(400, themeUploadError.c_str());
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

void handleThemeFinish() {
  if (!requireAuth()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  const String name = in["name"] | "";
  String err;
  if (!themes::finish(name, err)) return sendError(400, err.c_str());
  if (in["use"] | false) {
    settings.theme = name;
    settings.changed();
    settings.save();
  }
  mqtt::requestDiscovery();  // new entry in the Home Assistant theme list
  handleThemes();
}

void handleThemeDelete() {
  if (!requireAuth()) return;
  JsonDocument in;
  if (!parseBody(in)) return;
  const String name = in["name"] | "";
  String err;
  if (!themes::remove(name, err)) return sendError(400, err.c_str());
  if (settings.theme == name) {
    const auto& all = settings.themes();
    if (std::find(all.begin(), all.end(), String("NixieOY")) != all.end())
      settings.theme = "NixieOY";
    else if (!all.empty())
      settings.theme = all.front();
    settings.changed();
    settings.save();
  }
  mqtt::requestDiscovery();
  handleThemes();
}

void handleReboot() {
  if (!requireAuth()) return;
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
  rebootAtMs = millis() + 500;
}

// Firmware upload (multipart/form-data, field "firmware").
bool uploadAllowed = false;
bool uploadOk = false;
String uploadError;

void handleUploadData() {
  HTTPUpload& up = server.upload();
  switch (up.status) {
    case UPLOAD_FILE_START:
      uploadAllowed = isAuthorized(false);
      uploadOk = false;
      uploadError = "";
      if (!uploadAllowed) return;
      log_i("web update: %s", up.filename.c_str());
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) uploadError = Update.errorString();
      ota::showText("UPDATE");
      break;
    case UPLOAD_FILE_WRITE:
      if (!uploadAllowed || uploadError.length()) return;
      if (Update.write(up.buf, up.currentSize) != up.currentSize) {
        uploadError = Update.errorString();
      } else {
        static uint8_t lastTens = 255;
        const uint8_t tens = (up.totalSize / 100000) % 10;  // tick every 100 kB
        if (tens != lastTens) {
          lastTens = tens;
          char s[8];
          snprintf(s, sizeof(s), "UP%4u", (unsigned)(up.totalSize / 1024));
          ota::showText(s);
        }
      }
      break;
    case UPLOAD_FILE_END:
      if (!uploadAllowed || uploadError.length()) {
        Update.abort();
        return;
      }
      if (Update.end(true)) {
        uploadOk = true;
        log_i("web update ok, %u bytes", (unsigned)up.totalSize);
      } else {
        uploadError = Update.errorString();
      }
      break;
    case UPLOAD_FILE_ABORTED:
      Update.abort();
      uploadError = "aborted";
      break;
  }
}

void handleUploadDone() {
  if (!uploadAllowed) {
    requireAuth();
    return;
  }
  if (!uploadOk) {
    log_e("web update failed: %s", uploadError.c_str());
    ota::showText("UPDERR");
    JsonDocument out;
    out["error"] = "update_failed";
    out["detail"] = uploadError;
    sendJson(500, out);
    return;
  }
  ota::armTrial();
  ota::showText("REBOOT");
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
  rebootAtMs = millis() + 1000;
}

void handleNotFound() {
  WiFiClient c = server.client();
  // Captive portal: send everything on the setup AP to the setup page.
  if (net::isSetupClient(c)) {
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
    return;
  }
  server.send(404, "text/plain", "not found");
}

}  // namespace

void begin() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/settings", HTTP_GET, handleGetSettings);
  server.on("/api/settings", HTTP_POST, handlePostSettings);
  server.on("/api/wifi/scan", HTTP_GET, handleScan);
  server.on("/api/wifi", HTTP_POST, handleWifi);
  server.on("/api/password", HTTP_POST, handlePassword);
  server.on("/api/reboot", HTTP_POST, handleReboot);
  server.on("/api/message", HTTP_POST, handleMessage);
  server.on("/api/setup/finish", HTTP_POST, handleFinishSetup);
  server.on("/api/themes", HTTP_GET, handleThemes);
  server.on("/api/themes/create", HTTP_POST, handleThemeCreate);
  server.on("/api/themes/upload", HTTP_POST, handleThemeUploadDone, handleThemeUploadData);
  server.on("/api/themes/finish", HTTP_POST, handleThemeFinish);
  server.on("/api/themes/delete", HTTP_POST, handleThemeDelete);
  server.on("/api/debug/touch", HTTP_GET, handleDebugTouch);
  server.on("/api/debug/leds", HTTP_POST, handleDebugLeds);
  server.on("/api/debug/touchviz", HTTP_POST, handleDebugTouchViz);
  server.on("/api/update", HTTP_POST, handleUploadDone, handleUploadData);
  server.onNotFound(handleNotFound);
  const char* headers[] = {kCsrfHeader};
  server.collectHeaders(headers, 1);
  server.begin();
  log_i("web UI on port 80");
}

void loop() {
  server.handleClient();
  if (rebootAtMs && (int32_t)(millis() - rebootAtMs) > 0) {
    delay(100);
    ESP.restart();
  }
}

}  // namespace web
