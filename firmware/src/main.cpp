#ifndef NEXTUBE_DIAG
// Open firmware for the Rotrics Nextube: clock with the stock themes, NTP with
// DST, web UI with setup access point, OTA updates with rollback.

#include <Arduino.h>
#include <LittleFS.h>
#include <WiFi.h>

#include "board.h"
#include "climate.h"
#include "displays.h"
#include "funpanel.h"
#include "leds.h"
#include "mqtt.h"
#include "net.h"
#include "ota.h"
#include "power.h"
#include "themes.h"
#include "settings.h"
#include "timekeeping.h"
#include "touch.h"
#include "version.h"
#include "web.h"

static constexpr const char* kHostname = "nextube";

static int8_t shown[board::kNumDisplays];  // digit currently on each panel, -1 = unknown
// Codes in shown[] besides the digits 0-9:
static constexpr int8_t kColon = 10, kBlank = 11, kFun = 12;

static void showDigit(uint8_t panel, uint8_t digit) {
  if (shown[panel] == digit) return;
  if (!displays.drawJpg(panel, settings.digitPath(digit).c_str())) {
    char s[2] = {char('0' + digit), 0};
    displays.drawText(panel, s);
  }
  shown[panel] = digit;
}

// The theme's own colon / empty-tube images (all stock themes have them).
static void showColon(uint8_t panel, bool on) {
  const int8_t code = on ? kColon : kBlank;
  if (shown[panel] == code) return;
  const String path = String(Settings::kThemesDir) + "/" + settings.theme + "/AMPM/" + (on ? "colon.jpg" : "blank.jpg");
  if (!displays.drawJpg(panel, path.c_str())) displays.drawColon(panel, on);
  shown[panel] = code;
}

// "hhmm" layout, or a pushed message that needs the sixth panel.
static bool hhmmLayout() { return settings.layout == "hhmm" || funpanel::hasMessage(); }

static void showStatus(const char* msg) {
  // Spread a short status word over the panels, one character each.
  for (uint8_t i = 0; i < board::kNumDisplays; i++) {
    char s[2] = {i < strlen(msg) ? msg[i] : ' ', 0};
    displays.drawText(i, s, TFT_ORANGE);
    shown[i] = -1;
  }
}

static void invalidate() { memset(shown, -1, sizeof(shown)); }

// Shown while the setup AP is the only way in: how to join it.
static void drawSetupScreen() {
  const String& ssid = net::apSsid();
  const String& key = net::apKey();
  const String qr = "WIFI:T:WPA;S:" + ssid + ";P:" + key + ";;";
  const String netId = ssid.substring(ssid.indexOf('-') + 1);
  displays.drawLines(0, "WiFi", "Setup", nullptr, TFT_ORANGE);
  displays.drawQr(1, qr.c_str());
  displays.drawLines(2, "Network", "Nextube-", netId.c_str());
  displays.drawLines(3, "Key", key.substring(0, 4).c_str(), key.substring(4).c_str());
  displays.drawLines(4, "Then", "open", "192.168.4.1");
  displays.drawLines(5, "", "", "");
  invalidate();
}

// Temperature and humidity with the theme's big digits and its MutiInfo
// symbols:  [T][T][°C] [H][H][%]. Redraws only when a value changes.
static int climateShownT = INT_MIN, climateShownH = INT_MIN;

static void drawClimate() {
  float tf = climate::temperature();
  if (settings.fahrenheit) tf = tf * 9 / 5 + 32;
  const int t = lroundf(tf);
  const int h = min(99L, lroundf(climate::humidity()));
  const String base = "/images/themes/" + settings.theme + "/MutiInfo/";
  if (t != climateShownT) {
    if (t >= 0 && t <= 99) {
      displays.drawJpg(0, settings.digitPath(t / 10).c_str());
      displays.drawJpg(1, settings.digitPath(t % 10).c_str());
    } else {
      char s[8];
      snprintf(s, sizeof(s), "%d", t);
      displays.drawLines(0, s);
      displays.drawLines(1, "");
    }
    const String sym = base + (settings.fahrenheit ? "Temperature/degreef.jpg" : "Temperature/degreec.jpg");
    if (!displays.drawJpgCentered(2, sym.c_str())) displays.drawLines(2, settings.fahrenheit ? "F" : "C");
    climateShownT = t;
  }
  if (h != climateShownH) {
    displays.drawJpg(3, settings.digitPath(h / 10).c_str());
    displays.drawJpg(4, settings.digitPath(h % 10).c_str());
    if (!displays.drawJpgCentered(5, (base + "Humidity/humidity.jpg").c_str(), 3)) displays.drawLines(5, "%");
    climateShownH = h;
  }
}

static void drawClock() {
  struct tm lt;
  const time_t now = time(nullptr);
  localtime_r(&now, &lt);
  int h = lt.tm_hour;
  if (!settings.hour24) {
    h %= 12;
    if (h == 0) h = 12;
  }
  if (hhmmLayout()) {
    // [H][H][:][M][M][fun]; the fun panel is drawn from loop()
    showDigit(0, h / 10);
    showDigit(1, h % 10);
    showColon(2, !settings.colonBlink || lt.tm_sec % 2 == 0);
    showDigit(3, lt.tm_min / 10);
    showDigit(4, lt.tm_min % 10);
    return;
  }
  const uint8_t d[6] = {uint8_t(h / 10), uint8_t(h % 10), uint8_t(lt.tm_min / 10),
                        uint8_t(lt.tm_min % 10), uint8_t(lt.tm_sec / 10), uint8_t(lt.tm_sec % 10)};
  for (uint8_t i = 0; i < 6; i++) showDigit(i, d[i]);
}

void setup() {
  Serial.begin(115200);
  log_i("Nextube open firmware " FW_VERSION ", built " __DATE__ " " __TIME__);
  memset(shown, -1, sizeof(shown));
  ota::checkRollback();  // may switch back to the previous slot and restart
#ifdef NEXTUBE_CRASH_TEST
  // Rollback test build: crash a few seconds into every boot.
  //   PLATFORMIO_BUILD_FLAGS=-DNEXTUBE_CRASH_TEST pio run -e ota -t upload
  log_e("CRASH TEST build, aborting in 3 s");
  delay(3000);
  abort();
#endif

  displays.begin();
  leds::begin();

  // Mount read-only in spirit: never format, the partition holds all themes.
  if (!LittleFS.begin(false, "/littlefs", 10, "spiffs")) {
    log_e("LittleFS mount failed (not formatting!)");
  }
  settings.load();
  displays.setBrightness(settings.brightness);

  // Panel order check: each panel shows its index (1..6) for a moment.
  for (uint8_t i = 0; i < board::kNumDisplays; i++) showDigit(i, i + 1);
  // Count filesystem usage in the background. It holds the LittleFS lock for
  // ~4.5 s, so start it while the panel check is on screen anyway.
  themes::begin();
  delay(1500);

  timekeeping::begin(settings.tz.c_str(), settings.ntp1.c_str(), settings.ntp2.c_str());

  climate::begin();
  touch::begin();
  net::begin(kHostname);
  ota::begin(kHostname);
  web::begin();
  mqtt::begin();
  if (!timekeeping::valid() && !net::showSetupScreen()) showStatus(" WIFI ");
}

// Re-apply settings changed through the web UI.
static void applySettings() {
  // Initialised on the first call (before any change): what is active now.
  static String tz = settings.tz, ntp1 = settings.ntp1, ntp2 = settings.ntp2;
  static uint32_t applied = 0;
  if (settings.revision == applied) return;
  applied = settings.revision;
  if (tz != settings.tz || ntp1 != settings.ntp1 || ntp2 != settings.ntp2) {
    tz = settings.tz;
    ntp1 = settings.ntp1;
    ntp2 = settings.ntp2;
    timekeeping::configure(tz.c_str(), ntp1.c_str(), ntp2.c_str());
  }
  invalidate();  // theme or 12/24h may have changed
}

static void stepTheme(int dir) {
  const auto& all = settings.themes();
  if (all.empty()) return;
  int i = 0;
  for (size_t k = 0; k < all.size(); k++)
    if (all[k] == settings.theme) i = k;
  i = (i + dir + (int)all.size()) % all.size();
  settings.theme = all[i];
  log_i("theme %s", settings.theme.c_str());
  settings.changed();
  settings.saveSoon();
}

static void stepBrightness(int delta) {
  settings.brightness = constrain((int)settings.brightness + delta, 1, 100);
  settings.changed();
  settings.saveSoon();
}

static void toggleLeds() {
  static String lastOn = "static";
  if (settings.ledMode == "off") {
    settings.ledMode = lastOn;
  } else {
    lastOn = settings.ledMode;
    settings.ledMode = "off";
  }
  log_i("LEDs %s", settings.ledMode.c_str());
  settings.changed();
  settings.saveSoon();
}

// Touch pads, left to right: 0 = left, 1 = middle, 2 = right.
//   left   click: previous theme      hold: darker (repeats)
//   middle click: LEDs on/off         hold 1 s: panels off/on, hold 8 s: setup Wi-Fi
//   right  click: next theme          hold: brighter (repeats)
// While the panels are off or dimmed by night mode, the first touch only wakes them.
static void handleTouch(const touch::Press& p) {
  using touch::Event;
  log_i("touch pad %u: %s", p.pad, touch::eventName(p.event));
  if (net::manualSetup()) {  // any click closes a setup AP opened by touch
    if (p.event == Event::Click) net::finishSetup();
    return;
  }
  if (p.pad == 1 && p.event == Event::VeryLong) {
    power::setDisplaysOff(false);
    net::openSetup();
    return;
  }
  // Repeat/VeryLong continue a press that already woke the clock (or not):
  // they must not count as a new touch.
  if (p.event != Event::Repeat && p.event != Event::VeryLong && power::wake()) return;
  const bool hold = p.event == Event::Long || p.event == Event::Repeat;
  switch (p.pad) {
    case 0:
      if (p.event == Event::Click) stepTheme(-1);
      if (hold) stepBrightness(-5);
      break;
    case 1:
      if (p.event == Event::Click) toggleLeds();
      if (p.event == Event::Long) power::setDisplaysOff(true);
      break;
    case 2:
      if (p.event == Event::Click) stepTheme(+1);
      if (hold) stepBrightness(+5);
      break;
  }
}

// While timekeeping waits for a second boundary (RTC maintenance, a few
// seconds every 6 h), keep the clock digits running.
static bool clockOnScreen = false;
static void idleTick() {
  static time_t last = 0;
  const time_t n = time(nullptr);
  if (clockOnScreen && n != last) {
    last = n;
    drawClock();
  }
}

// Microseconds into the current second.
static int32_t usInSecond() {
  timeval tv;
  gettimeofday(&tv, nullptr);
  return tv.tv_usec;
}

void loop() {
  timekeeping::loop(idleTick);
  net::loop();
  ota::loop();
  web::loop();
  mqtt::loop();
  applySettings();
  settings.loop();
  climate::loop();
  touch::loop();
  for (touch::Press p; touch::next(p);) handleTouch(p);
  power::loop();
  leds::loop();
  if (ota::takeDisplayDirty()) invalidate();  // force full redraw

  static bool setupShown = false;
  const bool screenChanged = net::takeScreenDirty();
  clockOnScreen = false;
  if (net::showSetupScreen()) {
    if (!setupShown || screenChanged) drawSetupScreen();
    setupShown = true;
    delay(5);
    return;
  }
  if (setupShown) {
    setupShown = false;
    invalidate();
    if (!timekeeping::valid()) showStatus(" WIFI ");
  }

  // Every climateEvery seconds, show temperature/humidity for climateDuration
  // seconds (phase-shifted by half a period, so not at the minute change).
  static bool climateOn = false;
  // Change the digits right on the second: if the boundary is a few ms away,
  // wait for it here instead of drawing up to one loop pass (or a frame) late.
  if (timekeeping::valid() && usInSecond() > 985000) {
    const time_t s = time(nullptr);
    while (time(nullptr) == s) {
    }
  }
  const time_t now = time(nullptr);
  const bool wantClimate = settings.climateShow && climate::valid() && timekeeping::valid() &&
                           (now + settings.climateEvery / 2) % settings.climateEvery < settings.climateDuration;
  if (wantClimate) {
    static uint32_t rev = 0;
    if (!climateOn || rev != settings.revision) {
      climateShownT = climateShownH = INT_MIN;  // theme/unit may have changed
      rev = settings.revision;
    }
    climateOn = true;
    drawClimate();
    invalidate();
    delay(5);
    return;
  }
  if (climateOn) {
    climateOn = false;
    invalidate();
  }

  clockOnScreen = timekeeping::valid();
  static time_t lastDrawn = 0;
  if (timekeeping::valid() && now != lastDrawn) {
    lastDrawn = now;
    drawClock();
  }
  if (timekeeping::valid() && hhmmLayout()) {
    if (shown[5] != kFun) {
      funpanel::invalidate();
      shown[5] = kFun;
    }
    struct tm lt;
    localtime_r(&now, &lt);
    // no animation frame (~15 ms) right before a second boundary
    if (usInSecond() < 970000) funpanel::loop(5, lt, power::level() == 0);
  }
  delay(5);
}

#endif  // NEXTUBE_DIAG
