// Downloads a firmware image into the app slot that is not running, and checks it.
#pragma once

#include <functional>

#include "manifest.h"

// Returns nullptr when the free slot holds a complete image with the right checksum, otherwise
// an error code of the update API. The slot is not chosen for the next start.
// `progress` gets the number of bytes written so far, `verifying` is called after the last one.
const char *downloadFirmware(const std::string &url, const mailbox::Manifest &manifest,
                             const std::function<void(uint32_t)> &progress,
                             const std::function<void()> &verifying);
