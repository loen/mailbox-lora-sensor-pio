#include "setup_session.h"

#include <ArduinoJson.h>

#include "config_json.h"

namespace mailbox {

SetupSession::SetupSession(const DeviceConfig &current, const std::string &deviceName,
                           uint32_t nowMs)
    : config_(current), deviceName_(deviceName), cancellable_(current.isComplete()),
      lastActivityMs_(nowMs) {}

std::string SetupSession::handleConfig(const std::string &request, uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  // Wi-Fi credentials have their own channel, which also tests them
  if (ConfigError e = applyConfigPatch(request, false, config_)) return errorToJson(e);
  mqtt_ = Mqtt::Untested;
  return configToPublicJson(config_);
}

std::string SetupSession::handleStatus(uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  JsonDocument doc;
  doc["version"] = kConfigVersion;
  doc["wifi"]["status"] = wifiStatus();
  if (wifi_ == Wifi::Connected) doc["wifi"]["ip"] = ip_;
  doc["mqtt"]["status"] = mqttStatus();
  if (mqtt_ == Mqtt::Failed) doc["mqtt"]["code"] = mqttCode_;
  doc["api"]["name"] = deviceName_;
  doc["api"]["token"] = config_.apiToken;
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string SetupSession::handleFinish(uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  if (ConfigError e = finishError()) return errorToJson(e);
  finished_ = true;
  return "{\"ok\":true}";
}

ConfigError SetupSession::finishError() const {
  if (config_.wifi.ssid.empty()) return {"required", "wifi"};
  if (wifi_ != Wifi::Connected && wifi_ != Wifi::Untested) return {"not_connected", "wifi"};
  if (config_.mqtt.host.empty()) return {"required", "mqtt"};
  return {};                                    // a broker that is down does not block saving
}

void SetupSession::onWifiCredentials(const WifiConfig &wifi, uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  pendingWifi_ = wifi;
  wifi_ = Wifi::Connecting;
}

void SetupSession::onWifiConnected(const std::string &ip, uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  config_.wifi = pendingWifi_;
  ip_ = ip;
  wifi_ = Wifi::Connected;
  mqtt_ = Mqtt::Untested;                       // the broker may only be reachable from one network
}

void SetupSession::onWifiFailed(WifiFailure reason, uint32_t nowMs) {
  lastActivityMs_ = nowMs;
  wifi_ = reason == WifiFailure::WrongPassword ? Wifi::WrongPassword : Wifi::NotFound;
}

bool SetupSession::takeMqttTest(MqttConfig &out) {
  if (wifi_ != Wifi::Connected || mqtt_ != Mqtt::Untested || config_.mqtt.host.empty()) {
    return false;
  }
  mqtt_ = Mqtt::Testing;
  out = config_.mqtt;
  return true;
}

void SetupSession::onMqttResult(int state) {
  if (mqtt_ != Mqtt::Testing) return;           // the settings changed during the test
  mqtt_ = state == 0 ? Mqtt::Connected : Mqtt::Failed;
  mqttCode_ = state;
}

SetupSession::Outcome SetupSession::poll(uint32_t nowMs) const {
  if (finished_) return Outcome::Save;
  const uint32_t idleMs = nowMs - lastActivityMs_;
  if (wifi_ == Wifi::Connected && !finishError() && idleMs >= kSetupAutoSaveMs) {
    return Outcome::Save;
  }
  if (cancellable_ && idleMs >= kSetupIdleTimeoutMs) return Outcome::Cancel;
  return Outcome::Waiting;
}

const char *SetupSession::wifiStatus() const {
  switch (wifi_) {
    case Wifi::Connecting:    return "connecting";
    case Wifi::Connected:     return "connected";
    case Wifi::WrongPassword: return "wrong_password";
    case Wifi::NotFound:      return "not_found";
    case Wifi::Untested:
    default:                  return config_.wifi.ssid.empty() ? "not_configured" : "stored";
  }
}

const char *SetupSession::mqttStatus() const {
  switch (mqtt_) {
    case Mqtt::Testing:   return "testing";
    case Mqtt::Connected: return "connected";
    case Mqtt::Failed:    return "failed";
    case Mqtt::Untested:
    default:              return config_.mqtt.host.empty() ? "not_configured" : "not_tested";
  }
}

}  // namespace mailbox
