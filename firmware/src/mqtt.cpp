#include "mqtt.h"

#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include "climate.h"
#include "funpanel.h"
#include "power.h"
#include "settings.h"
#include "version.h"

namespace mqtt {
namespace {

constexpr uint32_t kStateEveryMs = 60 * 1000;
constexpr uint32_t kMinPublishGapMs = 500;
constexpr uint32_t kBackoffMinMs = 5 * 1000;
constexpr uint32_t kBackoffMaxMs = 2 * 60 * 1000;
constexpr const char* kDiscoveryPrefix = "homeassistant";
constexpr const char* kEffects[] = {"static", "breath", "rainbow"};

WiFiClient net;
PubSubClient client(net);
String devId, base, error;
String configKey;
uint32_t nextAttempt = 0, backoff = kBackoffMinMs;
uint32_t lastPublish = 0;
uint32_t publishedRevision = UINT32_MAX;
bool publishedOff = false, publishedNight = false;
bool forceState = false;
bool discoveryPending = false;
String lastOnMode = "static";

String currentKey() {
  return String(settings.mqttEnabled) + "|" + settings.mqttHost + "|" + settings.mqttPort + "|" +
         settings.mqttUser + "|" + settings.mqttPass + "|" + settings.mqttBase + "|" + settings.mqttDiscovery;
}

bool publishJson(const String& topic, JsonDocument& doc, bool retain) {
  String out;
  serializeJson(doc, out);
  const bool ok = client.publish(topic.c_str(), (const uint8_t*)out.c_str(), out.length(), retain);
  if (!ok) log_w("MQTT publish to %s failed (%u bytes)", topic.c_str(), out.length());
  return ok;
}

// ------------------------------------------------------------ discovery --

void announce(const char* component, const char* object, JsonDocument& doc) {
  doc["unique_id"] = devId + "_" + object;
  doc["has_entity_name"] = true;
  doc["availability_topic"] = base + "/status";
  JsonObject dev = doc["device"].to<JsonObject>();
  dev["identifiers"].add(devId);
  dev["name"] = "Nextube";
  dev["manufacturer"] = "Rotrics";
  dev["model"] = "Nextube (open firmware)";
  dev["sw_version"] = FW_VERSION;
  dev["configuration_url"] = "http://" + WiFi.localIP().toString() + "/";
  publishJson(String(kDiscoveryPrefix) + "/" + component + "/" + devId + "/" + object + "/config", doc, true);
}

void sensor(const char* object, const char* name, const char* field, const char* deviceClass,
            const char* unit, bool diagnostic = false) {
  JsonDocument d;
  d["name"] = name;
  d["state_topic"] = base + "/state";
  d["value_template"] = String("{{ value_json.") + field + " }}";
  d["device_class"] = deviceClass;
  d["unit_of_measurement"] = unit;
  d["state_class"] = "measurement";
  if (diagnostic) d["entity_category"] = "diagnostic";
  announce("sensor", object, d);
}

void switchEntity(const char* object, const char* name, const char* field, const char* icon) {
  JsonDocument d;
  d["name"] = name;
  d["state_topic"] = base + "/state";
  d["value_template"] = String("{{ value_json.") + field + " }}";
  d["command_topic"] = base + "/" + object + "/set";
  d["icon"] = icon;
  announce("switch", object, d);
}

void publishDiscovery() {
  if (!settings.mqttDiscovery) return;
  if (climate::present()) {
    sensor("temperature", "Temperature", "temperature", "temperature", "°C");
    sensor("humidity", "Humidity", "humidity", "humidity", "%");
  }
  sensor("rssi", "Wi-Fi signal", "rssi", "signal_strength", "dBm", true);
  {
    JsonDocument d;
    d["name"] = "LEDs";
    d["schema"] = "json";
    d["state_topic"] = base + "/leds/state";
    d["command_topic"] = base + "/leds/set";
    d["brightness"] = true;
    d["brightness_scale"] = 100;
    d["supported_color_modes"].add("rgb");
    d["effect"] = true;
    for (const char* e : kEffects) d["effect_list"].add(e);
    d["icon"] = "mdi:led-strip-variant";
    announce("light", "leds", d);
  }
  {
    JsonDocument d;
    d["name"] = "Display brightness";
    d["state_topic"] = base + "/state";
    d["value_template"] = "{{ value_json.brightness }}";
    d["command_topic"] = base + "/brightness/set";
    d["min"] = 1;
    d["max"] = 100;
    d["step"] = 1;
    d["mode"] = "slider";
    d["unit_of_measurement"] = "%";
    d["icon"] = "mdi:brightness-6";
    announce("number", "brightness", d);
  }
  {
    JsonDocument d;
    d["name"] = "Theme";
    d["state_topic"] = base + "/state";
    d["value_template"] = "{{ value_json.theme }}";
    d["command_topic"] = base + "/theme/set";
    for (const String& t : settings.themes()) d["options"].add(t);
    d["icon"] = "mdi:palette";
    announce("select", "theme", d);
  }
  {
    JsonDocument d;
    d["name"] = "Message";
    d["command_topic"] = base + "/message/set";
    d["max"] = 64;
    d["icon"] = "mdi:message-text";
    announce("text", "message", d);
  }
  switchEntity("displays", "Displays", "displays", "mdi:monitor");
  switchEntity("night", "Night mode", "night_mode", "mdi:weather-night");
  {
    JsonDocument d;
    d["name"] = "Restart";
    d["command_topic"] = base + "/restart/set";
    d["device_class"] = "restart";
    d["entity_category"] = "config";
    announce("button", "restart", d);
  }
  log_i("MQTT discovery published");
}

// ---------------------------------------------------------------- state --

void publishState() {
  JsonDocument d;
  if (climate::valid()) {
    d["temperature"] = serialized(String(climate::temperature(), 1));
    d["humidity"] = serialized(String(climate::humidity(), 1));
  }
  d["brightness"] = settings.brightness;
  d["theme"] = settings.theme;
  d["displays"] = power::displaysOff() ? "OFF" : "ON";
  d["night_mode"] = settings.nightEnabled ? "ON" : "OFF";
  d["night_active"] = power::nightActive();
  d["rssi"] = WiFi.RSSI();
  d["uptime"] = millis() / 1000;
  publishJson(base + "/state", d, false);

  JsonDocument l;
  const bool on = settings.ledMode != "off";
  l["state"] = on ? "ON" : "OFF";
  l["brightness"] = settings.ledBrightness;
  l["color_mode"] = "rgb";
  l["color"]["r"] = settings.ledColors[0][0];
  l["color"]["g"] = settings.ledColors[0][1];
  l["color"]["b"] = settings.ledColors[0][2];
  if (on) l["effect"] = settings.ledMode;
  publishJson(base + "/leds/state", l, false);

  lastPublish = millis();
  publishedRevision = settings.revision;
  publishedOff = power::displaysOff();
  publishedNight = power::nightActive();
}

// ------------------------------------------------------------- commands --

void changed() {
  settings.changed();
  settings.saveSoon();
  forceState = true;
}

void onLeds(const char* payload) {
  JsonDocument in;
  if (deserializeJson(in, payload)) return;
  const char* state = in["state"] | "";
  if (strcmp(state, "OFF") == 0) {
    if (settings.ledMode != "off") lastOnMode = settings.ledMode;
    settings.ledMode = "off";
  } else {
    const char* effect = in["effect"] | "";
    if (*effect && Settings::validLedMode(effect) && strcmp(effect, "off") != 0) {
      settings.ledMode = effect;
    } else if (settings.ledMode == "off") {
      settings.ledMode = lastOnMode;
    }
    if (in["brightness"].is<int>()) settings.ledBrightness = constrain(in["brightness"].as<int>(), 1, 100);
    if (in["color"].is<JsonObject>()) {
      // HA has one colour per light: apply it to all six LEDs.
      for (auto& c : settings.ledColors) {
        c[0] = in["color"]["r"] | 0;
        c[1] = in["color"]["g"] | 0;
        c[2] = in["color"]["b"] | 0;
      }
      if (settings.ledMode == "rainbow") settings.ledMode = "static";
    }
  }
  changed();
}

void onMessage(char* topicC, byte* payloadB, unsigned int len) {
  String topic(topicC);
  String payload;
  payload.reserve(len);
  for (unsigned int i = 0; i < len; i++) payload += (char)payloadB[i];

  if (topic == String(kDiscoveryPrefix) + "/status") {
    if (payload == "online") {  // HA restarted: announce again
      publishDiscovery();
      forceState = true;
    }
    return;
  }
  if (!topic.startsWith(base + "/") || !topic.endsWith("/set")) return;
  const String what = topic.substring(base.length() + 1, topic.length() - 4);
  log_i("MQTT command %s = %s", what.c_str(), payload.c_str());

  if (what == "leds") {
    onLeds(payload.c_str());
  } else if (what == "brightness") {
    const int v = payload.toInt();
    if (v >= 1 && v <= 100) {
      settings.brightness = v;
      changed();
    }
  } else if (what == "theme") {
    if (settings.themeExists(payload)) {
      settings.theme = payload;
      changed();
    }
  } else if (what == "displays") {
    power::setDisplaysOff(payload == "OFF");
    forceState = true;
  } else if (what == "night") {
    settings.nightEnabled = payload == "ON";
    changed();
  } else if (what == "message") {
    // Plain text, or {"text": "...", "minutes": 10}. Empty clears.
    String text = payload;
    uint16_t minutes = 10;
    if (payload.startsWith("{")) {
      JsonDocument in;
      if (deserializeJson(in, payload)) return;
      text = in["text"] | "";
      minutes = constrain(in["minutes"] | 10, 1, 1440);
    }
    if (text.length() > 128) text = text.substring(0, 128);
    funpanel::showMessage(text, minutes);
  } else if (what == "restart") {
    client.publish((base + "/status").c_str(), "offline", true);
    client.disconnect();
    delay(200);
    ESP.restart();
  }
}

// ------------------------------------------------------------ connection --

void connect() {
  client.setServer(settings.mqttHost.c_str(), settings.mqttPort);
  const String will = base + "/status";
  const bool auth = settings.mqttUser.length() > 0;
  log_i("MQTT connecting to %s:%u", settings.mqttHost.c_str(), settings.mqttPort);
  const bool ok = client.connect(devId.c_str(), auth ? settings.mqttUser.c_str() : nullptr,
                                 auth ? settings.mqttPass.c_str() : nullptr, will.c_str(), 0, true, "offline");
  if (!ok) {
    // PubSubClient states: -4 timeout, -2 connect failed, 4 bad credentials, 5 unauthorized
    const int st = client.state();
    error = st == 4 || st == 5 ? "login rejected" : st == -2 ? "broker not reachable" : "error " + String(st);
    log_w("MQTT %s, retry in %u s", error.c_str(), (unsigned)(backoff / 1000));
    nextAttempt = millis() + backoff;
    backoff = min(backoff * 2, kBackoffMaxMs);
    return;
  }
  error = "";
  backoff = kBackoffMinMs;
  client.publish(will.c_str(), "online", true);
  client.subscribe((base + "/+/set").c_str());
  client.subscribe((String(kDiscoveryPrefix) + "/status").c_str());
  log_i("MQTT connected, base topic %s", base.c_str());
  publishDiscovery();
  publishState();
}

}  // namespace

void begin() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char id[20];
  snprintf(id, sizeof(id), "nextube_%02x%02x%02x", mac[3], mac[4], mac[5]);
  devId = id;
  client.setBufferSize(1600);  // discovery configs are ~600 bytes
  client.setKeepAlive(30);
  client.setSocketTimeout(3);  // CONNACK wait (blocks the loop while connecting)
  net.setTimeout(2);           // TCP connect timeout, seconds
  client.setCallback(onMessage);
}

void loop() {
  const String key = currentKey();
  if (key != configKey) {  // settings changed: reconnect with the new ones
    configKey = key;
    if (client.connected()) {
      client.publish((base + "/status").c_str(), "offline", true);
      client.disconnect();
    }
    base = settings.mqttBase + "/" + devId;
    error = "";
    nextAttempt = 0;
    backoff = kBackoffMinMs;
  }
  if (!settings.mqttEnabled || settings.mqttHost.isEmpty() || WiFi.status() != WL_CONNECTED) return;

  if (!client.connected()) {
    if ((int32_t)(millis() - nextAttempt) >= 0) connect();
    return;
  }
  client.loop();
  if (discoveryPending) {
    discoveryPending = false;
    publishDiscovery();
  }

  const uint32_t now = millis();
  const bool dirty = forceState || settings.revision != publishedRevision ||
                     power::displaysOff() != publishedOff || power::nightActive() != publishedNight;
  if ((dirty && now - lastPublish >= kMinPublishGapMs) || now - lastPublish >= kStateEveryMs) {
    forceState = false;
    publishState();
  }
}

void requestDiscovery() { discoveryPending = true; }
bool connected() { return client.connected(); }
const String& lastError() { return error; }
const String& baseTopic() { return base; }

}  // namespace mqtt
