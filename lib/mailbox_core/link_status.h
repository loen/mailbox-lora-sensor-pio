#pragma once

#include <stdint.h>
#include <string>

namespace mailbox {

// After this long without Wi-Fi the display stops saying that it is still starting.
constexpr uint32_t kStartingMs = 15000;

struct LinkStatus {
  bool wifiOk = false;
  bool mqttOk = false;
  bool mqttTried = false;       // the first connection attempt has finished
  int mqttCode = 0;             // why MQTT is not connected
  uint32_t sinceStartMs = 0;
};

// Network status for the display. Right after start "WiFi..." and then "MQTT..." mean that the
// first connection is being made; later e.g. "W:OK M:OK", "W:OK M:-2" or "W:-- M:--".
std::string formatLinkStatus(const LinkStatus &s);

}  // namespace mailbox
