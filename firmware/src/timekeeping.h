#pragma once
#include <Arduino.h>

// System time is kept in UTC; the local time zone (with DST rules) is a
// POSIX TZ string. The PCF8563 RTC also stores UTC and is only used to have a
// sane time before the first NTP sync.
//
// Note: the stock firmware stores *local* time in the RTC. After switching
// between stock and this firmware the clock may be off by the UTC offset
// until the first NTP sync (a few seconds after Wi-Fi is up).
namespace timekeeping {

void begin(const char* tz, const char* ntp1, const char* ntp2);
// Apply a new time zone / NTP servers at runtime (strings are copied).
void configure(const char* tz, const char* ntp1, const char* ntp2);
void loop();          // call regularly; writes NTP time back to the RTC
bool valid();         // true once we have a plausible time (RTC or NTP)
bool ntpSynced();

}  // namespace timekeeping
