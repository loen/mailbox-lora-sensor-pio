#include "config_json.h"

#include <ArduinoJson.h>

namespace mailbox {

namespace {

// Reads an optional string field. Returns false when it is present but is not a string.
bool readString(JsonVariantConst value, std::string &out, bool &present) {
  present = !value.isUnbound();
  if (!present) return true;
  if (!value.is<const char *>()) return false;
  out = value.as<std::string>();
  return true;
}

ConfigError patchWifi(JsonVariantConst json, WifiConfig &wifi) {
  if (!json.is<JsonObjectConst>()) return {"invalid_type", "wifi"};
  const WifiConfig old = wifi;
  bool hasSsid, hasPassword;
  if (!readString(json["ssid"], wifi.ssid, hasSsid)) return {"invalid_type", "wifi.ssid"};
  if (!readString(json["password"], wifi.password, hasPassword)) {
    return {"invalid_type", "wifi.password"};
  }
  if (wifi.ssid != old.ssid && !hasPassword && !old.password.empty()) {
    return {"required", "wifi.password"};
  }
  return validate(wifi);
}

ConfigError patchMqtt(JsonVariantConst json, MqttConfig &mqtt) {
  if (!json.is<JsonObjectConst>()) return {"invalid_type", "mqtt"};
  const MqttConfig old = mqtt;
  bool hasHost, hasUser, hasPassword;
  if (!readString(json["host"], mqtt.host, hasHost)) return {"invalid_type", "mqtt.host"};
  if (!readString(json["user"], mqtt.user, hasUser)) return {"invalid_type", "mqtt.user"};
  if (!readString(json["password"], mqtt.password, hasPassword)) {
    return {"invalid_type", "mqtt.password"};
  }
  JsonVariantConst port = json["port"];
  if (!port.isUnbound()) {
    if (!port.is<long>()) return {"invalid_type", "mqtt.port"};
    if (!port.is<uint16_t>()) return {"invalid_value", "mqtt.port"};
    mqtt.port = port.as<uint16_t>();
  }
  const bool moved = mqtt.host != old.host || mqtt.port != old.port || mqtt.user != old.user;
  if (moved && !hasPassword && !old.password.empty()) return {"required", "mqtt.password"};
  return validate(mqtt);
}

std::string serialize(const JsonDocument &doc) {
  std::string out;
  serializeJson(doc, out);
  return out;
}

}  // namespace

std::string configToStorage(const DeviceConfig &config) {
  JsonDocument doc;
  doc["version"] = kConfigVersion;
  doc["wifi"]["ssid"] = config.wifi.ssid;
  doc["wifi"]["password"] = config.wifi.password;
  doc["mqtt"]["host"] = config.mqtt.host;
  doc["mqtt"]["port"] = config.mqtt.port;
  doc["mqtt"]["user"] = config.mqtt.user;
  doc["mqtt"]["password"] = config.mqtt.password;
  doc["api_token"] = config.apiToken;
  return serialize(doc);
}

bool configFromStorage(const std::string &json, DeviceConfig &out) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  if (doc["version"] != kConfigVersion) return false;

  DeviceConfig c;
  c.wifi.ssid = doc["wifi"]["ssid"] | "";
  c.wifi.password = doc["wifi"]["password"] | "";
  c.mqtt.host = doc["mqtt"]["host"] | "";
  c.mqtt.port = doc["mqtt"]["port"] | (uint16_t) 0;
  c.mqtt.user = doc["mqtt"]["user"] | "";
  c.mqtt.password = doc["mqtt"]["password"] | "";
  c.apiToken = doc["api_token"] | "";
  if (validate(c.wifi) || validate(c.mqtt)) return false;
  out = c;
  return true;
}

std::string configToPublicJson(const DeviceConfig &config) {
  JsonDocument doc;
  doc["version"] = kConfigVersion;
  doc["wifi"]["ssid"] = config.wifi.ssid;
  doc["wifi"]["password_set"] = !config.wifi.password.empty();
  doc["mqtt"]["host"] = config.mqtt.host;
  doc["mqtt"]["port"] = config.mqtt.port;
  doc["mqtt"]["user"] = config.mqtt.user;
  doc["mqtt"]["password_set"] = !config.mqtt.password.empty();
  return serialize(doc);
}

ConfigError applyConfigPatch(const std::string &json, bool allowWifi, DeviceConfig &config) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc.is<JsonObjectConst>()) return {"invalid_json", ""};
  if (doc["version"] != kConfigVersion) return {"unsupported_version", "version"};

  DeviceConfig updated = config;
  JsonVariantConst wifi = doc["wifi"];
  JsonVariantConst mqtt = doc["mqtt"];
  if (!wifi.isUnbound()) {
    if (!allowWifi) return {"not_allowed", "wifi"};
    if (ConfigError e = patchWifi(wifi, updated.wifi)) return e;
  }
  if (!mqtt.isUnbound()) {
    if (ConfigError e = patchMqtt(mqtt, updated.mqtt)) return e;
  }
  config = updated;
  return {};
}

std::string errorToJson(const ConfigError &error) {
  JsonDocument doc;
  doc["error"]["code"] = error.code;
  doc["error"]["field"] = error.field;
  return serialize(doc);
}

}  // namespace mailbox
