#include "wifi_change.h"

namespace mailbox {

void WifiChange::start(const WifiConfig &wifi, uint32_t nowMs) {
  candidate_ = wifi;
  startedMs_ = nowMs;
  state_ = State::Pending;
}

WifiChange::Step WifiChange::poll(bool connected, uint32_t nowMs) {
  if (state_ != State::Pending) return Step::None;
  if (connected) {
    state_ = State::Ok;
    return Step::Commit;
  }
  if ((uint32_t) (nowMs - startedMs_) < kWifiChangeTimeoutMs) return Step::None;
  state_ = State::Reverted;
  return Step::Revert;
}

const char *WifiChange::status() const {
  switch (state_) {
    case State::Pending:  return "pending";
    case State::Ok:       return "ok";
    case State::Reverted: return "reverted";
    case State::None:
    default:              return "none";
  }
}

}  // namespace mailbox
