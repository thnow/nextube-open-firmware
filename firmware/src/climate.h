#pragma once
#include <Arduino.h>

// SHT30 temperature/humidity sensor on the shared I2C bus (address 0x44 or
// 0x45). The sensor sits inside the case next to the ESP32 and the panels,
// so it reads warm; settings.tempOffset corrects the temperature and the
// relative humidity is recomputed for the corrected temperature (same
// absolute humidity). settings.humOffset is added on top, for sensors that
// read too high or low compared with a reference hygrometer.
namespace climate {

void begin();  // after Wire.begin()
void loop();

bool present();
bool valid();             // a reading within the last minute
float temperature();      // corrected, degrees C
float humidity();         // corrected, % RH
float rawTemperature();   // as measured
float rawHumidity();

}  // namespace climate
