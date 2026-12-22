#include <stdint.h>

#include <string>

#include <unity.h>

#include "setup_session.h"

using namespace mailbox;

void setUp() {}
void tearDown() {}

namespace {

using Outcome = SetupSession::Outcome;

const char kMqtt[] =
    "{\"version\":1,\"mqtt\":{\"host\":\"broker\",\"user\":\"u\",\"password\":\"p\"}}";

DeviceConfig fresh() {
  DeviceConfig c;
  c.apiToken = "token";
  return c;
}

DeviceConfig stored() {
  DeviceConfig c = fresh();
  c.wifi = {"old", "old-password"};
  c.mqtt.host = "old-broker";
  return c;
}

SetupSession connected(const DeviceConfig &c) {
  SetupSession s(c, "mailbox-3f2a", 0);
  s.onWifiCredentials({"home", "12345678"}, 0);
  s.onWifiConnected("192.168.1.50", 0);
  return s;
}

bool contains(const std::string &text, const char *part) {
  return text.find(part) != std::string::npos;
}

}  // namespace

void test_complete_setup() {
  SetupSession s(fresh(), "mailbox-3f2a", 0);
  TEST_ASSERT_EQUAL_STRING("not_configured", s.wifiStatus());
  TEST_ASSERT_EQUAL_STRING("not_configured", s.mqttStatus());

  TEST_ASSERT_FALSE(contains(s.handleConfig(kMqtt, 100), "error"));
  MqttConfig m;
  TEST_ASSERT_FALSE(s.takeMqttTest(m));                       // no network yet
  s.onWifiCredentials({"home", "12345678"}, 200);
  TEST_ASSERT_EQUAL_STRING("connecting", s.wifiStatus());
  s.onWifiConnected("192.168.1.50", 300);

  TEST_ASSERT_TRUE(s.takeMqttTest(m));
  TEST_ASSERT_EQUAL_STRING("broker", m.host.c_str());
  TEST_ASSERT_FALSE(s.takeMqttTest(m));                       // only once
  s.onMqttResult(0);
  TEST_ASSERT_EQUAL_STRING(
      "{\"version\":1,\"wifi\":{\"status\":\"connected\",\"ip\":\"192.168.1.50\"},"
      "\"mqtt\":{\"status\":\"connected\"},"
      "\"api\":{\"name\":\"mailbox-3f2a\",\"token\":\"token\"}}",
      s.handleStatus(400).c_str());

  TEST_ASSERT_TRUE(s.poll(500) == Outcome::Waiting);
  TEST_ASSERT_EQUAL_STRING("{\"ok\":true}", s.handleFinish(500).c_str());
  TEST_ASSERT_TRUE(s.poll(500) == Outcome::Save);
  TEST_ASSERT_EQUAL_STRING("home", s.config().wifi.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("token", s.config().apiToken.c_str());
}

void test_finish_needs_wifi_and_mqtt() {
  SetupSession s(fresh(), "n", 0);
  TEST_ASSERT_EQUAL_STRING("{\"error\":{\"code\":\"required\",\"field\":\"wifi\"}}",
                           s.handleFinish(0).c_str());
  SetupSession t = connected(fresh());
  TEST_ASSERT_EQUAL_STRING("{\"error\":{\"code\":\"required\",\"field\":\"mqtt\"}}",
                           t.handleFinish(0).c_str());
  TEST_ASSERT_TRUE(t.poll(0) == Outcome::Waiting);
}

void test_wrong_wifi_password_then_the_right_one() {
  SetupSession s(stored(), "n", 0);
  s.onWifiCredentials({"home", "wrong-one"}, 0);
  s.onWifiFailed(SetupSession::WifiFailure::WrongPassword, 0);
  TEST_ASSERT_EQUAL_STRING("wrong_password", s.wifiStatus());
  TEST_ASSERT_TRUE(contains(s.handleFinish(0), "not_connected"));
  TEST_ASSERT_EQUAL_STRING("old", s.config().wifi.ssid.c_str());   // not replaced
  s.onWifiCredentials({"home", "12345678"}, 0);
  s.onWifiConnected("ip", 0);
  TEST_ASSERT_EQUAL_STRING("12345678", s.config().wifi.password.c_str());
  TEST_ASSERT_TRUE(contains(s.handleFinish(0), "ok"));
}

void test_network_not_found() {
  SetupSession s(fresh(), "n", 0);
  s.onWifiCredentials({"home", "12345678"}, 0);
  s.onWifiFailed(SetupSession::WifiFailure::NotFound, 0);
  TEST_ASSERT_EQUAL_STRING("not_found", s.wifiStatus());
}

void test_broker_failure_is_reported_but_can_be_saved() {
  SetupSession s = connected(fresh());
  s.handleConfig(kMqtt, 0);
  MqttConfig m;
  TEST_ASSERT_TRUE(s.takeMqttTest(m));
  s.onMqttResult(5);
  TEST_ASSERT_TRUE(contains(s.handleStatus(0), "\"mqtt\":{\"status\":\"failed\",\"code\":5}"));
  TEST_ASSERT_TRUE(contains(s.handleFinish(0), "ok"));
}

void test_new_settings_are_tested_again() {
  SetupSession s = connected(fresh());
  s.handleConfig(kMqtt, 0);
  MqttConfig m;
  TEST_ASSERT_TRUE(s.takeMqttTest(m));
  s.handleConfig("{\"version\":1,\"mqtt\":{\"password\":\"q\"}}", 0);   // during the test
  s.onMqttResult(5);                                                    // of the old settings
  TEST_ASSERT_EQUAL_STRING("not_tested", s.mqttStatus());
  TEST_ASSERT_TRUE(s.takeMqttTest(m));
  TEST_ASSERT_EQUAL_STRING("q", m.password.c_str());
}

void test_rejected_settings_change_nothing() {
  SetupSession s = connected(fresh());
  s.handleConfig(kMqtt, 0);
  MqttConfig m;
  s.takeMqttTest(m);
  s.onMqttResult(0);
  TEST_ASSERT_TRUE(contains(s.handleConfig("{\"version\":1,\"mqtt\":{\"port\":0}}", 0), "error"));
  TEST_ASSERT_EQUAL_STRING("connected", s.mqttStatus());
  TEST_ASSERT_TRUE(contains(
      s.handleConfig("{\"version\":1,\"wifi\":{\"ssid\":\"x\"}}", 0), "not_allowed"));
}

void test_only_mqtt_can_be_changed_later() {
  SetupSession s(stored(), "n", 0);
  TEST_ASSERT_EQUAL_STRING("stored", s.wifiStatus());
  s.handleConfig(kMqtt, 0);
  TEST_ASSERT_TRUE(contains(s.handleFinish(0), "ok"));
  TEST_ASSERT_EQUAL_STRING("old", s.config().wifi.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("broker", s.config().mqtt.host.c_str());
}

void test_saved_automatically_when_the_app_goes_away() {
  SetupSession s = connected(fresh());
  TEST_ASSERT_TRUE(s.poll(kSetupAutoSaveMs) == Outcome::Waiting);       // MQTT is missing
  s.handleConfig(kMqtt, 1000);
  TEST_ASSERT_TRUE(s.poll(1000 + kSetupAutoSaveMs - 1) == Outcome::Waiting);
  TEST_ASSERT_TRUE(s.poll(1000 + kSetupAutoSaveMs) == Outcome::Save);
}

void test_idle_setup_returns_to_the_old_configuration() {
  SetupSession s(stored(), "n", 1000);
  TEST_ASSERT_TRUE(s.poll(1000 + kSetupIdleTimeoutMs - 1) == Outcome::Waiting);
  TEST_ASSERT_TRUE(s.poll(1000 + kSetupIdleTimeoutMs) == Outcome::Cancel);
  s.handleStatus(5000);                                                 // the app is active
  TEST_ASSERT_TRUE(s.poll(1000 + kSetupIdleTimeoutMs) == Outcome::Waiting);
}

void test_first_setup_never_times_out() {
  SetupSession s(fresh(), "n", 0);
  TEST_ASSERT_TRUE(s.poll(kSetupIdleTimeoutMs * 10) == Outcome::Waiting);
}

void test_timeouts_survive_clock_wraparound() {
  SetupSession s(stored(), "n", UINT32_MAX - 100);
  TEST_ASSERT_TRUE(s.poll(100) == Outcome::Waiting);
  TEST_ASSERT_TRUE(s.poll(kSetupIdleTimeoutMs) == Outcome::Cancel);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_complete_setup);
  RUN_TEST(test_finish_needs_wifi_and_mqtt);
  RUN_TEST(test_wrong_wifi_password_then_the_right_one);
  RUN_TEST(test_network_not_found);
  RUN_TEST(test_broker_failure_is_reported_but_can_be_saved);
  RUN_TEST(test_new_settings_are_tested_again);
  RUN_TEST(test_rejected_settings_change_nothing);
  RUN_TEST(test_only_mqtt_can_be_changed_later);
  RUN_TEST(test_saved_automatically_when_the_app_goes_away);
  RUN_TEST(test_idle_setup_returns_to_the_old_configuration);
  RUN_TEST(test_first_setup_never_times_out);
  RUN_TEST(test_timeouts_survive_clock_wraparound);
  return UNITY_END();
}
