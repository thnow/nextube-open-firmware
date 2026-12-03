#ifndef NEXTUBE_DIAG
// Open firmware for the Rotrics Nextube - milestone 1:
// six panels, stock themes from LittleFS, correct local time incl. DST.

#include <Arduino.h>
#include <LittleFS.h>
#include <WiFi.h>

#include "board.h"
#include "displays.h"
#include "ota.h"
#include "settings.h"
#include "timekeeping.h"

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
  log_i("Nextube open firmware, built " __DATE__ " " __TIME__);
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

  if (settings.ssid.length()) {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(kHostname);
    WiFi.setAutoReconnect(true);
    WiFi.begin(settings.ssid.c_str(), settings.password.c_str());
  }
  ota::begin(kHostname);
  if (!timekeeping::valid()) showStatus(settings.ssid.length() ? " WIFI " : "NOWIFI");
}

void loop() {
  timekeeping::loop();
  ota::loop();
  if (ota::takeDisplayDirty()) memset(shown, -1, sizeof(shown));  // force full redraw

  static wl_status_t lastWifi = WL_IDLE_STATUS;
  const wl_status_t w = WiFi.status();
  if (w != lastWifi) {
    lastWifi = w;
    if (w == WL_CONNECTED) log_i("Wi-Fi up, IP %s", WiFi.localIP().toString().c_str());
  }

  static time_t lastDrawn = 0;
  const time_t now = time(nullptr);
  if (timekeeping::valid() && now != lastDrawn) {
    lastDrawn = now;
    drawClock();
  }
  delay(20);
}

#endif  // NEXTUBE_DIAG
