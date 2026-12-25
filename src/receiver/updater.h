// Firmware updates from the server, ordered over the REST API: download into the free app slot,
// start on trial, then confirm. Restarting is left to loop(), which knows the state of the mail.
#pragma once

#include <string>

#include "update_status.h"

namespace updater {

// "0.1.1", or empty in a build made outside the release workflow.
const char *installedVersion();

// Call first in setup(). Finds out whether this version is on trial, and if so makes sure that
// the board restarts, and with it returns to the previous version, even when setup() or loop()
// hangs.
void init();
bool onTrial();

// Starts the update task. Before anything is ordered it checks once for a newer version, as
// soon as Wi-Fi works, and prints the result.
void begin();

// Orders an update to `target`, checked before with parseUpdateRequest(). Returns false when one
// is already in progress.
bool start(const std::string &target);

mailbox::UpdateStatus status();

// A downloaded version is waiting to be started: call startNewVersion() and restart.
bool restartPending();
bool startNewVersion();      // chooses the new slot; false when it failed and nothing changes

// Ends the trial: the version stays.
void confirm();

}  // namespace updater
