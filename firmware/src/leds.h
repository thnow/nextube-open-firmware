#pragma once
#include <Arduino.h>

// Six WS2812 RGB LEDs under the panels (GRB, left to right).
// Effects (settings.ledMode): off, static, breath, rainbow.
namespace leds {

void begin();
void loop();

// Force the LEDs dark (night mode, displays off), independent of the mode.
void setSuppressed(bool off);

// Show these colours for `ms` milliseconds, ignoring the configured effect
// (API tests). colors: 6 x {r, g, b}.
void showOverride(const uint8_t colors[][3], uint32_t ms);

// Diagnostic: LEDs show how far each touch pad reading dropped below its
// baseline (pad 0 -> LEDs 1-2, pad 1 -> LEDs 3-4, pad 2 -> LEDs 5-6).
void touchViz(uint32_t ms);

}  // namespace leds
