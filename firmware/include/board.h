#pragma once
// Rotrics Nextube hardware map, recovered from stock firmware 1.2.1.
// See README.md ("Hardware") for how each value was derived.

#include <stdint.h>

namespace board {

// Six ST7735 80x160 IPS panels on one SPI bus (SCLK 12, MOSI 13, DC 14,
// RST 27 - configured via TFT_eSPI build flags). Each panel has its own
// chip select, in the order the stock firmware initialises them.
constexpr uint8_t kNumDisplays = 6;
constexpr uint8_t kDisplayCs[kNumDisplays] = {33, 26, 21, 0, 5, 18};

// Display backlight: LEDC PWM, active LOW (duty 0 = full brightness).
constexpr uint8_t kBacklightPin = 19;
constexpr uint8_t kBacklightChannel = 12;
constexpr uint32_t kBacklightFreq = 25000;
constexpr uint8_t kBacklightBits = 8;

// I2C bus: PCF8563 RTC + SHT30 temperature/humidity sensor.
constexpr uint8_t kI2cSda = 23;
constexpr uint8_t kI2cScl = 22;
constexpr uint32_t kI2cFreq = 100000;

// 6x WS2812 RGB LEDs under the panels.
constexpr uint8_t kLedPin = 32;
constexpr uint8_t kNumLeds = 6;

// Speaker on the internal DAC (DAC1).
constexpr uint8_t kSpeakerPin = 25;

// Capacitive touch buttons (T0, T2, T3).
constexpr uint8_t kTouchPins[3] = {4, 2, 15};

}  // namespace board
