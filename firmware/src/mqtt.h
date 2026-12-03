#pragma once
#include <Arduino.h>

// MQTT client with Home Assistant discovery.
//
// Topics (base = <settings.mqttBase>/<device id>, e.g. nextube/nextube_a1b2c3):
//   <base>/status          online/offline (retained, last will)
//   <base>/state           JSON: temperature, humidity, brightness, theme,
//                          displays, night_mode, night_active, rssi, uptime
//   <base>/leds/state      JSON light state (HA JSON schema)
//   <base>/<what>/set      commands: leds (JSON), brightness (1-100), message (text),
//                          theme (name), displays (ON/OFF), night (ON/OFF),
//                          restart (any payload)
// Discovery: homeassistant/<component>/<device id>/<object>/config (retained).
// Home Assistant's birth message (homeassistant/status = online) triggers a
// re-announcement.
namespace mqtt {

void begin();
void loop();  // connects with backoff, handles messages, publishes state

// Re-send the discovery configs (e.g. the theme list changed).
void requestDiscovery();

bool connected();
const String& lastError();
const String& baseTopic();

}  // namespace mqtt
