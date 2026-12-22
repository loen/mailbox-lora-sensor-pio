// Setup mode: the mobile app configures the receiver over Bluetooth LE, using Espressif's
// Unified Provisioning. The protocol is described in docs/provisioning.md.
#pragma once

#include <string>

#include "device_config.h"

namespace setup_mode {

// `current` is the stored configuration, empty on the first start. Wi-Fi must be initialised.
void begin(const mailbox::DeviceConfig &current);

const std::string &bleName();    // what the app shows in its list, e.g. "MAILBOX_3F2A"
const std::string &code();       // the user types it in the app
std::string statusLine();        // progress for the display

bool finished();                 // saved, or nobody used it – time to restart

}  // namespace setup_mode
