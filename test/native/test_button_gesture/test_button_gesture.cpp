#include <stdint.h>

#include <string>

#include <unity.h>

#include "button_gesture.h"

using namespace mailbox;

void setUp() {}
void tearDown() {}

namespace {

using Action = ButtonGesture::Action;

// Holds the button for `heldMs`, polling every 5 ms like loop(), and returns the action.
Action hold(uint32_t heldMs, uint32_t start = 1000) {
  ButtonGesture b;
  for (uint32_t t = 0; t <= heldMs; t += 5) {
    TEST_ASSERT_TRUE(b.update(true, start + t) == Action::None);
  }
  for (uint32_t t = 5; t < 200; t += 5) {
    Action a = b.update(false, start + heldMs + t);
    if (a != Action::None) return a;
  }
  return Action::None;
}

}  // namespace

void test_actions_by_length() {
  TEST_ASSERT_TRUE(hold(50) == Action::ShortPress);
  TEST_ASSERT_TRUE(hold(1995) == Action::ShortPress);
  TEST_ASSERT_TRUE(hold(2000) == Action::None);
  TEST_ASSERT_TRUE(hold(4995) == Action::None);
  TEST_ASSERT_TRUE(hold(5000) == Action::Setup);
  TEST_ASSERT_TRUE(hold(9995) == Action::Setup);
  TEST_ASSERT_TRUE(hold(10000) == Action::FactoryReset);
}

void test_works_across_clock_wraparound() {
  TEST_ASSERT_TRUE(hold(5000, UINT32_MAX - 1000) == Action::Setup);
}

void test_reported_once() {
  ButtonGesture b;
  b.update(true, 0);
  TEST_ASSERT_TRUE(b.update(false, 100) == Action::ShortPress);
  TEST_ASSERT_TRUE(b.update(false, 200) == Action::None);
}

void test_contact_bounce_is_one_press() {
  ButtonGesture b;
  b.update(true, 0);
  TEST_ASSERT_TRUE(b.update(false, 5) == Action::None);
  b.update(true, 10);
  TEST_ASSERT_TRUE(b.update(false, 20) == Action::None);
  TEST_ASSERT_TRUE(b.update(false, 45) == Action::ShortPress);
}

void test_stalled_loop_does_not_lengthen_the_press() {
  ButtonGesture b;
  b.update(true, 0);
  b.update(true, 4000);
  // the loop was busy sending an ACK; the button was released somewhere in between
  TEST_ASSERT_TRUE(b.update(false, 5500) == Action::None);
}

void test_pending_action_for_the_hint() {
  ButtonGesture b;
  TEST_ASSERT_TRUE(b.pending() == Action::None);
  b.update(true, 0);
  TEST_ASSERT_FALSE(b.isLongHold());
  b.update(true, 3000);
  TEST_ASSERT_TRUE(b.isLongHold());
  TEST_ASSERT_TRUE(b.pending() == Action::None);
  b.update(true, 5000);
  TEST_ASSERT_TRUE(b.pending() == Action::Setup);
  b.update(true, 10000);
  TEST_ASSERT_TRUE(b.pending() == Action::FactoryReset);
  b.update(false, 10100);
  TEST_ASSERT_FALSE(b.isLongHold());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_actions_by_length);
  RUN_TEST(test_works_across_clock_wraparound);
  RUN_TEST(test_reported_once);
  RUN_TEST(test_contact_bounce_is_one_press);
  RUN_TEST(test_stalled_loop_does_not_lengthen_the_press);
  RUN_TEST(test_pending_action_for_the_hint);
  return UNITY_END();
}
