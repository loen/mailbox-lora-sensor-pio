// Progress and result of a firmware update, and the messages about it exchanged with the app
// (docs/provisioning.md).
#pragma once

#include <stdint.h>
#include <string>

#include "device_config.h"

namespace mailbox {

enum class UpdateState {
  Idle,
  Checking,         // reading the manifest
  Downloading,
  Verifying,
  WaitingRestart,   // the new version is ready and will be started soon
  Confirming,       // the new version runs on trial, see update_trial.h
};

struct UpdateStatus {
  UpdateState state = UpdateState::Idle;
  std::string target;          // the version being installed, empty when idle
  uint32_t doneBytes = 0;
  uint32_t totalBytes = 0;
  bool restarting = false;     // the new version was about to be started

  // The last finished update. The id is different for every one, 0 = there was none.
  uint32_t resultId = 0;
  std::string resultTarget;
  std::string resultError;     // empty = installed

  bool inProgress() const { return state != UpdateState::Idle; }

  void start(const std::string &version);
  int percent() const;                                    // of the download

  // Both go back to idle. `random` makes the first id, so that ids do not repeat after the
  // settings are erased.
  void succeed(uint32_t random) { finish("", random); }
  void fail(const std::string &error, uint32_t random) { finish(error, random); }

 private:
  void finish(const std::string &error, uint32_t random);
};

// Body of GET /api/v1/update. `installed` is empty in a development build.
std::string updateToJson(const UpdateStatus &status, const std::string &installed);

// Checks the body of POST /api/v1/update. `target` is set only when there is no error.
ConfigError parseUpdateRequest(const std::string &json, const std::string &installed,
                               std::string &target);

// What is kept in flash: the last result, and the target while an update is in progress.
std::string updateToStorage(const UpdateStatus &status);

bool updateFromStorage(const std::string &json, UpdateStatus &out);

// What the bootloader has started.
struct StartedImage {
  std::string version;       // empty in a development build
  bool onTrial = false;      // a new version, not confirmed yet
  bool otherRejected = false;   // the bootloader has given up the version in the other slot
};

// Works out after a start how an update stored as unfinished has ended, or that it is now being
// confirmed. Returns true when there is a new result to store.
bool resumeUpdate(UpdateStatus &status, const StartedImage &image, uint32_t random);

}  // namespace mailbox
