#include <stdint.h>

#include <string>

#include <unity.h>

#include "wifi_change.h"

using namespace mailbox;

void setUp() {}
void tearDown() {}

namespace {
using Step = WifiChange::Step;
}

void test_idle() {
  WifiChange c;
  TEST_ASSERT_EQUAL_STRING("none", c.status());
  TEST_ASSERT_FALSE(c.inProgress());
  TEST_ASSERT_TRUE(c.poll(true, 0) == Step::None);
}

void test_commit_once_connected() {
  WifiChange c;
  c.start({"new", "12345678"}, 1000);
  TEST_ASSERT_EQUAL_STRING("pending", c.status());
  TEST_ASSERT_EQUAL_STRING("new", c.candidate().ssid.c_str());
  TEST_ASSERT_TRUE(c.poll(false, 2000) == Step::None);
  TEST_ASSERT_TRUE(c.poll(true, 3000) == Step::Commit);
  TEST_ASSERT_TRUE(c.poll(true, 3020) == Step::None);
  TEST_ASSERT_EQUAL_STRING("ok", c.status());
}

void test_revert_after_the_timeout() {
  WifiChange c;
  const uint32_t t0 = UINT32_MAX - 10;                        // across the clock wraparound
  c.start({"new", "12345678"}, t0);
  TEST_ASSERT_TRUE(c.poll(false, t0 + kWifiChangeTimeoutMs - 1) == Step::None);
  TEST_ASSERT_TRUE(c.poll(false, t0 + kWifiChangeTimeoutMs) == Step::Revert);
  TEST_ASSERT_TRUE(c.poll(false, t0 + kWifiChangeTimeoutMs + 1) == Step::None);
  TEST_ASSERT_EQUAL_STRING("reverted", c.status());
}

void test_can_be_tried_again() {
  WifiChange c;
  c.start({"a", ""}, 0);
  c.poll(false, kWifiChangeTimeoutMs);
  c.start({"b", ""}, 100000);
  TEST_ASSERT_TRUE(c.inProgress());
  TEST_ASSERT_TRUE(c.poll(true, 100001) == Step::Commit);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_idle);
  RUN_TEST(test_commit_once_connected);
  RUN_TEST(test_revert_after_the_timeout);
  RUN_TEST(test_can_be_tried_again);
  return UNITY_END();
}
