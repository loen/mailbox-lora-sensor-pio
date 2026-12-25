#include "network.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include "battery.h"
#include "config_store.h"
#include "mqtt_link.h"
#include "rest_api.h"
#include "updater.h"
#include "wifi_change.h"

using namespace mailbox;

#define WIFI_RESTART_MS   60000   // restart the Wi-Fi connection if auto-reconnect has not
                                  // brought it back within this time
#define WIFI_CHANGE_DELAY_MS 500  // lets the REST response out before the network changes
#define MQTT_RETRY_MS     5000    // pause between MQTT connection attempts

// ---------- MQTT topics (must match configuration.yaml) ----------
#define MQTT_CLIENT_ID "mailbox_lora"
#define T_AVAIL  "custom/mailbox/availability"   // online / offline (LWT)
#define T_MAIL   "custom/mailbox/mail"           // ON / OFF
#define T_COUNT  "custom/mailbox/count"
#define T_RSSI   "custom/mailbox/rssi"
#define T_SNR    "custom/mailbox/snr"
#define T_CMD    "custom/mailbox/cmd"            // RESET from Home Assistant
#define T_BATT   "custom/mailbox/battery"          // sender battery, 0–100 %
#define T_BATT_V "custom/mailbox/battery_voltage"  // sender battery, volts

namespace network {

namespace {

// Shared with loop() on core 1; everything else belongs to the network task.
volatile bool statePending   = false;
volatile bool resetRequested = false;
volatile bool netWifiOk      = false;
volatile bool netMqttOk      = false;
volatile bool netMqttTried   = false;
volatile int netMqttState    = MQTT_DISCONNECTED;

MailboxReceiver *receiver = nullptr;
DeviceConfig config;
WifiChange wifiChange;
bool mqttSettingsChanged = false;

WiFiClient espClient;
PubSubClient mqtt(espClient);

// ================= REST API =================
class Backend : public RestBackend {
 public:
  const DeviceConfig &config() override { return network::config; }

  bool wifiChangeInProgress() override { return wifiChange.inProgress(); }

  std::string statusJson() override {
    const MailState s = receiver->state();
    JsonDocument doc;
    doc["mail"] = s.mail;
    doc["count"] = s.count;
    if (s.hasPacket) {
      doc["lora"]["rssi"] = s.rssi;
      doc["lora"]["snr"] = s.snr;
    }
    if (s.batteryMv > 0) {
      doc["battery"]["mv"] = s.batteryMv;
      doc["battery"]["percent"] = batteryPercent(s.batteryMv);
    }
    doc["wifi"]["rssi"] = WiFi.RSSI();
    doc["wifi"]["change"] = wifiChange.status();
    doc["mqtt"]["connected"] = mqtt.connected();
    doc["mqtt"]["code"] = (int) netMqttState;
    std::string out;
    serializeJson(doc, out);
    return out;
  }

  bool apply(const DeviceConfig &updated) override {
    // MQTT is saved right away; Wi-Fi only after the new network has worked
    DeviceConfig toSave = updated;
    toSave.wifi = network::config.wifi;
    if (!config_store::save(toSave)) return false;
    network::config = toSave;
    mqttSettingsChanged = true;
    if (updated.wifi.ssid != toSave.wifi.ssid || updated.wifi.password != toSave.wifi.password) {
      wifiChange.start(updated.wifi, millis());
      wifiSwitchPending = true;
    }
    return true;
  }

  std::string installedVersion() override { return updater::installedVersion(); }

  UpdateStatus updateStatus() override { return updater::status(); }

  bool startUpdate(const std::string &target) override { return updater::start(target); }

  bool wifiSwitchPending = false;
};

Backend backend;

// ================= Wi-Fi =================
void connectWifi(const WifiConfig &wifi) {
  WiFi.disconnect(false, false, 1000);          // waits, so the old connection is not mistaken
  WiFi.begin(wifi.ssid.c_str(), wifi.password.empty() ? NULL : wifi.password.c_str());
}

void pollWifiChange() {
  if (backend.wifiSwitchPending) {
    backend.wifiSwitchPending = false;
    Serial.println("Wi-Fi: trying the new network");
    vTaskDelay(pdMS_TO_TICKS(WIFI_CHANGE_DELAY_MS));
    mqtt.disconnect();
    connectWifi(wifiChange.candidate());
    wifiChange.start(wifiChange.candidate(), millis());   // the time limit counts from here
  }
  const bool connected =
      WiFi.STA.hasIP() && WiFi.SSID() == wifiChange.candidate().ssid.c_str();
  switch (wifiChange.poll(connected, millis())) {
    case WifiChange::Step::Commit:
      config.wifi = wifiChange.candidate();
      Serial.println(config_store::save(config) ? "Wi-Fi: new network saved"
                                                : "!! Wi-Fi: saving failed");
      break;
    case WifiChange::Step::Revert:
      Serial.println("Wi-Fi: the new network does not work, going back");
      connectWifi(config.wifi);
      break;
    case WifiChange::Step::None:
      break;
  }
}

void pollWifi() {
  static unsigned long downSince = millis();

  bool ok = (WiFi.status() == WL_CONNECTED);
  if (ok != netWifiOk) {
    Serial.println(ok ? "Wi-Fi: connected" : "Wi-Fi: connection lost");
    netWifiOk = ok;
  }

  // Auto-reconnect does not always bring the connection back (e.g. after a long access
  // point outage), so start it again from scratch when it has been down for too long.
  if (ok || wifiChange.inProgress()) {
    downSince = millis();
  } else if (millis() - downSince >= WIFI_RESTART_MS) {
    Serial.println("Wi-Fi: still down, restarting the connection");
    connectWifi(config.wifi);
    downSince = millis();
  }
}

// ================= MQTT =================
// Returns false if any of the messages could not be sent.
bool publishState() {
  MailState s = receiver->state();
  bool ok = mqtt.publish(T_MAIL, s.mail ? "ON" : "OFF", true);
  ok &= mqtt.publish(T_COUNT, String(s.count).c_str(), true);
  if (s.hasPacket) {
    ok &= mqtt.publish(T_RSSI, String(s.rssi).c_str(), true);
    ok &= mqtt.publish(T_SNR, String(s.snr, 1).c_str(), true);
  }
  if (s.batteryMv > 0) {
    ok &= mqtt.publish(T_BATT, String(batteryPercent(s.batteryMv)).c_str(), true);
    ok &= mqtt.publish(T_BATT_V, String(s.batteryMv / 1000.0, 2).c_str(), true);
  }
  return ok;
}

void mqttCallback(char *topic, byte *payload, unsigned int len) {
  String msg;
  for (unsigned int i = 0; i < len; i++) msg += (char) payload[i];
  if (String(topic) == T_CMD && msg == "RESET") {
    Serial.println("MQTT: RESET from Home Assistant");
    resetRequested = true;                        // handled by the LoRa loop
  }
}

void pollMqtt() {
  static unsigned long lastTry = 0;

  if (mqttSettingsChanged) {
    mqttSettingsChanged = false;
    if (mqtt.connected()) mqtt.publish(T_AVAIL, "offline", true);   // a clean exit sends no LWT
    mqtt.disconnect();
    lastTry = millis() - MQTT_RETRY_MS;           // try the new settings at once
  }

  bool attempted = false;
  if (netWifiOk && !mqtt.connected() && millis() - lastTry >= MQTT_RETRY_MS) {
    lastTry = millis();
    attempted = true;
    Serial.print("MQTT: connecting... ");
    // may block for a few seconds – fine here, LoRa runs on the other core
    const MqttWill will = {T_AVAIL, "offline"};
    netMqttState = mqttConnect(mqtt, config.mqtt, MQTT_CLIENT_ID, &will);
    if (netMqttState == MQTT_CONNECTED) {
      Serial.println("OK");
      mqtt.publish(T_AVAIL, "online", true);
      mqtt.subscribe(T_CMD);
      statePending = true;                        // publish current state after connecting
    } else {
      Serial.printf("failed, rc=%d\n", (int) netMqttState);
    }
  }

  const bool wasOk = netMqttOk;
  netMqttOk = mqtt.connected();
  if (netMqttOk || wasOk) netMqttState = mqtt.state();
  if (attempted) netMqttTried = true;             // after the result, so the display sees both
  if (!netMqttOk) return;

  mqtt.loop();
  if (statePending) {
    // cleared before publishing, so a change made meanwhile on core 1 is not lost
    statePending = false;
    if (!publishState()) {
      Serial.println("MQTT: publish failed, will retry");
      statePending = true;                        // sent again once the connection is back
    }
  }
}

// ================= Task =================
void startServices() {
  const std::string suffix = config_store::deviceSuffix();
  if (MDNS.begin(("mailbox-" + suffix).c_str())) {   // the app finds the receiver by this
    MDNS.addService("mailbox", "tcp", rest_api::kPort);
    MDNS.addServiceTxt("mailbox", "tcp", "api", "v1");
    MDNS.addServiceTxt("mailbox", "tcp", "id", suffix.c_str());
  }
  rest_api::begin(backend);
}

void netTask(void *) {
  WiFi.setAutoReconnect(true);
  connectWifi(config.wifi);
  mqtt.setCallback(mqttCallback);

  bool servicesStarted = false;
  for (;;) {
    pollWifiChange();
    pollWifi();
    if (netWifiOk && !servicesStarted) {
      servicesStarted = true;
      startServices();
    }
    if (servicesStarted) rest_api::poll();
    pollMqtt();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

}  // namespace

void begin(MailboxReceiver &r, const DeviceConfig &c) {
  receiver = &r;
  config = c;
  xTaskCreatePinnedToCore(netTask, "net", 8192, NULL, 1, NULL, 0);
}

void requestPublish() { statePending = true; }

bool takeResetRequest() {
  if (!resetRequested) return false;
  resetRequested = false;
  return true;
}

bool wifiOk() { return netWifiOk; }
bool mqttOk() { return netMqttOk; }
bool mqttTried() { return netMqttTried; }
int mqttState() { return netMqttState; }

}  // namespace network
