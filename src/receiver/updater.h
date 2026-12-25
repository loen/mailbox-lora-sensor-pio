// Firmware updates from the server. So far it only finds out whether there is a newer version;
// nothing is downloaded or installed.
#pragma once

namespace updater {

// "0.1.1", or empty in a build made outside the release workflow.
const char *installedVersion();

// Checks once in the background, as soon as Wi-Fi works, and prints the result.
void begin();

}  // namespace updater
