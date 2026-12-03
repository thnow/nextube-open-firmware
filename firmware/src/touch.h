#pragma once
#include <Arduino.h>

// Three capacitive touch pads (ESP32 touch sensor: the reading DROPS when
// touched). Each pad tracks its own baseline, so slow drift (temperature,
// humidity, USB vs. power supply) does not trigger presses.
namespace touch {

constexpr uint8_t kNumPads = 3;

enum class Event : uint8_t {
  Click,     // released before kLongMs
  Long,      // held kLongMs (fires once, while still held)
  Repeat,    // every kRepeatMs after Long while still held
  VeryLong,  // held kVeryLongMs (fires once)
};

struct Press {
  uint8_t pad;  // 0..2, left to right
  Event event;
};

void begin();
void loop();                // sample + detect; call often
bool next(Press& out);      // pop the next event, false if none

// Diagnostics
uint16_t raw(uint8_t pad);
uint16_t baseline(uint8_t pad);
bool down(uint8_t pad);

const char* eventName(Event e);

}  // namespace touch
