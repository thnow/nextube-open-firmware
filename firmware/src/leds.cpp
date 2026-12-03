#include "leds.h"

#include <Adafruit_NeoPixel.h>

#include "board.h"
#include "settings.h"
#include "touch.h"

namespace leds {
namespace {

constexpr uint32_t kFrameMs = 30;
constexpr uint32_t kBreathPeriodMs = 4000;
constexpr uint32_t kRainbowCycleMs = 12000;

Adafruit_NeoPixel strip(board::kNumLeds, board::kLedPin, NEO_GRB + NEO_KHZ800);
bool suppressed = false;
uint32_t overrideUntil = 0;
bool overrideActive = false;
uint32_t vizUntil = 0;
uint32_t lastFrame = 0;
uint32_t lastRevision = UINT32_MAX;
bool lastSuppressed = true;
bool dark = false;  // strip currently cleared

// Perceived brightness is roughly quadratic; 0..100 -> 0..255 factor.
uint16_t scale() {
  const uint16_t b = settings.ledBrightness;
  return (b * b * 255 + 5000) / 10000;
}

uint8_t dim(uint8_t v, uint16_t factor) { return (v * factor + 127) / 255; }

void clear() {
  if (dark) return;
  strip.clear();
  strip.show();
  dark = true;
}

void drawTouchViz() {
  for (uint8_t pad = 0; pad < touch::kNumPads; pad++) {
    const float base = touch::baseline(pad), raw = touch::raw(pad);
    const float drop = base > 0 ? (base - raw) / base : 0;
    const uint8_t level = constrain(drop * 2 * 255, 0, 255);  // 50 % drop = full
    const uint32_t c = touch::down(pad) ? strip.Color(0, level, 0) : strip.Color(level, 0, 0);
    strip.setPixelColor(pad * 2, c);
    strip.setPixelColor(pad * 2 + 1, c);
  }
  strip.show();
  dark = false;
}

}  // namespace

void begin() {
  strip.begin();
  strip.clear();
  strip.show();
  dark = true;
}

void setSuppressed(bool off) { suppressed = off; }

void showOverride(const uint8_t colors[][3], uint32_t ms) {
  for (uint8_t i = 0; i < board::kNumLeds; i++)
    strip.setPixelColor(i, colors[i][0], colors[i][1], colors[i][2]);
  strip.show();
  dark = false;
  overrideActive = true;
  overrideUntil = millis() + ms;
}

void touchViz(uint32_t ms) { vizUntil = millis() + ms; }

void loop() {
  const uint32_t now = millis();
  if (now - lastFrame < kFrameMs) return;
  lastFrame = now;

  if (vizUntil) {
    if ((int32_t)(now - vizUntil) < 0) return drawTouchViz();
    vizUntil = 0;
    lastRevision = UINT32_MAX;  // redraw the normal effect
  }
  if (overrideActive) {
    if ((int32_t)(now - overrideUntil) < 0) return;
    overrideActive = false;
    lastRevision = UINT32_MAX;
  }

  const String& mode = settings.ledMode;
  if (suppressed || mode == "off" || settings.ledBrightness == 0) {
    clear();
    lastSuppressed = true;
    return;
  }
  const bool animated = mode == "breath" || mode == "rainbow";
  if (!animated && settings.revision == lastRevision && !lastSuppressed) return;  // static: draw on change only
  lastRevision = settings.revision;
  lastSuppressed = false;

  uint16_t f = scale();
  if (mode == "breath") {
    const float phase = (now % kBreathPeriodMs) / (float)kBreathPeriodMs;  // 0..1
    const float s = sinf(phase * PI);
    f = f * (0.08f + 0.92f * s * s);
  }
  for (uint8_t i = 0; i < board::kNumLeds; i++) {
    if (mode == "rainbow") {
      const uint16_t hue = (uint32_t)(now % kRainbowCycleMs) * 65536 / kRainbowCycleMs + i * 65536 / board::kNumLeds;
      const uint32_t c = strip.ColorHSV(hue, 255, f);
      strip.setPixelColor(i, c);
    } else {
      const uint8_t* c = settings.ledColors[i];
      strip.setPixelColor(i, dim(c[0], f), dim(c[1], f), dim(c[2], f));
    }
  }
  strip.show();
  dark = false;
}

}  // namespace leds
