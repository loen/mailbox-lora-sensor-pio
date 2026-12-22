#include "mqtt_link.h"

#include <ESPmDNS.h>
#include <WiFi.h>

using namespace mailbox;

namespace {

bool resolve(const std::string &host, IPAddress &ip) {
  const std::string suffix = ".local";
  if (host.size() > suffix.size() &&
      host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0) {
    ip = MDNS.queryHost(host.substr(0, host.size() - suffix.size()).c_str(), 2000);
    return ip != IPAddress();
  }
  return WiFi.hostByName(host.c_str(), ip) == 1;
}

}  // namespace

int mqttConnect(PubSubClient &client, const MqttConfig &config, const char *clientId,
                const MqttWill *will) {
  IPAddress ip;
  if (!resolve(config.host, ip)) return MQTT_CONNECT_FAILED;
  client.setServer(ip, config.port);
  client.setSocketTimeout(2);
  const char *user = config.user.empty() ? nullptr : config.user.c_str();
  const char *password = config.password.empty() ? nullptr : config.password.c_str();
  if (will) {
    client.connect(clientId, user, password, will->topic, 0, true, will->message);
  } else {
    client.connect(clientId, user, password);
  }
  return client.state();
}
