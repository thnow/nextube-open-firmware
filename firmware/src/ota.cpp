#include "ota.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_ota_ops.h>

#include "displays.h"

#ifndef OTA_PASSWORD
#define OTA_PASSWORD ""
#endif

namespace ota {
namespace {

constexpr const char* kNvsNamespace = "oss_ota";
constexpr uint8_t kTrialMaxBoots = 3;
constexpr uint32_t kTrialHealthyMs = 60 * 1000;

Preferences prefs;
bool onTrial = false;
bool enabled = false;
bool started = false;
bool displayDirty = false;
String host;

void start() {
  ArduinoOTA.setHostname(host.c_str());
  ArduinoOTA.setMdnsEnabled(false);  // mDNS is run by net.cpp
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.setRebootOnSuccess(true);

  ArduinoOTA.onStart([]() {
    if (ArduinoOTA.getCommand() != U_FLASH) {
      // Never let an OTA overwrite the filesystem: it holds the stock themes,
      // audio and config.json. Aborting makes the following writes fail.
      log_e("OTA filesystem update refused");
      Update.abort();
      return;
    }
    log_i("OTA start");
    showText("UPDATE");
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    static int lastPct = -1;
    const int pct = total ? (int)(done * 100ULL / total) : 0;
    if (pct / 10 == lastPct / 10) return;
    lastPct = pct;
    char s[8];
    snprintf(s, sizeof(s), "UP%3d%%", pct);
    showText(s);
  });
  ArduinoOTA.onEnd([]() {
    armTrial();
    log_i("OTA done, rebooting into the new image (on trial)");
    showText("REBOOT");
  });
  ArduinoOTA.onError([](ota_error_t e) {
    log_e("OTA error %u", (unsigned)e);
    // A failed login is not worth showing (and must not deface the clock).
    if (e != OTA_AUTH_ERROR) {
      showText("OTAERR");
      delay(2000);
    }
  });

  ArduinoOTA.begin();
  MDNS.enableArduino(3232, true);
  started = true;
  log_i("OTA ready: %s.local:3232", host.c_str());
}

}  // namespace

void showText(const char* msg) {
  displayDirty = true;
  for (uint8_t i = 0; i < 6; i++) {
    char s[2] = {i < strlen(msg) ? msg[i] : ' ', 0};
    displays.drawText(i, s, TFT_CYAN);
  }
}

void armTrial() {
  // The freshly written image gets a trial; see checkRollback().
  prefs.putUChar("trial", 1);
  prefs.putUChar("boots", 0);
}

void checkRollback() {
  prefs.begin(kNvsNamespace, false);
  const esp_partition_t* running = esp_ota_get_running_partition();
  log_i("running from %s", running ? running->label : "?");

  onTrial = prefs.getUChar("trial", 0);
  if (!onTrial) return;

  const uint8_t boots = prefs.getUChar("boots", 0) + 1;
  prefs.putUChar("boots", boots);
  log_w("new image on trial, boot %u/%u", boots, kTrialMaxBoots);
  if (boots < kTrialMaxBoots) return;

  // Too many reboots without becoming healthy: go back to the other slot.
  prefs.putUChar("trial", 0);
  prefs.putUChar("boots", 0);
  const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
  if (other && esp_ota_set_boot_partition(other) == ESP_OK) {
    log_e("trial failed, rolling back to %s", other->label);
    delay(100);
    ESP.restart();
  }
  log_e("trial failed, but no other slot to roll back to");
}

void begin(const char* hostname) {
  host = hostname;
  enabled = strlen(OTA_PASSWORD) > 0;
  if (!enabled) log_w("OTA disabled: built without an OTA password (see firmware/secrets.ini.example)");
}

void loop() {
  if (onTrial && millis() > kTrialHealthyMs) {
    onTrial = false;
    prefs.putUChar("trial", 0);
    prefs.putUChar("boots", 0);
    log_i("new image healthy, trial ended");
  }
  if (!enabled) return;
  if (!started) {
    if (WiFi.status() == WL_CONNECTED) start();
    return;
  }
  ArduinoOTA.handle();
}

bool takeDisplayDirty() {
  const bool d = displayDirty;
  displayDirty = false;
  return d;
}

}  // namespace ota
