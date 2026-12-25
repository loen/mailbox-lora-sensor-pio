#include "update_trial.h"

namespace mailbox {

void UpdateTrial::start(uint32_t nowMs) {
  active_ = true;
  startedMs_ = nowMs;
}

UpdateTrial::Step UpdateTrial::poll(bool settingsOk, bool wifiOk, uint32_t nowMs) {
  if (!active_) return Step::None;
  if (!settingsOk) return Step::GoBack;         // the previous version could read them
  const uint32_t elapsed = nowMs - startedMs_;  // correct also when the clock wraps around
  if (elapsed >= kTrialMaxMs) return Step::GoBack;
  if (elapsed < kTrialMinMs || !wifiOk) return Step::None;
  active_ = false;
  return Step::Confirm;
}

void RadioQuiet::onMailboxOpen(uint32_t nowMs) {
  waiting_ = true;
  lastMs_ = nowMs;
}

bool RadioQuiet::mayRestart(uint32_t nowMs) {
  if (waiting_ && (uint32_t) (nowMs - lastMs_) >= kQuietBeforeRestartMs) waiting_ = false;
  return !waiting_;
}

}  // namespace mailbox
