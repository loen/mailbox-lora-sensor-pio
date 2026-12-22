#include "button_gesture.h"

namespace mailbox {

namespace {
constexpr uint32_t kDebounceMs = 30;   // the button must read as released for this long
}

ButtonGesture::Action ButtonGesture::update(bool pressed, uint32_t nowMs) {
  if (pressed) {
    if (!down_) {
      down_ = true;
      pressedAtMs_ = nowMs;
    }
    lastSeenMs_ = nowMs;
    return Action::None;
  }
  if (!down_ || (uint32_t) (nowMs - lastSeenMs_) < kDebounceMs) return Action::None;
  down_ = false;
  return actionFor(heldMs());
}

ButtonGesture::Action ButtonGesture::pending() const {
  return down_ ? actionFor(heldMs()) : Action::None;
}

ButtonGesture::Action ButtonGesture::actionFor(uint32_t heldMs) const {
  if (heldMs >= kFactoryResetHoldMs) return Action::FactoryReset;
  if (heldMs >= kSetupHoldMs) return Action::Setup;
  if (heldMs < kShortPressMaxMs) return Action::ShortPress;
  return Action::None;                          // let go before the setup hold: changed their mind
}

}  // namespace mailbox
