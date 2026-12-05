#pragma once
#include <Arduino.h>

// System time is kept in UTC; the local time zone (with DST rules) is a
// POSIX TZ string.
//
// NTP: an own client (not lwIP's SNTP, which ignores the network delay) runs
// in a separate task: four-timestamp offset/delay calculation like ntpd,
// several samples per poll (the one with the shortest round trip wins),
// strict reply checks, Kiss-o'-Death handling. Small offsets are slewed with
// adjtime(), the ESP32 crystal's frequency error is learned, corrected
// continuously and kept across restarts. Poll interval 64 s ... 1024 s.
//
// RTC (PCF8563): also UTC. Written after the first sync and every 6 h with
// its divider chain released so that it ticks on the true second boundary
// (measured and self-calibrating). At boot the time is taken on the RTC's
// second edge. Each write first measures how far the RTC drifted.
//
// Note: the stock firmware stores *local* time in the RTC. After switching
// between stock and this firmware the clock may be off by the UTC offset
// until the first NTP sync (a few seconds after Wi-Fi is up).
namespace timekeeping {

void begin(const char* tz, const char* ntp1, const char* ntp2);
// Apply a new time zone / NTP servers at runtime (strings are copied).
void configure(const char* tz, const char* ntp1, const char* ntp2);
// Call regularly from the main task: RTC maintenance (I2C). `idle` is called
// while it waits for second boundaries (e.g. to keep the display updated).
void loop(void (*idle)() = nullptr);
bool valid();      // true once we have a plausible time (RTC or NTP)
bool ntpSynced();

struct Status {
  bool synced = false;
  int32_t offsetUs = 0;  // last measured offset (before correction)
  int32_t delayUs = 0;   // its round-trip delay
  uint8_t stratum = 0;
  char server[64] = "";
  char ip[16] = "";
  time_t lastSync = 0;   // UTC
  uint32_t pollS = 0;    // current poll interval
  float ppm = 0;         // frequency correction applied to the ESP32 clock
  uint32_t steps = 0;    // hard time steps since boot
  bool rtcOk = false;
  bool rtcMeasured = false;
  float rtcErrorMs = 0;  // RTC minus true time, measured before the last write
  float rtcPpm = 0;      // RTC drift derived from that (if the interval was long enough)
  int32_t rtcAlignUs = 0;  // remaining RTC tick offset after the last write
  char lastError[32] = "";
};
Status status();

}  // namespace timekeeping
