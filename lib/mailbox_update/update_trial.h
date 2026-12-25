// A new firmware version runs on trial after its first start. Until it is confirmed, any restart
// makes the bootloader return to the previous version.
#pragma once

#include <stdint.h>

namespace mailbox {

constexpr uint32_t kTrialMinMs = 60000;         // it has to work at least this long
constexpr uint32_t kTrialMaxMs = 600000;        // and reach Wi-Fi within this time

class UpdateTrial {
 public:
  enum class Step { None, Confirm, GoBack };

  void start(uint32_t nowMs);
  void stop() { active_ = false; }
  bool active() const { return active_; }

  // Call often. Reports Confirm once; GoBack until the trial is stopped, because the restart
  // may have to wait for the sender.
  Step poll(bool settingsOk, bool wifiOk, uint32_t nowMs);

 private:
  bool active_ = false;
  uint32_t startedMs_ = 0;
};

// The sender repeats a message for at most ~15 s when it misses the ACK. A planned restart waits
// until that is over, so that no mail is lost or counted twice.
constexpr uint32_t kQuietBeforeRestartMs = 20000;

class RadioQuiet {
 public:
  void onMailboxOpen(uint32_t nowMs);           // repeated messages included
  bool mayRestart(uint32_t nowMs);

 private:
  bool waiting_ = false;
  uint32_t lastMs_ = 0;
};

}  // namespace mailbox
