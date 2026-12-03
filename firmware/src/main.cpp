#ifndef NEXTUBE_DIAG
// Open firmware for the Rotrics Nextube: clock with the stock themes, NTP with
// DST, web UI with setup access point, OTA updates with rollback.

#include <Arduino.h>
#include <LittleFS.h>
#include <WiFi.h>

#include "board.h"
#include "displays.h"
#include "net.h"
#include "ota.h"
#include "settings.h"
#include "timekeeping.h"
#include "version.h"
#include "web.h"

static constexpr const char* kHostname = "nextube";

static int8_t shown[board::kNumDisplays];  // digit currently on each panel, -1 = unknown

static void showDigit(uint8_t panel, uint8_t digit) {
  if (shown[panel] == digit) return;
  if (!displays.drawJpg(panel, settings.digitPath(digit).c_str())) {
    char s[2] = {char('0' + digit), 0};
    displays.drawText(panel, s);
  }
  shown[panel] = digit;
}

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

static void drawClock() {
  struct tm lt;
  const time_t now = time(nullptr);
  localtime_r(&now, &lt);
  int h = lt.tm_hour;
  if (!settings.hour24) {
    h %= 12;
    if (h == 0) h = 12;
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

  // Mount read-only in spirit: never format, the partition holds all themes.
  if (!LittleFS.begin(false, "/littlefs", 10, "spiffs")) {
    log_e("LittleFS mount failed (not formatting!)");
  }
  settings.load();
  displays.setBrightness(settings.brightness);

  // Panel order check: each panel shows its index (1..6) for a moment.
  for (uint8_t i = 0; i < board::kNumDisplays; i++) showDigit(i, i + 1);
  delay(1500);

  timekeeping::begin(settings.tz.c_str(), settings.ntp1.c_str(), settings.ntp2.c_str());

  net::begin(kHostname);
  ota::begin(kHostname);
  web::begin();
  if (!timekeeping::valid() && !net::showSetupScreen()) showStatus(" WIFI ");
}

// Re-apply settings changed through the web UI.
static void applySettings() {
  // Initialised on the first call (before any change): what is active now.
  static String tz = settings.tz, ntp1 = settings.ntp1, ntp2 = settings.ntp2;
  static uint32_t applied = 0;
  if (settings.revision == applied) return;
  applied = settings.revision;
  displays.setBrightness(settings.brightness);
  if (tz != settings.tz || ntp1 != settings.ntp1 || ntp2 != settings.ntp2) {
    tz = settings.tz;
    ntp1 = settings.ntp1;
    ntp2 = settings.ntp2;
    timekeeping::configure(tz.c_str(), ntp1.c_str(), ntp2.c_str());
  }
  invalidate();  // theme or 12/24h may have changed
}

void loop() {
  timekeeping::loop();
  net::loop();
  ota::loop();
  web::loop();
  applySettings();
  if (ota::takeDisplayDirty()) invalidate();  // force full redraw

  static bool setupShown = false;
  const bool screenChanged = net::takeScreenDirty();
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

  static time_t lastDrawn = 0;
  const time_t now = time(nullptr);
  if (timekeeping::valid() && now != lastDrawn) {
    lastDrawn = now;
    drawClock();
  }
  delay(5);
}

#endif  // NEXTUBE_DIAG
