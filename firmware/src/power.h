#pragma once
#include <Arduino.h>

// Display/LED brightness state: normal, night mode (time window), displays
// switched off by touch, and a temporary "awake" period after a touch.
namespace power {

constexpr uint32_t kWakeMs = 30 * 1000;

void loop();  // applies the effective brightness to panels and LEDs

bool nightActive();
uint8_t level();      // panel brightness applied right now (0 = dark)   // inside the night window (regardless of wake)
bool displaysOff();   // switched off by touch
void setDisplaysOff(bool off);

// Called on every touch. If the panels are dark or dimmed (and not already
// awake), wakes them for kWakeMs and returns true: the touch should then do
// nothing else. Otherwise extends the awake period and returns false.
bool wake();

}  // namespace power
