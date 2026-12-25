// Progress and result of a firmware update, and the messages about it exchanged with the app
// (docs/provisioning.md).
#pragma once

#include <stdint.h>
#include <string>

#include "device_config.h"

namespace mailbox {

enum class UpdateState { Idle, Checking, Downloading, Verifying };

struct UpdateStatus {
  UpdateState state = UpdateState::Idle;
  std::string target;          // the version being installed, empty when idle
  uint32_t doneBytes = 0;
  uint32_t totalBytes = 0;

  // The last finished update. The id is different for every one, 0 = there was none.
  uint32_t resultId = 0;
  std::string resultTarget;
  std::string resultError;

  bool inProgress() const { return state != UpdateState::Idle; }

  void start(const std::string &version);
  void finish();                                          // back to idle without a result
  // `random` makes the first id, so that ids do not repeat after the settings are erased.
  void fail(const std::string &error, uint32_t random);
};

// Body of GET /api/v1/update. `installed` is empty in a development build.
std::string updateToJson(const UpdateStatus &status, const std::string &installed);

// Checks the body of POST /api/v1/update. `target` is set only when there is no error.
ConfigError parseUpdateRequest(const std::string &json, const std::string &installed,
                               std::string &target);

// What is kept in flash: the last result, and the target while an update is in progress.
std::string updateToStorage(const UpdateStatus &status);

// An update that was still in progress when this was stored has been cut off by a reset or a
// power cut; it is reported as "interrupted" and `interrupted` is set.
bool updateFromStorage(const std::string &json, uint32_t random, UpdateStatus &out,
                       bool &interrupted);

}  // namespace mailbox
