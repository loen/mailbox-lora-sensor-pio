// Firmware updates from the server, ordered over the REST API. So far the new firmware is only
// downloaded into the free app slot and checked; it is not started.
#pragma once

#include <string>

#include "update_status.h"

namespace updater {

// "0.1.1", or empty in a build made outside the release workflow.
const char *installedVersion();

// Starts the update task. Before anything is ordered it checks once for a newer version, as
// soon as Wi-Fi works, and prints the result.
void begin();

// Orders an update to `target`, checked before with parseUpdateRequest(). Returns false when one
// is already in progress.
bool start(const std::string &target);

mailbox::UpdateStatus status();

}  // namespace updater
