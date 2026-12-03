#include "power.h"

#include <time.h>

#include "displays.h"
#include "leds.h"
#include "net.h"
#include "settings.h"
#include "timekeeping.h"

namespace power {
namespace {

bool off = false;
uint32_t wakeUntil = 0;
int applied = -1;

bool awake() { return wakeUntil && (int32_t)(millis() - wakeUntil) < 0; }

bool inWindow(uint16_t now, uint16_t start, uint16_t end) {
  if (start == end) return false;
  return start < end ? (now >= start && now < end) : (now >= start || now < end);
}

}  // namespace

bool nightActive() {
  if (!settings.nightEnabled || !timekeeping::valid()) return false;
  const time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  return inWindow(lt.tm_hour * 60 + lt.tm_min, settings.nightStart, settings.nightEnd);
}

bool displaysOff() { return off; }

uint8_t level() { return applied < 0 ? settings.brightness : applied; }

void setDisplaysOff(bool v) {
  off = v;
  wakeUntil = 0;
  log_i("displays %s", off ? "off" : "on");
}

bool wake() {
  const bool dimmed = off || (nightActive() && settings.nightBrightness < settings.brightness);
  if (off) {  // a touch switches the panels back on for good
    setDisplaysOff(false);
    return true;
  }
  const bool wasAwake = awake();
  wakeUntil = millis() + kWakeMs;
  return dimmed && !wasAwake;
}

void loop() {
  static uint32_t last = 0;
  if (millis() - last < 200) return;
  last = millis();

  int level = settings.brightness;
  bool ledsDark = false;
  if (net::showSetupScreen()) {
    level = max<int>(level, 30);  // the setup screen must be readable
  } else if (off) {
    level = 0;
    ledsDark = true;
  } else if (nightActive() && !awake()) {
    level = settings.nightBrightness;
    ledsDark = settings.nightLedsOff;
  }
  leds::setSuppressed(ledsDark);
  if (level != applied) {
    applied = level;
    displays.setBrightness(level);
  }
}

}  // namespace power
