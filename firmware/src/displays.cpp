#include "displays.h"

#include <LittleFS.h>
#include <TJpg_Decoder.h>

#include "board.h"

Displays displays;

static bool jpgOutput(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  displays.tft().pushImage(x, y, w, h, bitmap);
  return true;
}

void Displays::select(int index) {
  for (uint8_t i = 0; i < board::kNumDisplays; i++) {
    const bool active = (index == kAll) || (index == i);
    digitalWrite(board::kDisplayCs[i], active ? LOW : HIGH);
  }
}

void Displays::begin() {
  for (uint8_t i = 0; i < board::kNumDisplays; i++) {
    pinMode(board::kDisplayCs[i], OUTPUT);
  }
  // Backlight off while the panels initialise (active low -> HIGH = off).
  pinMode(board::kBacklightPin, OUTPUT);
  digitalWrite(board::kBacklightPin, HIGH);

  // Initialise all panels at once, like the stock firmware does.
  select(kAll);
  delay(10);
  tft_.init();
  tft_.setRotation(0);
  tft_.fillScreen(TFT_BLACK);
  select(-1);

  // Attach the backlight PWM only after SPI is up, so nothing in the SPI
  // setup can reconfigure the pin afterwards.
  ledcSetup(board::kBacklightChannel, board::kBacklightFreq, board::kBacklightBits);
  ledcAttachPin(board::kBacklightPin, board::kBacklightChannel);
  setBrightness(0);

  TJpgDec.setJpgScale(1);
  TJpgDec.setSwapBytes(true);
  TJpgDec.setCallback(jpgOutput);
}

void Displays::setBrightness(uint8_t percent) {
  if (percent > 100) percent = 100;
  // Stock firmware: duty = 255 - brightness * 2.55 (backlight is active low).
  const uint32_t duty = 255 - (uint32_t)(percent * 255 / 100);
  ledcWrite(board::kBacklightChannel, duty);
}

bool Displays::drawJpg(uint8_t index, const char* path) {
  if (index >= board::kNumDisplays) return false;
  if (!LittleFS.exists(path)) {
    log_w("missing %s", path);
    return false;
  }
  select(index);
  const JRESULT r = TJpgDec.drawFsJpg(0, 0, path, LittleFS);
  select(-1);
  if (r != JDR_OK) log_w("jpg %s -> %d", path, (int)r);
  return r == JDR_OK;
}

void Displays::drawText(uint8_t index, const char* text, uint16_t fg, uint16_t bg) {
  if (index >= board::kNumDisplays) return;
  select(index);
  tft_.fillScreen(bg);
  tft_.setTextColor(fg, bg);
  tft_.setTextDatum(MC_DATUM);
  tft_.drawString(text, TFT_WIDTH / 2, TFT_HEIGHT / 2, 4);
  select(-1);
}

void Displays::fill(uint8_t index, uint16_t color) {
  if (index >= board::kNumDisplays) return;
  select(index);
  tft_.fillScreen(color);
  select(-1);
}

void Displays::fillAll(uint16_t color) {
  select(kAll);
  tft_.fillScreen(color);
  select(-1);
}
