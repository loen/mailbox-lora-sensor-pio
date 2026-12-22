// Setup mode: collects the configuration sent by the app over BLE, tracks whether it works,
// and decides when to save it. Wi-Fi credentials arrive through Espressif's provisioning
// protocol; everything else through three JSON endpoints (see docs/provisioning.md).
// Not thread-safe – the firmware guards it with a mutex.
#pragma once

#include <stdint.h>
#include <string>

#include "device_config.h"

namespace mailbox {

constexpr uint32_t kSetupAutoSaveMs = 60000;        // app went away after everything was sent
constexpr uint32_t kSetupIdleTimeoutMs = 600000;    // nobody is using setup mode

class SetupSession {
 public:
  enum class Outcome {
    Waiting,
    Save,      // store config() and restart
    Cancel,    // restart with the old configuration
  };
  enum class WifiFailure { WrongPassword, NotFound };

  // `current` is the stored configuration (possibly empty) with a generated apiToken.
  SetupSession(const DeviceConfig &current, const std::string &deviceName, uint32_t nowMs);

  // Endpoints: take a request and return the response.
  std::string handleConfig(const std::string &request, uint32_t nowMs);
  std::string handleStatus(uint32_t nowMs);
  std::string handleFinish(uint32_t nowMs);

  void onWifiCredentials(const WifiConfig &wifi, uint32_t nowMs);
  void onWifiConnected(const std::string &ip, uint32_t nowMs);
  void onWifiFailed(WifiFailure reason, uint32_t nowMs);

  // Returns true when `out` should be tried against the broker; report it with onMqttResult().
  bool takeMqttTest(MqttConfig &out);
  void onMqttResult(int state);   // PubSubClient state code, 0 = connected

  Outcome poll(uint32_t nowMs) const;
  const DeviceConfig &config() const { return config_; }
  const char *wifiStatus() const;
  const char *mqttStatus() const;

 private:
  enum class Wifi { Untested, Connecting, Connected, WrongPassword, NotFound };
  enum class Mqtt { Untested, Testing, Connected, Failed };

  ConfigError finishError() const;

  DeviceConfig config_;          // what would be saved
  WifiConfig pendingWifi_;       // becomes part of config_ once it has worked
  const std::string deviceName_;
  const bool cancellable_;       // there is a working configuration to go back to
  uint32_t lastActivityMs_;
  Wifi wifi_ = Wifi::Untested;
  Mqtt mqtt_ = Mqtt::Untested;
  int mqttCode_ = 0;
  std::string ip_;
  bool finished_ = false;
};

}  // namespace mailbox
