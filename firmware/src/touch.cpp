#include "touch.h"

#include "board.h"

namespace touch {
namespace {

constexpr uint32_t kSampleMs = 20;
constexpr float kPressDrop = 0.30f;    // touched: reading < baseline * (1 - kPressDrop); measured 45-80 %
// A resting finger gives a weaker, noisier signal than a tap, so releasing
// needs a clearly recovered reading for a while (otherwise a hold breaks up
// into clicks).
constexpr float kReleaseDrop = 0.12f;  // released: reading > baseline * (1 - kReleaseDrop)
constexpr uint8_t kPressSamples = 2;   // consecutive samples to register a press (40 ms)
constexpr uint8_t kReleaseSamples = 5; // ... and a release (100 ms)
constexpr uint32_t kLongMs = 800;
constexpr uint32_t kRepeatMs = 350;
constexpr uint32_t kVeryLongMs = 8000;

struct Pad {
  uint8_t pin;
  float base = 0;
  uint16_t last = 0;
  bool isDown = false;
  uint8_t streak = 0;
  uint32_t downSince = 0;
  uint32_t nextRepeat = 0;
  bool longFired = false;
  bool veryLongFired = false;
  float minDrop = 1, maxDrop = 0;  // while pressed, for the log
};

Pad pads[kNumPads];
Press queue[8];
uint8_t qHead = 0, qLen = 0;
uint32_t lastSample = 0;

void push(uint8_t pad, Event e) {
  if (qLen == sizeof(queue) / sizeof(queue[0])) return;  // drop when full
  queue[(qHead + qLen) % 8] = {pad, e};
  qLen++;
  log_d("touch %u %s", pad, eventName(e));
}

}  // namespace

void begin() {
  for (uint8_t i = 0; i < kNumPads; i++) {
    pads[i].pin = board::kTouchPins[i];
    uint32_t sum = 0;
    for (int n = 0; n < 8; n++) sum += touchRead(pads[i].pin);
    pads[i].base = sum / 8.0f;
    pads[i].last = (uint16_t)pads[i].base;
  }
  log_i("touch baselines %.0f %.0f %.0f", pads[0].base, pads[1].base, pads[2].base);
}

void loop() {
  const uint32_t now = millis();
  if (now - lastSample < kSampleMs) return;
  lastSample = now;

  for (uint8_t i = 0; i < kNumPads; i++) {
    Pad& p = pads[i];
    const uint16_t v = touchRead(p.pin);
    p.last = v;
    if (v == 0) continue;  // read error

    const bool wantDown = p.isDown ? v < p.base * (1 - kReleaseDrop) : v < p.base * (1 - kPressDrop);
    const float drop = (p.base - v) / p.base;
    if (p.isDown) {
      p.minDrop = min(p.minDrop, drop);
      p.maxDrop = max(p.maxDrop, drop);
    }
    if (wantDown != p.isDown) {
      if (++p.streak >= (wantDown ? kPressSamples : kReleaseSamples)) {
        p.streak = 0;
        p.isDown = wantDown;
        if (p.isDown) {
          p.downSince = now;
          p.longFired = p.veryLongFired = false;
          p.minDrop = 1;
          p.maxDrop = 0;
        } else {
          log_i("pad %u released after %u ms, drop %.0f..%.0f %%", i, (unsigned)(now - p.downSince),
                p.minDrop * 100, p.maxDrop * 100);
          if (!p.longFired) push(i, Event::Click);
        }
      }
    } else {
      p.streak = 0;
    }

    if (p.isDown) {
      const uint32_t held = now - p.downSince;
      if (!p.longFired && held >= kLongMs) {
        p.longFired = true;
        p.nextRepeat = now + kRepeatMs;
        push(i, Event::Long);
      } else if (p.longFired && (int32_t)(now - p.nextRepeat) >= 0) {
        p.nextRepeat = now + kRepeatMs;
        push(i, Event::Repeat);
      }
      if (!p.veryLongFired && held >= kVeryLongMs) {
        p.veryLongFired = true;
        push(i, Event::VeryLong);
      }
    } else {
      // Follow slow drift only while not touched.
      p.base += (v - p.base) / 64.0f;
    }
  }
}

bool next(Press& out) {
  if (!qLen) return false;
  out = queue[qHead];
  qHead = (qHead + 1) % 8;
  qLen--;
  return true;
}

uint16_t raw(uint8_t pad) { return pad < kNumPads ? pads[pad].last : 0; }
uint16_t baseline(uint8_t pad) { return pad < kNumPads ? (uint16_t)pads[pad].base : 0; }
bool down(uint8_t pad) { return pad < kNumPads && pads[pad].isDown; }

const char* eventName(Event e) {
  switch (e) {
    case Event::Click: return "click";
    case Event::Long: return "long";
    case Event::Repeat: return "repeat";
    case Event::VeryLong: return "verylong";
  }
  return "?";
}

}  // namespace touch
