#include <unity.h>

#include "link_status.h"

using namespace mailbox;

void setUp() {}
void tearDown() {}

static void expect(const char *text, const LinkStatus &s) {
  TEST_ASSERT_EQUAL_STRING(text, formatLinkStatus(s).c_str());
}

void test_starting_is_not_shown_as_a_failure() {
  LinkStatus s;
  s.mqttCode = -1;              // "disconnected", before any attempt
  expect("WiFi...", s);
  s.sinceStartMs = kStartingMs - 1;
  expect("WiFi...", s);
  s.wifiOk = true;
  expect("MQTT...", s);
  s.mqttOk = s.mqttTried = true;
  expect("W:OK M:OK", s);
}

void test_wifi_missing_for_too_long() {
  LinkStatus s;
  s.sinceStartMs = kStartingMs;
  expect("W:-- M:--", s);
}

void test_wifi_lost_soon_after_connecting() {
  LinkStatus s;
  s.mqttTried = true;
  s.sinceStartMs = 5000;
  expect("W:-- M:--", s);
}

void test_failed_mqtt_shows_the_code() {
  LinkStatus s;
  s.wifiOk = s.mqttTried = true;
  s.mqttCode = -2;
  expect("W:OK M:-2", s);
  s.mqttCode = 5;
  expect("W:OK M:5", s);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_starting_is_not_shown_as_a_failure);
  RUN_TEST(test_wifi_missing_for_too_long);
  RUN_TEST(test_wifi_lost_soon_after_connecting);
  RUN_TEST(test_failed_mqtt_shows_the_code);
  return UNITY_END();
}
