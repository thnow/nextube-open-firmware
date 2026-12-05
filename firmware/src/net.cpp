#include "net.h"

#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>

#include "settings.h"

namespace net {
namespace {

constexpr uint32_t kApAfterMs = 60 * 1000;       // no station link this long -> open AP
constexpr uint32_t kApCloseAfterMs = 30 * 1000;  // station up this long -> close AP
constexpr uint32_t kRetryMs = 3 * 60 * 1000;     // station retry while AP is idle
constexpr uint32_t kManualIdleMs = 10 * 60 * 1000;  // manual setup AP without clients

const IPAddress kApIp(192, 168, 4, 1);

DNSServer dns;
String host;
String apName, apPass;
bool apOn = false;
bool mdnsOn = false;
bool everConnected = false;
bool screenDirty = false;
#ifdef NEXTUBE_FORCE_SETUP
bool forceSetup = true;  // cleared once the user picks a network
#else
bool forceSetup = false;
#endif
uint32_t lastStaOkMs = 0;
uint32_t staUpSinceMs = 0;
uint32_t lastRetryMs = 0;
uint32_t closeAtMs = 0;  // explicit "finish setup"
bool manual = false;     // opened on request (touch)
uint32_t apSinceMs = 0;
uint32_t lastApClientMs = 0;
std::vector<ScanResult> scanCache;

void scanBeforeAp() {
  // Synchronous scan in plain station mode, before the AP exists (~2-4 s).
  WiFi.mode(WIFI_STA);
  const int n = WiFi.scanNetworks(false, false);
  scanCache.clear();
  for (int i = 0; i < n; i++) {
    const String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;
    bool dup = false;  // sorted by signal strength; keep the strongest
    for (const auto& r : scanCache) dup |= (r.ssid == ssid);
    if (!dup) scanCache.push_back({ssid, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
  }
  WiFi.scanDelete();
  log_i("setup scan: %u networks", (unsigned)scanCache.size());
}

void startAp() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char name[20];
  snprintf(name, sizeof(name), "Nextube-%02X%02X", mac[4], mac[5]);
  apName = name;
  char key[9];
  for (int i = 0; i < 8; i++) key[i] = '0' + esp_random() % 10;
  key[8] = 0;
  apPass = key;

  // While the AP serves a phone, automatic station reconnects would make the
  // radio hop channels and drop the phone. Retry manually instead.
  WiFi.setAutoReconnect(false);
  scanBeforeAp();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(kApIp, kApIp, IPAddress(255, 255, 255, 0));
  WiFi.softAP(apName.c_str(), apPass.c_str());
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", kApIp);
  apOn = true;
  screenDirty = true;
  lastRetryMs = apSinceMs = lastApClientMs = millis();
  log_w("setup AP %s up (key %s), http://%s/", apName.c_str(), apPass.c_str(),
        kApIp.toString().c_str());
}

void stopAp() {
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  apOn = false;
  manual = false;
  closeAtMs = 0;
  screenDirty = true;
  log_i("setup AP closed");
}

}  // namespace

void begin(const char* hostname) {
  host = hostname;
  WiFi.persistent(false);  // credentials live in /oss/settings.json, not NVS
  WiFi.mode(WIFI_STA);
  // No modem sleep: it holds incoming packets until the next beacon, which
  // spoils NTP timing (and slows the web UI). The clock runs on mains power.
  WiFi.setSleep(false);
  WiFi.setHostname(hostname);
  lastStaOkMs = millis();
#ifdef NEXTUBE_FORCE_SETUP
  // Test build: always start in setup mode, as if no Wi-Fi was configured.
  //   PLATFORMIO_BUILD_FLAGS=-DNEXTUBE_FORCE_SETUP pio run -e ota -t upload
  log_w("FORCE_SETUP test build");
  startAp();
#ifndef NEXTUBE_FORCE_SETUP_KEEP_STA  // variant: also join the configured network
  return;
#endif
#endif
  if (settings.ssid.length()) {
    WiFi.setAutoReconnect(true);
    WiFi.begin(settings.ssid.c_str(), settings.password.c_str());
  } else {
    startAp();
  }
}

void connect(const String& ssid, const String& password) {
  log_i("connecting to new network");
  forceSetup = false;
  WiFi.disconnect(false);
  WiFi.begin(ssid.c_str(), password.c_str());
  lastStaOkMs = lastRetryMs = millis();
}

void loop() {
  const uint32_t now = millis();
  const bool up = WiFi.status() == WL_CONNECTED;
  if (up) {
    lastStaOkMs = now;
    if (!staUpSinceMs) {
      staUpSinceMs = now;
      log_i("Wi-Fi up, IP %s", WiFi.localIP().toString().c_str());
    }
    if (!everConnected) {
      everConnected = true;
      screenDirty = true;
    }
    if (!mdnsOn && MDNS.begin(host.c_str())) {
      MDNS.addService("http", "tcp", 80);
      mdnsOn = true;
    }
  } else {
    staUpSinceMs = 0;
  }

  if (!apOn) {
    if (!up && now - lastStaOkMs > kApAfterMs) startAp();
    return;
  }

  dns.processNextRequest();
  if (WiFi.softAPgetStationNum() > 0) lastApClientMs = now;
  if (closeAtMs && (int32_t)(now - closeAtMs) >= 0) {
    stopAp();
  } else if (manual) {
    if (now - lastApClientMs > kManualIdleMs) stopAp();
  } else if (up && settings.ssid.length() && now - staUpSinceMs > kApCloseAfterMs) {
    stopAp();
  } else if (!up && settings.ssid.length() && !forceSetup && WiFi.softAPgetStationNum() == 0 &&
             now - lastRetryMs > kRetryMs) {
    lastRetryMs = now;
    log_i("retrying Wi-Fi");
    WiFi.begin(settings.ssid.c_str(), settings.password.c_str());
  }
}

const std::vector<ScanResult>& setupScanResults() { return scanCache; }

void finishSetup() {
  if (apOn) closeAtMs = millis() + 2000;
}

bool staConnected() { return WiFi.status() == WL_CONNECTED; }
bool apActive() { return apOn; }
const String& apSsid() { return apName; }
const String& apKey() { return apPass; }
bool showSetupScreen() { return apOn && (!everConnected || manual); }

void openSetup() {
  if (apOn) {
    manual = true;
    screenDirty = true;
    return;
  }
  manual = true;
  startAp();
}

bool manualSetup() { return apOn && manual; }

bool takeScreenDirty() {
  const bool d = screenDirty;
  screenDirty = false;
  return d;
}

bool isSetupClient(WiFiClient& client) { return apOn && client.localIP() == kApIp; }

}  // namespace net
