// Normal operation on core 0: Wi-Fi, MQTT (Home Assistant) and the REST API for the app.
#pragma once

#include "device_config.h"
#include "mailbox_receiver.h"

namespace network {

// Starts the network task. Wi-Fi must be initialised; `receiver` has to outlive the task.
void begin(mailbox::MailboxReceiver &receiver, const mailbox::DeviceConfig &config);

void requestPublish();       // the state changed – send it to MQTT
bool takeResetRequest();     // true once after a RESET command from Home Assistant

bool wifiOk();
bool mqttOk();
bool mqttTried();            // the first connection attempt has finished
int mqttState();             // PubSubClient state code, shown when not connected

}  // namespace network
