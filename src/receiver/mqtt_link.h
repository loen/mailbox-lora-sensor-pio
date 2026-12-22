// Connecting to the MQTT broker with the user's settings.
#pragma once

#include <PubSubClient.h>

#include "device_config.h"

struct MqttWill {
  const char *topic;
  const char *message;
};

// Blocks for up to a few seconds. Looks the host up on every call, so a broker that got a new
// address is found again; "*.local" names go through mDNS (call MDNS.begin() first).
// Returns the PubSubClient state code, MQTT_CONNECTED (0) on success.
int mqttConnect(PubSubClient &client, const mailbox::MqttConfig &config, const char *clientId,
                const MqttWill *will = nullptr);
