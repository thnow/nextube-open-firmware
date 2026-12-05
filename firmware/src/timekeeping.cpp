#include "timekeeping.h"

#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_timer.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <sys/time.h>
#include <time.h>

#include "board.h"

namespace timekeeping {
namespace {

// Anything before this is certainly wrong (RTC lost power, bogus NTP reply).
constexpr time_t kMinPlausible = 1735689600;  // 2025-01-01T00:00:00Z

constexpr int64_t kStepUs = 128000;         // larger offsets are stepped, smaller ones slewed (as ntpd)
constexpr uint32_t kMinPollS = 64, kMaxPollS = 1024;
constexpr int kSamples = 4;                 // per poll, 1 s apart
constexpr int64_t kMaxDelayUs = 500000;
constexpr float kMaxPpm = 500;
constexpr uint32_t kRtcEveryS = 6 * 3600;
constexpr uint32_t kNtpEpochOffset = 2208988800UL;  // 1900 -> 1970

constexpr uint8_t kRtcAddr = 0x51;
// PCF8563 datasheet: the first increment after releasing STOP comes 0.507813 s
// later. Learned from measurements after each write.
constexpr int32_t kRtcReleaseDefaultUs = 507813;

Preferences prefs;
SemaphoreHandle_t lock;
char tzBuf[64], servers[2][64];
Status st;
volatile bool everSynced = false;
volatile bool rtcDue = false;
uint32_t lastRtcWriteMono = 0;  // seconds (esp_timer)
int32_t rtcReleaseUs = kRtcReleaseDefaultUs;
float ppm = 0;

int64_t nowUs() {
  timeval tv;
  gettimeofday(&tv, nullptr);
  return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}
uint32_t monoS() { return esp_timer_get_time() / 1000000; }

void setError(const char* e) {
  xSemaphoreTake(lock, portMAX_DELAY);
  strlcpy(st.lastError, e, sizeof(st.lastError));
  xSemaphoreGive(lock);
}

// ------------------------------------------------------------------ NTP --

void putTs(uint8_t* p, int64_t us) {
  const uint32_t sec = (uint32_t)(us / 1000000) + kNtpEpochOffset;
  const uint32_t frac = (uint32_t)(((uint64_t)(us % 1000000) << 32) / 1000000);
  for (int i = 0; i < 4; i++) p[i] = sec >> (24 - 8 * i), p[4 + i] = frac >> (24 - 8 * i);
}

int64_t getTs(const uint8_t* p) {
  const uint32_t sec = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
  const uint32_t frac = (uint32_t)p[4] << 24 | p[5] << 16 | p[6] << 8 | p[7];
  if (!sec && !frac) return 0;
  // Era 0 ends in 2036; timestamps below 1970 belong to era 1.
  const int64_t s = sec >= kNtpEpochOffset ? (int64_t)sec - kNtpEpochOffset : (int64_t)sec + 4294967296LL - kNtpEpochOffset;
  return s * 1000000 + (((uint64_t)frac * 1000000) >> 32);
}

struct Sample {
  int64_t offset = 0, delay = 0;
  uint8_t stratum = 0;
  char kod[5] = "";
};

bool query(int sock, const sockaddr_in& to, Sample& s) {
  uint8_t req[48] = {0}, r[48];
  req[0] = (0 << 6) | (4 << 3) | 3;  // LI 0, version 4, client
  const int64_t t1 = nowUs();
  putTs(req + 40, t1);
  if (sendto(sock, req, sizeof(req), 0, (const sockaddr*)&to, sizeof(to)) != sizeof(req)) return false;
  int64_t t4;
  while (true) {
    sockaddr_in from;
    socklen_t fl = sizeof(from);
    const int n = recvfrom(sock, r, sizeof(r), 0, (sockaddr*)&from, &fl);
    t4 = nowUs();
    if (n < 0) return false;  // timeout
    // Only the answer to this request counts (server address, echoed origin).
    if (n >= 48 && from.sin_addr.s_addr == to.sin_addr.s_addr && memcmp(r + 24, req + 40, 8) == 0) break;
  }
  const uint8_t li = r[0] >> 6, vn = (r[0] >> 3) & 7, mode = r[0] & 7;
  s.stratum = r[1];
  if (mode != 4 || vn < 3 || vn > 4) return false;
  if (s.stratum == 0) {  // Kiss-o'-Death: code in the reference id
    memcpy(s.kod, r + 12, 4);
    s.kod[4] = 0;
    return false;
  }
  if (li == 3 || s.stratum > 15) return false;  // unsynchronised server
  const int64_t t2 = getTs(r + 32), t3 = getTs(r + 40);
  if (!t2 || !t3) return false;
  s.offset = ((t2 - t1) + (t3 - t4)) / 2;
  s.delay = (t4 - t1) - (t3 - t2);
  return s.delay >= 0 && s.delay <= kMaxDelayUs;
}

// One poll: a few samples from the first server that answers.
bool poll(Sample& best, char* server, char* ip) {
  char names[2][64];
  xSemaphoreTake(lock, portMAX_DELAY);
  memcpy(names, servers, sizeof(names));
  xSemaphoreGive(lock);
  for (int i = 0; i < 2; i++) {
    if (!*names[i] || (i == 1 && !strcmp(names[0], names[1]))) continue;
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(names[i], "123", &hints, &res) != 0 || !res) {
      setError("DNS lookup failed");
      continue;
    }
    const sockaddr_in addr = *(sockaddr_in*)res->ai_addr;
    freeaddrinfo(res);
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) return false;
    timeval to = {1, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof(to));
    int n = 0;
    for (int k = 0; k < kSamples; k++) {
      Sample s;
      if (query(sock, addr, s)) {
        if (!n || s.delay < best.delay) best = s;
        n++;
      } else if (s.kod[0]) {
        log_w("NTP %s: Kiss-o'-Death %s", names[i], s.kod);
        char e[32];
        snprintf(e, sizeof(e), "server said %s", s.kod);
        setError(e);
        break;
      }
      if (k + 1 < kSamples) vTaskDelay(pdMS_TO_TICKS(1000));
    }
    close(sock);
    if (n) {
      strlcpy(server, names[i], 64);
      inet_ntoa_r(addr.sin_addr, ip, 16);
      return true;
    }
    if (!st.lastError[0]) setError("no answer");
  }
  return false;
}

void slew(int64_t us) {
  timeval d = {(time_t)(us / 1000000), (suseconds_t)(us % 1000000)};
  adjtime(&d, nullptr);  // replaces any correction still pending
}

void ntpTask(void*) {
  uint32_t pollS = kMinPollS;
  uint32_t nextPoll = 0;       // monoS
  uint32_t lastSync = 0;       // monoS of the last slewed (not stepped) sync, for the frequency
  uint32_t lastPpmSave = 0;
  float savedPpm = ppm;
  int64_t lastTick = esp_timer_get_time();
  double carry = 0;            // sub-microsecond part of the frequency correction
  uint32_t failures = 0;
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Continuous frequency correction: add ppm * elapsed to the pending slew.
    const int64_t mono = esp_timer_get_time();
    if (everSynced && ppm != 0) {
      carry += ppm * (mono - lastTick) / 1e6;
      const int64_t add = (int64_t)carry;
      carry -= add;
      if (add) {
        timeval rem;
        adjtime(nullptr, &rem);
        slew((int64_t)rem.tv_sec * 1000000 + rem.tv_usec + add);
      }
    }
    lastTick = mono;

    if (WiFi.status() != WL_CONNECTED || (int32_t)(monoS() - nextPoll) < 0) continue;
    Sample s;
    char server[64], ip[16];
    if (!poll(s, server, ip)) {
      failures++;
      nextPoll = monoS() + min<uint32_t>(15u << min<uint32_t>(failures, 6u), pollS);
      continue;
    }
    failures = 0;
    const uint32_t now = monoS();
    const bool step = !everSynced || llabs(s.offset) > kStepUs;
    if (step) {
      timeval zero = {0, 0};
      adjtime(&zero, nullptr);
      const int64_t t = nowUs() + s.offset;
      timeval tv = {(time_t)(t / 1000000), (suseconds_t)(t % 1000000)};
      settimeofday(&tv, nullptr);
      lastSync = 0;  // the next interval starts clean
      pollS = kMinPollS;
    } else {
      // What is left after the current frequency correction is the remaining
      // frequency error: fold half of it in (damped, like a simple FLL).
      if (lastSync && now - lastSync >= 60) {
        const float err = s.offset / ((now - lastSync) * 1e6f) * 1e6f;
        ppm = constrain(ppm + 0.5f * err, -kMaxPpm, kMaxPpm);
      }
      slew(s.offset);
      lastSync = now;
      const int64_t a = llabs(s.offset);
      if (a < 2000) pollS = min(pollS * 2, kMaxPollS);
      else if (a > 10000) pollS = kMinPollS;
    }
    nextPoll = now + pollS;
    if (!everSynced || now - lastRtcWriteMono >= kRtcEveryS || !lastRtcWriteMono) rtcDue = true;
    everSynced = true;

    xSemaphoreTake(lock, portMAX_DELAY);
    st.synced = true;
    st.offsetUs = s.offset;
    st.delayUs = s.delay;
    st.stratum = s.stratum;
    strlcpy(st.server, server, sizeof(st.server));
    strlcpy(st.ip, ip, sizeof(st.ip));
    st.lastSync = time(nullptr);
    st.pollS = pollS;
    st.ppm = ppm;
    if (step) st.steps++;
    st.lastError[0] = 0;
    xSemaphoreGive(lock);
    log_i("NTP %s (%s, stratum %u): offset %+.3f ms, delay %.3f ms, %s, %+.2f ppm, next in %u s", server, ip,
          s.stratum, s.offset / 1000.0, s.delay / 1000.0, step ? "stepped" : "slewed", ppm, (unsigned)pollS);

    if (fabsf(ppm - savedPpm) > 0.2f && (!lastPpmSave || now - lastPpmSave > 3600)) {
      prefs.putFloat("ppm", ppm);
      savedPpm = ppm;
      lastPpmSave = now;
    }
  }
}

// ------------------------------------------------------------------ RTC --

uint8_t bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
uint8_t tobcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

bool rtcWriteReg(uint8_t reg, const uint8_t* data, size_t n) {
  Wire.beginTransmission(kRtcAddr);
  Wire.write(reg);
  Wire.write(data, n);
  return Wire.endTransmission() == 0;
}

bool rtcReadReg(uint8_t reg, uint8_t* data, size_t n) {
  Wire.beginTransmission(kRtcAddr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(kRtcAddr, (uint8_t)n) != n) return false;
  for (size_t i = 0; i < n; i++) data[i] = Wire.read();
  return true;
}

// Time registers 02h..08h. Returns false if unreadable or "voltage low".
bool rtcRead(time_t& t) {
  uint8_t r[7];
  if (!rtcReadReg(0x02, r, 7) || (r[0] & 0x80)) return false;
  tm x = {};
  x.tm_sec = bcd(r[0] & 0x7F);
  x.tm_min = bcd(r[1] & 0x7F);
  x.tm_hour = bcd(r[2] & 0x3F);
  x.tm_mday = bcd(r[3] & 0x3F);
  x.tm_mon = bcd(r[5] & 0x1F) - 1;
  x.tm_year = bcd(r[6]) + 100;  // 2000-2099
  // timegm: RTC holds UTC
  int64_t days = 0;
  for (int y = 1970; y < 1900 + x.tm_year; y++) days += (y % 4 == 0 && (y % 100 || y % 400 == 0)) ? 366 : 365;
  static const int kCum[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  const int y = 1900 + x.tm_year;
  days += kCum[x.tm_mon] + (x.tm_mon > 1 && (y % 4 == 0 && (y % 100 || y % 400 == 0))) + x.tm_mday - 1;
  t = days * 86400 + x.tm_hour * 3600 + x.tm_min * 60 + x.tm_sec;
  return true;
}

bool rtcWriteTime(time_t t) {
  tm x;
  gmtime_r(&t, &x);
  const uint8_t r[7] = {tobcd(x.tm_sec),  tobcd(x.tm_min),     tobcd(x.tm_hour),          tobcd(x.tm_mday),
                        (uint8_t)x.tm_wday, tobcd(x.tm_mon + 1), tobcd(x.tm_year % 100)};
  return rtcWriteReg(0x02, r, 7);
}

bool rtcStop(bool stop) {
  const uint8_t v = stop ? 0x20 : 0x00;  // control/status 1: STOP bit
  return rtcWriteReg(0x00, &v, 1);
}

// Waits for the RTC's next second tick. Returns the system time at the tick
// and the RTC time just after it. Polls every ~0.4 ms (one I2C read).
bool rtcEdge(int64_t& atUs, time_t& rtcT, uint32_t timeoutMs = 1200) {
  uint8_t s0, s;
  if (!rtcReadReg(0x02, &s0, 1)) return false;
  const uint32_t t0 = millis();
  int64_t before = nowUs();
  while (millis() - t0 < timeoutMs) {
    if (!rtcReadReg(0x02, &s, 1)) return false;
    const int64_t after = nowUs();
    if ((s & 0x7F) != (s0 & 0x7F)) {
      atUs = (before + after) / 2;
      return rtcRead(rtcT);
    }
    before = after;
  }
  return false;
}

void waitUntil(int64_t us, void (*idle)()) {
  while (true) {
    const int64_t left = us - nowUs();
    if (left <= 0) return;
    if (left > 60000 && idle) idle();  // keep the display going, but not right before the moment
    else if (left > 2000) delay(1);
  }
}

// Measure the RTC, then write it so that it ticks on the true second.
void rtcMaintain(void (*idle)()) {
  // 1) How far did it drift since the last write?
  int64_t edge;
  time_t rt;
  if (rtcEdge(edge, rt)) {
    const float errMs = ((int64_t)rt * 1000000 - edge) / 1000.0f;
    const uint32_t lastWrite = prefs.getUInt("rtcwr", 0);
    const time_t now = time(nullptr);
    xSemaphoreTake(lock, portMAX_DELAY);
    st.rtcMeasured = true;
    st.rtcErrorMs = errMs;
    if (lastWrite && now - lastWrite >= 3600 && fabsf(errMs) < 5000)
      st.rtcPpm = errMs / 1000.0f / (now - lastWrite) * 1e6f;
    xSemaphoreGive(lock);
    log_i("RTC was %+.1f ms off%s", errMs, lastWrite ? "" : " (first measurement)");
  }

  // 2) Stop, load second X, release STOP so that the first tick lands on X+1.
  int64_t now = nowUs();
  if (now % 1000000 > 300000) waitUntil((now / 1000000 + 1) * 1000000, idle);
  now = nowUs();
  const time_t x = now / 1000000;
  if (!rtcStop(true) || !rtcWriteTime(x)) {
    rtcStop(false);
    return;
  }
  waitUntil((int64_t)x * 1000000 + 1000000 - rtcReleaseUs, nullptr);
  rtcStop(false);
  prefs.putUInt("rtcwr", (uint32_t)x);
  lastRtcWriteMono = monoS();

  // 3) Check where the first tick really came, and learn from it.
  time_t rt2;
  if (rtcEdge(edge, rt2) && rt2 == x + 1) {
    const int32_t errUs = (int32_t)(edge - (int64_t)(x + 1) * 1000000);
    xSemaphoreTake(lock, portMAX_DELAY);
    st.rtcAlignUs = errUs;
    xSemaphoreGive(lock);
    if (abs(errUs) < 200000) {
      // ticked late -> release earlier next time
      rtcReleaseUs = constrain(rtcReleaseUs + errUs, 300000, 700000);
      prefs.putInt("rtcrel", rtcReleaseUs);
    }
    log_i("RTC written, first tick %+.2f ms from the true second (release lead now %.3f ms)", errUs / 1000.0,
          rtcReleaseUs / 1000.0);
  }
}

}  // namespace

void configure(const char* tz, const char* ntp1, const char* ntp2) {
  strlcpy(tzBuf, tz, sizeof(tzBuf));
  setenv("TZ", tzBuf, 1);
  tzset();
  xSemaphoreTake(lock, portMAX_DELAY);
  strlcpy(servers[0], ntp1, sizeof(servers[0]));
  strlcpy(servers[1], ntp2, sizeof(servers[1]));
  xSemaphoreGive(lock);
  log_i("time zone %s, NTP %s / %s", tzBuf, ntp1, ntp2);
}

void begin(const char* tz, const char* ntp1, const char* ntp2) {
  lock = xSemaphoreCreateMutex();
  prefs.begin("oss_time", false);
  ppm = prefs.getFloat("ppm", 0);
  rtcReleaseUs = prefs.getInt("rtcrel", kRtcReleaseDefaultUs);
  st.ppm = ppm;
  configure(tz, ntp1, ntp2);

  Wire.begin(board::kI2cSda, board::kI2cScl, board::kI2cFreq);
  uint8_t probe;
  st.rtcOk = rtcReadReg(0x02, &probe, 1);
  if (!st.rtcOk) {
    log_w("PCF8563 not found");
  } else {
    // Take the time on the RTC's second tick (instead of somewhere inside it).
    int64_t edge;
    time_t t;
    if (rtcEdge(edge, t) && t >= kMinPlausible) {
      const int64_t corr = t * (int64_t)1000000 + (nowUs() - edge);
      timeval tv = {(time_t)(corr / 1000000), (suseconds_t)(corr % 1000000)};
      settimeofday(&tv, nullptr);
      log_i("time from RTC: %ld (UTC), learned clock correction %+.2f ppm", (long)t, ppm);
    } else {
      log_w("RTC time not usable (lost power or not running)");
    }
  }
  xTaskCreatePinnedToCore(ntpTask, "ntp", 4096, nullptr, 5, nullptr, 0);
}

void loop(void (*idle)()) {
  if (!rtcDue) return;
  rtcDue = false;
  if (st.rtcOk && valid()) rtcMaintain(idle);
}

bool valid() { return time(nullptr) >= kMinPlausible; }
bool ntpSynced() { return everSynced; }

Status status() {
  xSemaphoreTake(lock, portMAX_DELAY);
  Status s = st;
  xSemaphoreGive(lock);
  return s;
}

}  // namespace timekeeping
