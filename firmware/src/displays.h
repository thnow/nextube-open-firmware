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
  // Draw a (small) JPEG centred on a black panel, optionally enlarged by an
  // integer factor (reduced automatically until it fits).
  bool drawJpgCentered(uint8_t index, const char* path, uint8_t scale = 1);

  // Up to three centred lines; each uses the largest font that fits.
  void drawLines(uint8_t index, const char* l1, const char* l2 = nullptr, const char* l3 = nullptr,
                 uint16_t fg = TFT_WHITE);
  // QR code (black on white), as large as fits the panel width.
  bool drawQr(uint8_t index, const char* text);
  // Fallback colon (two dots) for themes without AMPM/colon.jpg.
  void drawColon(uint8_t index, bool on, uint16_t color = TFT_LIGHTGREY);
  // Copy a full-panel sprite onto one panel.
  void push(uint8_t index, TFT_eSprite& sprite);
  // Decode a JPEG into a callback instead of a panel (e.g. to read colours).
  using JpgSink = bool (*)(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap);
  bool decodeJpg(const char* path, JpgSink sink);
  void fill(uint8_t index, uint16_t color);
  void fillAll(uint16_t color);

  TFT_eSPI& tft() { return tft_; }

 private:
  void select(int index);  // -1 = none, 0..5 = one panel, kAll = all
  static constexpr int kAll = 255;
  TFT_eSPI tft_;
};

extern Displays displays;
