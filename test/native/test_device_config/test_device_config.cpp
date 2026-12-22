#include <stdint.h>

#include <string>

#include <unity.h>

#include "config_json.h"
#include "device_config.h"

using namespace mailbox;

void setUp() {}
void tearDown() {}

namespace {

DeviceConfig sample() {
  DeviceConfig c;
  c.wifi = {"home", "wifi-secret"};
  c.mqtt = {"192.168.1.10", 1883, "mailbox", "mqtt-secret"};
  c.apiToken = "0123456789abcdef";
  return c;
}

void assertError(const char *code, const char *field, const ConfigError &e) {
  TEST_ASSERT_TRUE((bool) e);
  TEST_ASSERT_EQUAL_STRING(code, e.code);
  TEST_ASSERT_EQUAL_STRING(field, e.field);
}

// Applies a patch that must be refused, and checks that it changed nothing.
void assertRefused(const char *code, const char *field, const std::string &json) {
  DeviceConfig c = sample();
  assertError(code, field, applyConfigPatch(json, true, c));
  TEST_ASSERT_EQUAL_STRING(configToStorage(sample()).c_str(), configToStorage(c).c_str());
}

bool hostOk(const std::string &host) {
  MqttConfig m;
  m.host = host;
  return !validate(m);
}

bool wifiOk(const std::string &ssid, const std::string &password) {
  return !validate(WifiConfig{ssid, password});
}

}  // namespace

// ---------- validation ----------
void test_wifi_limits() {
  TEST_ASSERT_TRUE(wifiOk("home", ""));                       // open network
  TEST_ASSERT_TRUE(wifiOk(std::string(32, 's'), "12345678"));
  TEST_ASSERT_TRUE(wifiOk("home", std::string(63, 'p')));
  TEST_ASSERT_TRUE(wifiOk("home", std::string(64, 'a')));     // raw key in hex
  TEST_ASSERT_FALSE(wifiOk("", "12345678"));
  TEST_ASSERT_FALSE(wifiOk(std::string(33, 's'), "12345678"));
  TEST_ASSERT_FALSE(wifiOk("home", "1234567"));
  TEST_ASSERT_FALSE(wifiOk("home", std::string(64, 'z')));
  TEST_ASSERT_FALSE(wifiOk("home", std::string(65, 'a')));
  TEST_ASSERT_FALSE(wifiOk(std::string("ho\0me", 5), ""));
}

void test_mqtt_host() {
  TEST_ASSERT_TRUE(hostOk("192.168.1.10"));
  TEST_ASSERT_TRUE(hostOk("homeassistant.local"));
  TEST_ASSERT_TRUE(hostOk("my-broker"));
  TEST_ASSERT_TRUE(hostOk(std::string(100, 'a')));
  for (const char *bad : {"", ".", "a..b", ".a", "a.", "-a", "a-", "a.-b", "a-.b", "a b",
                          "mqtt://host", "host:1883", "ho_st"}) {
    TEST_ASSERT_FALSE_MESSAGE(hostOk(bad), bad);
  }
  TEST_ASSERT_FALSE(hostOk(std::string(101, 'a')));
}

void test_mqtt_credentials() {
  MqttConfig m = sample().mqtt;
  TEST_ASSERT_FALSE((bool) validate(m));
  m.port = 0;
  assertError("invalid_value", "mqtt.port", validate(m));
  m = sample().mqtt;
  m.user = std::string(65, 'u');
  assertError("invalid_value", "mqtt.user", validate(m));
  m = sample().mqtt;
  m.password = std::string(65, 'p');
  assertError("invalid_value", "mqtt.password", validate(m));
  m = sample().mqtt;
  m.user = "";
  assertError("required", "mqtt.user", validate(m));
  m.password = "";                                            // anonymous
  TEST_ASSERT_FALSE((bool) validate(m));
}

void test_token_comparison() {
  TEST_ASSERT_TRUE(tokenMatches("abc", "abc"));
  TEST_ASSERT_FALSE(tokenMatches("abc", "abd"));
  TEST_ASSERT_FALSE(tokenMatches("abc", "ab"));
  TEST_ASSERT_FALSE(tokenMatches("abc", "abcd"));
  TEST_ASSERT_FALSE(tokenMatches("abc", ""));
  TEST_ASSERT_FALSE(tokenMatches("", ""));                    // no token = no access
}

// ---------- storage ----------
void test_storage_round_trip() {
  DeviceConfig c = sample();
  c.wifi.ssid = "caf\xC3\xA9 \"5\" \\ home";
  c.mqtt.port = 65535;
  DeviceConfig back;
  TEST_ASSERT_TRUE(configFromStorage(configToStorage(c), back));
  TEST_ASSERT_EQUAL_STRING(c.wifi.ssid.c_str(), back.wifi.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING(configToStorage(c).c_str(), configToStorage(back).c_str());
  TEST_ASSERT_TRUE(back.isComplete());
}

void test_unusable_storage_is_rejected() {
  DeviceConfig c = sample();
  TEST_ASSERT_FALSE(configFromStorage("", c));
  TEST_ASSERT_FALSE(configFromStorage("{\"version\":1", c));
  TEST_ASSERT_FALSE(configFromStorage("{\"version\":1}", c));
  TEST_ASSERT_FALSE(configFromStorage("{\"version\":2}", c));
  TEST_ASSERT_EQUAL_STRING("home", c.wifi.ssid.c_str());      // untouched
}

// ---------- app API ----------
void test_public_json_has_no_secrets() {
  const std::string json = configToPublicJson(sample());
  TEST_ASSERT_EQUAL_STRING(
      "{\"version\":1,\"wifi\":{\"ssid\":\"home\",\"password_set\":true},"
      "\"mqtt\":{\"host\":\"192.168.1.10\",\"port\":1883,\"user\":\"mailbox\","
      "\"password_set\":true}}",
      json.c_str());
}

void test_patch_changes_only_what_it_names() {
  DeviceConfig c = sample();
  TEST_ASSERT_FALSE((bool) applyConfigPatch(
      "{\"version\":1,\"mqtt\":{\"password\":\"new\"}}", true, c));
  TEST_ASSERT_EQUAL_STRING("new", c.mqtt.password.c_str());
  TEST_ASSERT_EQUAL_STRING("192.168.1.10", c.mqtt.host.c_str());
  TEST_ASSERT_EQUAL_STRING("mailbox", c.mqtt.user.c_str());
  TEST_ASSERT_EQUAL_STRING("wifi-secret", c.wifi.password.c_str());
}

void test_patch_of_everything() {
  DeviceConfig c;
  TEST_ASSERT_FALSE((bool) applyConfigPatch(
      "{\"version\":1,\"wifi\":{\"ssid\":\"n\",\"password\":\"12345678\"},"
      "\"mqtt\":{\"host\":\"h\",\"port\":8883,\"user\":\"u\",\"password\":\"p\"}}", true, c));
  TEST_ASSERT_EQUAL_STRING("n", c.wifi.ssid.c_str());
  TEST_ASSERT_EQUAL_UINT16(8883, c.mqtt.port);
  TEST_ASSERT_TRUE(c.isComplete());
}

void test_stored_password_is_not_sent_to_a_new_place() {
  assertRefused("required", "mqtt.password", "{\"version\":1,\"mqtt\":{\"host\":\"evil\"}}");
  assertRefused("required", "mqtt.password", "{\"version\":1,\"mqtt\":{\"port\":1884}}");
  assertRefused("required", "mqtt.password", "{\"version\":1,\"mqtt\":{\"user\":\"x\"}}");
  assertRefused("required", "wifi.password", "{\"version\":1,\"wifi\":{\"ssid\":\"evil\"}}");
}

void test_unchanged_host_does_not_need_the_password() {
  DeviceConfig c = sample();
  TEST_ASSERT_FALSE((bool) applyConfigPatch(
      "{\"version\":1,\"mqtt\":{\"host\":\"192.168.1.10\",\"port\":1883}}", true, c));
}

void test_malformed_patches() {
  assertRefused("invalid_json", "", "");
  assertRefused("invalid_json", "", "{");
  assertRefused("invalid_json", "", "[]");
  assertRefused("unsupported_version", "version", "{}");
  assertRefused("unsupported_version", "version", "{\"version\":2}");
  assertRefused("invalid_type", "wifi", "{\"version\":1,\"wifi\":\"home\"}");
  assertRefused("invalid_type", "mqtt", "{\"version\":1,\"mqtt\":null}");
  assertRefused("invalid_type", "mqtt.host", "{\"version\":1,\"mqtt\":{\"host\":5}}");
  assertRefused("invalid_type", "mqtt.password", "{\"version\":1,\"mqtt\":{\"password\":null}}");
  assertRefused("invalid_type", "mqtt.port", "{\"version\":1,\"mqtt\":{\"port\":\"1883\"}}");
  assertRefused("invalid_value", "mqtt.port", "{\"version\":1,\"mqtt\":{\"port\":65536}}");
  assertRefused("invalid_value", "mqtt.port", "{\"version\":1,\"mqtt\":{\"port\":-1}}");
}

void test_one_bad_section_blocks_the_whole_patch() {
  assertRefused("invalid_value", "mqtt.host",
                "{\"version\":1,\"wifi\":{\"ssid\":\"n\",\"password\":\"12345678\"},"
                "\"mqtt\":{\"host\":\"bad host\",\"password\":\"p\"}}");
}

void test_embedded_nul_is_rejected() {
  assertRefused("invalid_value", "mqtt.password",
                "{\"version\":1,\"mqtt\":{\"password\":\"a\\u0000b\"}}");
}

void test_wifi_can_be_excluded() {
  DeviceConfig c = sample();
  assertError("not_allowed", "wifi",
              applyConfigPatch("{\"version\":1,\"wifi\":{\"ssid\":\"n\"}}", false, c));
}

void test_error_json() {
  TEST_ASSERT_EQUAL_STRING("{\"error\":{\"code\":\"required\",\"field\":\"mqtt.password\"}}",
                           errorToJson({"required", "mqtt.password"}).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_wifi_limits);
  RUN_TEST(test_mqtt_host);
  RUN_TEST(test_mqtt_credentials);
  RUN_TEST(test_token_comparison);
  RUN_TEST(test_storage_round_trip);
  RUN_TEST(test_unusable_storage_is_rejected);
  RUN_TEST(test_public_json_has_no_secrets);
  RUN_TEST(test_patch_changes_only_what_it_names);
  RUN_TEST(test_patch_of_everything);
  RUN_TEST(test_stored_password_is_not_sent_to_a_new_place);
  RUN_TEST(test_unchanged_host_does_not_need_the_password);
  RUN_TEST(test_malformed_patches);
  RUN_TEST(test_one_bad_section_blocks_the_whole_patch);
  RUN_TEST(test_embedded_nul_is_rejected);
  RUN_TEST(test_wifi_can_be_excluded);
  RUN_TEST(test_error_json);
  return UNITY_END();
}
