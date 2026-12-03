#include "climate.h"

#include <Wire.h>
#include <math.h>

#include "settings.h"

namespace climate {
namespace {

constexpr uint32_t kIntervalMs = 5000;
constexpr uint32_t kConversionMs = 20;  // high repeatability: max 15 ms
constexpr uint32_t kMaxAgeMs = 60000;

uint8_t addr = 0;
bool waiting = false;
uint32_t lastStart = 0;
uint32_t lastOk = 0;
bool haveReading = false;
float tRaw = NAN, hRaw = NAN;

uint8_t crc8(const uint8_t* d, size_t n) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
  }
  return crc;
}

bool probe(uint8_t a) {
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}

bool command(uint16_t cmd) {
  Wire.beginTransmission(addr);
  Wire.write(cmd >> 8);
  Wire.write(cmd & 0xFF);
  return Wire.endTransmission() == 0;
}

// Saturation vapour pressure (Magnus formula), hPa.
float es(float t) { return 6.112f * expf(17.62f * t / (243.12f + t)); }

}  // namespace

void begin() {
  for (uint8_t a : {0x44, 0x45}) {
    if (probe(a)) {
      addr = a;
      break;
    }
  }
  if (!addr) {
    log_w("SHT30 not found");
    return;
  }
  command(0x30A2);  // soft reset
  delay(2);
  log_i("SHT30 at 0x%02x", addr);
}

void loop() {
  if (!addr) return;
  const uint32_t now = millis();
  if (!waiting) {
    if (haveReading && now - lastStart < kIntervalMs) return;
    lastStart = now;
    waiting = command(0x2400);  // single shot, high repeatability, no clock stretching
    return;
  }
  if (now - lastStart < kConversionMs) return;
  waiting = false;
  uint8_t d[6];
  if (Wire.requestFrom(addr, (uint8_t)6) != 6) return;
  for (uint8_t& b : d) b = Wire.read();
  if (crc8(d, 2) != d[2] || crc8(d + 3, 2) != d[5]) {
    log_w("SHT30 CRC error");
    return;
  }
  tRaw = -45.0f + 175.0f * ((d[0] << 8) | d[1]) / 65535.0f;
  hRaw = 100.0f * ((d[3] << 8) | d[4]) / 65535.0f;
  if (!haveReading) log_i("SHT30 first reading: %.2f C, %.1f %%", tRaw, hRaw);
  haveReading = true;
  lastOk = now;
}

bool present() { return addr != 0; }
bool valid() { return haveReading && millis() - lastOk < kMaxAgeMs; }
float rawTemperature() { return tRaw; }
float rawHumidity() { return hRaw; }
float temperature() { return tRaw + settings.tempOffset; }

float humidity() {
  const float t = temperature();
  const float rh = hRaw * es(tRaw) / es(t) + settings.humOffset;
  return constrain(rh, 0.0f, 100.0f);
}

}  // namespace climate
