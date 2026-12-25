#include <unity.h>

#include "update_trial.h"

using namespace mailbox;
using Step = UpdateTrial::Step;

void setUp() {}
void tearDown() {}

namespace {
void expect(Step expected, Step actual) {
  TEST_ASSERT_EQUAL((int) expected, (int) actual);
}
}  // namespace

void test_nothing_happens_without_a_trial() {
  UpdateTrial t;
  expect(Step::None, t.poll(false, false, kTrialMaxMs));
  TEST_ASSERT_FALSE(t.active());
}

void test_working_version_is_confirmed_once() {
  UpdateTrial t;
  t.start(500);
  expect(Step::None, t.poll(true, true, 500 + kTrialMinMs - 1));
  TEST_ASSERT_TRUE(t.active());
  expect(Step::Confirm, t.poll(true, true, 500 + kTrialMinMs));
  TEST_ASSERT_FALSE(t.active());
  expect(Step::None, t.poll(true, true, 500 + kTrialMaxMs));
}

void test_late_wifi_is_enough() {
  UpdateTrial t;
  t.start(0);
  expect(Step::None, t.poll(true, true, 1000));          // connected, but lost again
  expect(Step::None, t.poll(true, false, kTrialMinMs));
  expect(Step::Confirm, t.poll(true, true, kTrialMaxMs - 1));
}

void test_goes_back_without_wifi() {
  UpdateTrial t;
  t.start(0);
  expect(Step::None, t.poll(true, false, kTrialMaxMs - 1));
  expect(Step::GoBack, t.poll(true, false, kTrialMaxMs));
  expect(Step::GoBack, t.poll(true, true, kTrialMaxMs + 1));   // until the restart
}

void test_goes_back_at_once_with_unreadable_settings() {
  UpdateTrial t;
  t.start(0);
  expect(Step::GoBack, t.poll(false, true, 1));
}

void test_trial_over_a_clock_wrap() {
  UpdateTrial t;
  t.start(UINT32_MAX - 999);
  expect(Step::None, t.poll(true, true, kTrialMinMs - 1001));
  expect(Step::Confirm, t.poll(true, true, kTrialMinMs - 1000));
}

void test_stopped_trial() {
  UpdateTrial t;
  t.start(0);
  t.stop();
  expect(Step::None, t.poll(true, true, kTrialMinMs));
}

void test_restart_waits_for_the_sender() {
  RadioQuiet q;
  TEST_ASSERT_TRUE(q.mayRestart(0));
  q.onMailboxOpen(1000);
  TEST_ASSERT_FALSE(q.mayRestart(1000));
  q.onMailboxOpen(6000);                                 // repeated: counted from here again
  TEST_ASSERT_FALSE(q.mayRestart(6000 + kQuietBeforeRestartMs - 1));
  TEST_ASSERT_TRUE(q.mayRestart(6000 + kQuietBeforeRestartMs));
}

void test_restart_over_a_clock_wrap() {
  RadioQuiet q;
  q.onMailboxOpen(UINT32_MAX - 999);
  TEST_ASSERT_FALSE(q.mayRestart(0));
  TEST_ASSERT_TRUE(q.mayRestart(kQuietBeforeRestartMs - 1000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_happens_without_a_trial);
  RUN_TEST(test_working_version_is_confirmed_once);
  RUN_TEST(test_late_wifi_is_enough);
  RUN_TEST(test_goes_back_without_wifi);
  RUN_TEST(test_goes_back_at_once_with_unreadable_settings);
  RUN_TEST(test_trial_over_a_clock_wrap);
  RUN_TEST(test_stopped_trial);
  RUN_TEST(test_restart_waits_for_the_sender);
  RUN_TEST(test_restart_over_a_clock_wrap);
  return UNITY_END();
}
