#include "device_config.h"

namespace mailbox {

namespace {

constexpr size_t kMaxSsid = 32;           // limits of the Wi-Fi standard
constexpr size_t kMinWifiPassword = 8;
constexpr size_t kMaxWifiPassword = 63;
constexpr size_t kPskHexLength = 64;      // a raw key instead of a password
// The MQTT CONNECT packet has to fit in PubSubClient's 256-byte buffer.
constexpr size_t kMaxMqttHost = 100;
constexpr size_t kMaxMqttCredential = 64;

bool isAlnum(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isHex(const std::string &s) {
  for (char c : s) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
  }
  return true;
}

// The Arduino libraries take C strings and would silently cut the value at a NUL.
bool hasNul(const std::string &s) {
  return s.find('\0') != std::string::npos;
}

// Dot-separated labels of letters, digits and inner hyphens; also covers IPv4 addresses.
bool isHost(const std::string &s) {
  if (s.empty() || s.size() > kMaxMqttHost) return false;
  char prev = '.';
  for (char c : s) {
    if (c == '.') {
      if (prev == '.' || prev == '-') return false;
    } else if (c == '-') {
      if (prev == '.') return false;
    } else if (!isAlnum(c)) {
      return false;
    }
    prev = c;
  }
  return prev != '.' && prev != '-';
}

}  // namespace

ConfigError validate(const WifiConfig &wifi) {
  if (wifi.ssid.empty() || wifi.ssid.size() > kMaxSsid || hasNul(wifi.ssid)) {
    return {"invalid_value", "wifi.ssid"};
  }
  const size_t n = wifi.password.size();
  const bool ok = n == 0 || (n >= kMinWifiPassword && n <= kMaxWifiPassword) ||
                  (n == kPskHexLength && isHex(wifi.password));
  if (!ok || hasNul(wifi.password)) return {"invalid_value", "wifi.password"};
  return {};
}

ConfigError validate(const MqttConfig &mqtt) {
  if (!isHost(mqtt.host)) return {"invalid_value", "mqtt.host"};
  if (mqtt.port == 0) return {"invalid_value", "mqtt.port"};
  if (mqtt.user.size() > kMaxMqttCredential || hasNul(mqtt.user)) {
    return {"invalid_value", "mqtt.user"};
  }
  if (mqtt.password.size() > kMaxMqttCredential || hasNul(mqtt.password)) {
    return {"invalid_value", "mqtt.password"};
  }
  // MQTT 3.1.1 does not allow a password without a user name
  if (mqtt.user.empty() && !mqtt.password.empty()) return {"required", "mqtt.user"};
  return {};
}

bool tokenMatches(const std::string &expected, const std::string &given) {
  if (expected.empty() || expected.size() != given.size()) return false;
  unsigned char diff = 0;
  for (size_t i = 0; i < expected.size(); i++) {
    diff |= (unsigned char) (expected[i] ^ given[i]);
  }
  return diff == 0;
}

}  // namespace mailbox
