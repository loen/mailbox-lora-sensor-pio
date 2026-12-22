#include "setup_mode.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <WiFiProv.h>

#include <memory>
#include <mutex>

#include "config_store.h"
#include "mqtt_link.h"
#include "setup_session.h"

using namespace mailbox;

namespace setup_mode {

namespace {

// After a failed attempt the provisioning library refuses new credentials until it is reset.
// The delay lets the app, which polls every few seconds, read the reason first.
constexpr uint32_t kRetryDelayMs = 6000;
constexpr uint32_t kResetRetryMs = 1000;      // between attempts to reset it
constexpr uint32_t kResponseTimeMs = 2000;    // for the last response to reach the app

std::mutex sessionMutex;                      // BLE, event and setup tasks all use the session
std::unique_ptr<SetupSession> session;
std::string name;
std::string popCode;
volatile bool isFinished = false;
volatile bool wifiFailed = false;
volatile uint32_t wifiFailedMs = 0;           // the first failure since the last reset

// ================= Requests from the app (Bluetooth task) =================
esp_err_t respond(const std::string &response, uint8_t **out, ssize_t *outLen) {
  *out = (uint8_t *) malloc(response.size());  // freed by the provisioning library
  if (!*out) return ESP_ERR_NO_MEM;
  memcpy(*out, response.data(), response.size());
  *outLen = response.size();
  return ESP_OK;
}

esp_err_t onConfig(uint32_t, const uint8_t *in, ssize_t inLen, uint8_t **out, ssize_t *outLen,
                   void *) {
  const std::string request = in && inLen > 0 ? std::string((const char *) in, inLen) : "";
  std::lock_guard<std::mutex> lock(sessionMutex);
  return respond(session->handleConfig(request, millis()), out, outLen);
}

esp_err_t onStatus(uint32_t, const uint8_t *, ssize_t, uint8_t **out, ssize_t *outLen, void *) {
  std::lock_guard<std::mutex> lock(sessionMutex);
  return respond(session->handleStatus(millis()), out, outLen);
}

esp_err_t onFinish(uint32_t, const uint8_t *, ssize_t, uint8_t **out, ssize_t *outLen, void *) {
  std::lock_guard<std::mutex> lock(sessionMutex);
  return respond(session->handleFinish(millis()), out, outLen);
}

struct Endpoint {
  const char *name;
  protocomm_req_handler_t handler;
};
const Endpoint kEndpoints[] = {
  {"mailbox-config", onConfig},
  {"mailbox-status", onStatus},
  {"mailbox-finish", onFinish},
};

// ================= Wi-Fi progress (event task) =================
std::string fixedField(const uint8_t *data, size_t size) {   // not terminated when full
  return std::string((const char *) data, strnlen((const char *) data, size));
}

void onEvent(arduino_event_id_t event, arduino_event_info_t info) {
  std::lock_guard<std::mutex> lock(sessionMutex);
  switch (event) {
    case ARDUINO_EVENT_PROV_CRED_RECV: {
      const wifi_sta_config_t &c = info.prov_cred_recv;
      session->onWifiCredentials(
          {fixedField(c.ssid, sizeof(c.ssid)), fixedField(c.password, sizeof(c.password))},
          millis());
      Serial.println("Setup: Wi-Fi credentials received");
      break;
    }
    case ARDUINO_EVENT_PROV_CRED_SUCCESS:
      wifiFailed = false;                       // Arduino's second attempt can still succeed
      session->onWifiConnected(WiFi.localIP().toString().c_str(), millis());
      Serial.println("Setup: Wi-Fi connected");
      break;
    case ARDUINO_EVENT_PROV_CRED_FAIL:
      session->onWifiFailed(info.prov_fail_reason == NETWORK_PROV_WIFI_STA_AUTH_ERROR
                                ? SetupSession::WifiFailure::WrongPassword
                                : SetupSession::WifiFailure::NotFound,
                            millis());
      Serial.printf("Setup: Wi-Fi failed: %s\n", session->wifiStatus());
      if (!wifiFailed) wifiFailedMs = millis();
      wifiFailed = true;
      break;
    default:
      break;
  }
}

// ================= Setup task =================
void testMqtt(const MqttConfig &config) {
  static bool mdnsStarted = false;
  if (!mdnsStarted) mdnsStarted = MDNS.begin(("mailbox-" + config_store::deviceSuffix()).c_str());

  WiFiClient tcp;
  PubSubClient client(tcp);
  const int state = mqttConnect(client, config, "mailbox_lora_setup");
  client.disconnect();
  Serial.printf("Setup: MQTT test, rc=%d\n", state);
  std::lock_guard<std::mutex> lock(sessionMutex);
  session->onMqttResult(state);
}

// Makes the provisioning library accept new credentials and scan again after a failure.
void pollWifiReset() {
  static uint32_t lastTryMs = 0;
  if (!wifiFailed || millis() - wifiFailedMs < kRetryDelayMs) return;
  if (millis() - lastTryMs < kResetRetryMs) return;
  lastTryMs = millis();

  // Refused while the station is still connecting: Arduino repeats the very first attempt.
  // Do not call esp_wifi_disconnect() to speed it up: in the failed state the library answers
  // a disconnection by connecting again, with the same wrong password.
  const esp_err_t err = network_prov_mgr_reset_wifi_sm_state_on_failure();
  if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {   // done, or no longer failed
    wifiFailed = false;
    Serial.println("Setup: ready for new Wi-Fi credentials");
  } else {
    Serial.printf("Setup: Wi-Fi still busy (%s), will retry\n", esp_err_to_name(err));
  }
}

void setupTask(void *) {
  SetupSession::Outcome outcome;
  for (;;) {
    pollWifiReset();

    MqttConfig mqtt;
    bool test;
    {
      std::lock_guard<std::mutex> lock(sessionMutex);
      test = session->takeMqttTest(mqtt);
      outcome = session->poll(millis());
    }
    if (outcome != SetupSession::Outcome::Waiting) break;
    if (test) testMqtt(mqtt);                   // not under the lock: takes a few seconds
    vTaskDelay(pdMS_TO_TICKS(100));
  }

  {
    std::lock_guard<std::mutex> lock(sessionMutex);
    if (outcome == SetupSession::Outcome::Save) {
      Serial.println(config_store::save(session->config()) ? "Setup: saved"
                                                           : "!! Setup: saving failed");
    } else {
      Serial.println("Setup: timed out");
    }
  }
  vTaskDelay(pdMS_TO_TICKS(kResponseTimeMs));
  isFinished = true;
  vTaskDelete(NULL);
}

}  // namespace

void begin(const DeviceConfig &current) {
  const std::string suffix = config_store::deviceSuffix();
  name = "MAILBOX_" + suffix;
  for (char &c : name) c = (char) toupper(c);
  char text[7];
  snprintf(text, sizeof(text), "%06lu", (unsigned long) (esp_random() % 1000000));
  popCode = text;
  session.reset(new SetupSession(current, "mailbox-" + suffix, millis()));

  WiFi.onEvent(onEvent);
  // Otherwise the station keeps trying a wrong password, and while it is connecting the driver
  // refuses both new credentials and scans.
  WiFi.setAutoReconnect(false);
  // The last argument clears the library's own copy of the credentials; without that it would
  // consider the device provisioned and not start. Ours are in `current`.
  WiFiProv.initProvision(NETWORK_PROV_SCHEME_BLE, NETWORK_PROV_SCHEME_HANDLER_NONE, true);
  WiFiProv.disableAutoStop(1000);               // stay on after Wi-Fi connects, to test MQTT
  for (const Endpoint &e : kEndpoints) network_prov_mgr_endpoint_create(e.name);
  WiFiProv.beginProvision(NETWORK_PROV_SCHEME_BLE, NETWORK_PROV_SCHEME_HANDLER_NONE,
                          NETWORK_PROV_SECURITY_1, popCode.c_str(), name.c_str());
  for (const Endpoint &e : kEndpoints) {
    if (network_prov_mgr_endpoint_register(e.name, e.handler, nullptr) != ESP_OK) {
      Serial.printf("!! Setup: endpoint %s failed\n", e.name);
    }
  }
  xTaskCreatePinnedToCore(setupTask, "setup", 8192, NULL, 1, NULL, 0);
  Serial.printf("Setup mode: %s, the code is on the display\n", name.c_str());
}

const std::string &bleName() { return name; }
const std::string &code() { return popCode; }

std::string statusLine() {
  std::lock_guard<std::mutex> lock(sessionMutex);
  if (std::string(session->wifiStatus()) != "connected") {
    return std::string("WiFi: ") + session->wifiStatus();
  }
  return std::string("MQTT: ") + session->mqttStatus();
}

bool finished() { return isFinished; }

}  // namespace setup_mode
