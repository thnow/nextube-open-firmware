#pragma once
#include <Arduino.h>
#include <WiFiClient.h>

#include <vector>

// Wi-Fi station + setup access point.
//
// If no Wi-Fi is configured, or the configured network cannot be reached for
// a while, the Nextube opens a WPA2 access point "Nextube-XXXX". Its random
// key is shown on the panels, so joining it proves physical access. A DNS
// catch-all makes phones open the setup page as a captive portal.
namespace net {

void begin(const char* hostname);
void loop();

struct ScanResult {
  String ssid;
  int32_t rssi;
  bool open;
};

// Networks seen right before the setup AP was opened. Scanning while the AP
// serves a phone makes the radio hop channels and drops the phone, so the
// setup page uses this list instead of a live scan.
const std::vector<ScanResult>& setupScanResults();

// Open the setup AP on request (touch: hold the middle pad), even while the
// home network works. Shows the setup screen; closes after "Finish setup",
// another request, or 10 minutes without a phone connected.
void openSetup();
bool manualSetup();

// Close the setup AP shortly (after the HTTP response has gone out).
void finishSetup();

// Connect to a new network (keeps the setup AP up until it works).
void connect(const String& ssid, const String& password);

bool staConnected();
bool apActive();
const String& apSsid();
const String& apKey();

// True if the panels should show the setup screen instead of the clock:
// AP active and the station has not been connected since boot.
bool showSetupScreen();
// True once whenever the setup screen content changed.
bool takeScreenDirty();

// True if this HTTP client talks to us through the setup AP.
bool isSetupClient(WiFiClient& client);

}  // namespace net
