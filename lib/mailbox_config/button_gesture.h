// Tells apart a short press and the two long holds of the receiver's only button.
#pragma once

#include <stdint.h>

namespace mailbox {

constexpr uint32_t kShortPressMaxMs   = 2000;
constexpr uint32_t kSetupHoldMs       = 5000;
constexpr uint32_t kFactoryResetHoldMs = 10000;

class ButtonGesture {
 public:
  enum class Action {
    None,
    ShortPress,
    Setup,          // held for kSetupHoldMs
    FactoryReset,   // held for kFactoryResetHoldMs
  };

  // Call often with the current state of the button. The action is reported when the button is
  // released, so the user can see what it is going to be and nothing happens by surprise.
  Action update(bool pressed, uint32_t nowMs);

  // What releasing the button right now would do; None while it is not pressed.
  Action pending() const;

  // Still pressed, and long enough that this is not a short press.
  bool isLongHold() const { return down_ && heldMs() >= kShortPressMaxMs; }

 private:
  // Up to the last time the button was seen pressed: the loop can stall for over a second
  // while an ACK is sent, and that must not turn a shorter press into a longer one.
  uint32_t heldMs() const { return lastSeenMs_ - pressedAtMs_; }
  Action actionFor(uint32_t heldMs) const;

  bool down_ = false;
  uint32_t pressedAtMs_ = 0;
  uint32_t lastSeenMs_ = 0;
};

}  // namespace mailbox
