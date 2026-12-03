// Hardware diagnostic mode (build env "diag"):
// cycles the backlight between constant LOW / HIGH (no PWM) and fills all
// panels with solid colours, logging every phase on the serial port.
#ifdef NEXTUBE_DIAG

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "board.h"

static TFT_eSPI tft;

static void selectAll(bool on) {
  for (uint8_t i = 0; i < board::kNumDisplays; i++) digitalWrite(board::kDisplayCs[i], on ? LOW : HIGH);
}

static void selectOne(uint8_t idx) {
  for (uint8_t i = 0; i < board::kNumDisplays; i++) digitalWrite(board::kDisplayCs[i], i == idx ? LOW : HIGH);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n=== NEXTUBE DIAG ===");
  for (uint8_t i = 0; i < board::kNumDisplays; i++) pinMode(board::kDisplayCs[i], OUTPUT);
  pinMode(board::kBacklightPin, OUTPUT);

  selectAll(true);
  delay(10);
  tft.init();
  tft.setRotation(0);
  delay(10);
  tft.fillScreen(TFT_WHITE);
  selectAll(false);
  pinMode(board::kBacklightPin, OUTPUT);  // after SPI init, see TFT_MISO note
  Serial.println("init done, all panels filled WHITE");
}

void loop() {
  static const struct { uint16_t color; const char* name; } colors[] = {
      {TFT_WHITE, "WHITE"}, {TFT_RED, "RED"}, {TFT_GREEN, "GREEN"}, {TFT_BLUE, "BLUE"}};
  static uint8_t phase = 0;

  const bool level = phase & 1;
  digitalWrite(board::kBacklightPin, level ? HIGH : LOW);
  const auto& c = colors[(phase / 2) % 4];
  selectAll(true);
  tft.fillScreen(c.color);
  selectAll(false);
  // Number each panel so we can also verify the physical order.
  for (uint8_t i = 0; i < board::kNumDisplays; i++) {
    selectOne(i);
    tft.setTextColor(TFT_BLACK, c.color);
    tft.setTextDatum(MC_DATUM);
    tft.drawNumber(i + 1, TFT_WIDTH / 2, TFT_HEIGHT / 2, 4);
  }
  selectAll(false);
  Serial.printf("phase %u: backlight pin %u = %s, colour %s\n", phase, board::kBacklightPin,
                level ? "HIGH" : "LOW", c.name);
  phase++;
  delay(4000);
}

#endif
