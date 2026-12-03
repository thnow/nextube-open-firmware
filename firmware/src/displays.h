#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>

// Six panels share one TFT_eSPI instance; we route drawing to a panel by
// pulling its chip select low.
class Displays {
 public:
  void begin();
  void setBrightness(uint8_t percent);  // 0..100

  // Draw a JPEG file from LittleFS onto one panel. Returns false on error.
  bool drawJpg(uint8_t index, const char* path);

  // Simple text fallback (e.g. status messages, missing theme files).
  void drawText(uint8_t index, const char* text, uint16_t fg = TFT_WHITE, uint16_t bg = TFT_BLACK);
  void fill(uint8_t index, uint16_t color);
  void fillAll(uint16_t color);

  TFT_eSPI& tft() { return tft_; }

 private:
  void select(int index);  // -1 = none, 0..5 = one panel, kAll = all
  static constexpr int kAll = 255;
  TFT_eSPI tft_;
};

extern Displays displays;
