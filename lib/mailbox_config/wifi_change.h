// Switching to another Wi-Fi network over the network: the new one is saved only after the
// device has connected to it, otherwise the device returns to the old one. Without this a
// mistyped password would cut the device off from the app.
#pragma once

#include <stdint.h>

#include "device_config.h"

namespace mailbox {

constexpr uint32_t kWifiChangeTimeoutMs = 30000;

class WifiChange {
 public:
  enum class Step {
    None,
    Commit,    // connected – save the new network
    Revert,    // timed out – go back to the old network
  };

  void start(const WifiConfig &wifi, uint32_t nowMs);

  // `connected` must refer to the new network. Reports Commit or Revert once.
  Step poll(bool connected, uint32_t nowMs);

  bool inProgress() const { return state_ == State::Pending; }
  const WifiConfig &candidate() const { return candidate_; }
  const char *status() const;   // for the app: "none", "pending", "ok" or "reverted"

 private:
  enum class State { None, Pending, Ok, Reverted };

  State state_ = State::None;
  WifiConfig candidate_;
  uint32_t startedMs_ = 0;
};

}  // namespace mailbox
