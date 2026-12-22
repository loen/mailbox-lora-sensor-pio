#include "link_status.h"

namespace mailbox {

std::string formatLinkStatus(const LinkStatus &s) {
  if (!s.wifiOk) return !s.mqttTried && s.sinceStartMs < kStartingMs ? "WiFi..." : "W:-- M:--";
  if (s.mqttOk) return "W:OK M:OK";
  if (!s.mqttTried) return "MQTT...";
  return "W:OK M:" + std::to_string(s.mqttCode);
}

}  // namespace mailbox
