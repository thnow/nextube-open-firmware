#include "displays.h"

#include <LittleFS.h>
#include <TJpg_Decoder.h>
#include <qrcode.h>

#include "board.h"

Displays displays;

// Integer upscaling for small images: every decoded pixel becomes a
// jpgScale x jpgScale block, placed relative to (jpgX0, jpgY0).
static uint8_t jpgScale = 1;
static int16_t jpgX0 = 0, jpgY0 = 0;

static bool jpgOutput(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (jpgScale == 1) {
    displays.tft().pushImage(x, y, w, h, bitmap);
    return true;
  }
  static uint16_t line[TFT_WIDTH];
  const uint8_t s = jpgScale;
  for (uint16_t row = 0; row < h; row++) {
    uint16_t n = 0;
    for (uint16_t col = 0; col < w && n + s <= TFT_WIDTH; col++)
      for (uint8_t k = 0; k < s; k++) line[n++] = bitmap[row * w + col];
    const int16_t dx = jpgX0 + (x - jpgX0) * s, dy = jpgY0 + (y + row - jpgY0) * s;
    for (uint8_t k = 0; k < s; k++) displays.tft().pushImage(dx, dy + k, n, 1, line);
  }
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

bool Displays::drawJpgCentered(uint8_t index, const char* path, uint8_t scale) {
  if (index >= board::kNumDisplays || !LittleFS.exists(path)) return false;
  uint16_t w = 0, h = 0;
  if (TJpgDec.getFsJpgSize(&w, &h, path, LittleFS) != JDR_OK) return false;
  while (scale > 1 && (w * scale > TFT_WIDTH || h * scale > TFT_HEIGHT)) scale--;
  select(index);
  tft_.fillScreen(TFT_BLACK);
  jpgScale = scale;
  jpgX0 = (TFT_WIDTH - w * scale) / 2;
  jpgY0 = (TFT_HEIGHT - h * scale) / 2;
  const JRESULT r = TJpgDec.drawFsJpg(jpgX0, jpgY0, path, LittleFS);
  jpgScale = 1;
  select(-1);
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

void Displays::drawLines(uint8_t index, const char* l1, const char* l2, const char* l3,
                         uint16_t fg) {
  if (index >= board::kNumDisplays) return;
  const char* lines[3] = {l1, l2, l3};
  uint8_t n = 0;
  while (n < 3 && lines[n]) n++;
  select(index);
  tft_.fillScreen(TFT_BLACK);
  tft_.setTextColor(fg, TFT_BLACK);
  tft_.setTextDatum(MC_DATUM);
  const int slot = TFT_HEIGHT / (n ? n : 1);
  for (uint8_t i = 0; i < n; i++) {
    const uint8_t font = tft_.textWidth(lines[i], 4) <= TFT_WIDTH - 4 ? 4 : 2;
    tft_.drawString(lines[i], TFT_WIDTH / 2, slot * i + slot / 2, font);
  }
  select(-1);
}

// esp_qrcode_generate() hands the result to a callback; draw it from there.
static Displays* qrDisplays = nullptr;

static void qrDraw(esp_qrcode_handle_t qr) {
  TFT_eSPI& t = qrDisplays->tft();
  const int size = esp_qrcode_get_size(qr);
  const int scale = max(1, (TFT_WIDTH - 8) / size);  // keep a quiet zone
  const int x0 = (TFT_WIDTH - size * scale) / 2;
  const int y0 = (TFT_HEIGHT - size * scale) / 2;
  t.fillScreen(TFT_WHITE);
  for (int y = 0; y < size; y++)
    for (int x = 0; x < size; x++)
      if (esp_qrcode_get_module(qr, x, y)) t.fillRect(x0 + x * scale, y0 + y * scale, scale, scale, TFT_BLACK);
}

bool Displays::drawQr(uint8_t index, const char* text) {
  if (index >= board::kNumDisplays) return false;
  qrDisplays = this;
  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = qrDraw;
  cfg.max_qrcode_version = 6;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  select(index);
  const bool ok = esp_qrcode_generate(&cfg, text) == ESP_OK;
  select(-1);
  return ok;
}

void Displays::drawColon(uint8_t index, bool on, uint16_t color) {
  if (index >= board::kNumDisplays) return;
  select(index);
  tft_.fillScreen(TFT_BLACK);
  if (on) {
    tft_.fillCircle(TFT_WIDTH / 2, TFT_HEIGHT / 2 - 22, 7, color);
    tft_.fillCircle(TFT_WIDTH / 2, TFT_HEIGHT / 2 + 22, 7, color);
  }
  select(-1);
}

void Displays::push(uint8_t index, TFT_eSprite& sprite) {
  if (index >= board::kNumDisplays) return;
  select(index);
  sprite.pushSprite(0, 0);
  select(-1);
}

bool Displays::decodeJpg(const char* path, JpgSink sink) {
  if (!LittleFS.exists(path)) return false;
  TJpgDec.setCallback(sink);
  const JRESULT r = TJpgDec.drawFsJpg(0, 0, path, LittleFS);
  TJpgDec.setCallback(jpgOutput);
  return r == JDR_OK;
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
