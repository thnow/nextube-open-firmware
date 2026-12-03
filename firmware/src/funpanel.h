#pragma once
#include <Arduino.h>
#include <time.h>

// The sixth panel of the "hhmm" clock layout: a small animation with a short,
// friendly message that changes every few minutes and fits the time of day
// (coffee in the morning, a moon at night, confetti on New Year's Day, ...).
// Own messages, special days and messages pushed over MQTT/HTTP mix in.
namespace funpanel {

// Draws the panel. Call often: animations render at ~12 fps. `dark` = the
// panels are at brightness 0 (nothing is drawn then).
void loop(uint8_t panel, const struct tm& lt, bool dark);

// Forces a full redraw (another screen used the panel).
void invalidate();

// Shows `text` instead of the rotation for `minutes`. Empty text clears it.
void showMessage(const String& text, uint16_t minutes);
bool hasMessage();

// What the panel shows right now (for the web UI).
const String& currentText();

}  // namespace funpanel
