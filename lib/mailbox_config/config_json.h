// JSON forms of the configuration: the document kept in flash, and the messages exchanged
// with the mobile app (the same over BLE and over the REST API – see docs/provisioning.md).
#pragma once

#include <string>

#include "device_config.h"

namespace mailbox {

constexpr int kConfigVersion = 1;

// Everything including the secrets – only for the device's own flash.
std::string configToStorage(const DeviceConfig &config);
bool configFromStorage(const std::string &json, DeviceConfig &out);

// What the app may read: passwords are only reported as set / not set.
std::string configToPublicJson(const DeviceConfig &config);

// Applies a partial update to `config`: fields that are absent keep their value. Sending the
// stored password to a new place takes knowing it, so changing the SSID, or the MQTT host,
// port or user, requires the matching password in the same update (unless none is stored).
// On an error `config` is left untouched.
ConfigError applyConfigPatch(const std::string &json, bool allowWifi, DeviceConfig &config);

std::string errorToJson(const ConfigError &error);

}  // namespace mailbox
