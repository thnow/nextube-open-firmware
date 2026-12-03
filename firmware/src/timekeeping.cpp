#include "timekeeping.h"

#include <RTClib.h>
#include <Wire.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <time.h>

#include "board.h"

namespace timekeeping {
namespace {

RTC_PCF8563 rtc;
bool rtcOk = false;
volatile bool syncedFlag = false;   // set from the SNTP task
bool everSynced = false;
// SNTP keeps the server name pointers, so they need stable storage.
char tzBuf[64], ntpBuf1[64], ntpBuf2[64];

// Anything before this is certainly wrong (RTC lost power, bogus NTP reply).
constexpr time_t kMinPlausible = 1735689600;  // 2025-01-01T00:00:00Z

void onSntpSync(struct timeval*) { syncedFlag = true; }

}  // namespace

void configure(const char* tz, const char* ntp1, const char* ntp2) {
  strlcpy(tzBuf, tz, sizeof(tzBuf));
  strlcpy(ntpBuf1, ntp1, sizeof(ntpBuf1));
  strlcpy(ntpBuf2, ntp2, sizeof(ntpBuf2));
  // configTzTime stops SNTP, sets the servers and TZ, and restarts it.
  configTzTime(tzBuf, ntpBuf1, ntpBuf2);
  log_i("time zone %s, NTP %s / %s", tzBuf, ntpBuf1, ntpBuf2);
}

void begin(const char* tz, const char* ntp1, const char* ntp2) {
  setenv("TZ", tz, 1);
  tzset();

  Wire.begin(board::kI2cSda, board::kI2cScl, board::kI2cFreq);
  rtcOk = rtc.begin(&Wire);
  if (!rtcOk) {
    log_w("PCF8563 not found");
  } else if (rtc.lostPower()) {
    log_w("RTC lost power, ignoring its time");
  } else {
    const time_t t = rtc.now().unixtime();
    if (t >= kMinPlausible) {
      struct timeval tv = {.tv_sec = t, .tv_usec = 0};
      settimeofday(&tv, nullptr);
      log_i("time from RTC: %ld (UTC)", (long)t);
    }
  }

  // ESP-IDF SNTP validates replies (mode, stratum/KoD, zero timestamps),
  // unlike the NTPClient library used by the stock firmware.
  sntp_set_time_sync_notification_cb(onSntpSync);
  sntp_set_sync_interval(60 * 60 * 1000);  // hourly
  configure(tz, ntp1, ntp2);
}

void loop() {
  if (!syncedFlag) return;
  syncedFlag = false;
  everSynced = true;
  const time_t now = time(nullptr);
  log_i("NTP sync: %ld", (long)now);
  if (rtcOk && now >= kMinPlausible) {
    rtc.adjust(DateTime((uint32_t)now));
    rtc.start();
  }
}

bool valid() { return time(nullptr) >= kMinPlausible; }
bool ntpSynced() { return everSynced; }

}  // namespace timekeeping
