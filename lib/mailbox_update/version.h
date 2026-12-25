// Firmware version numbers, MAJOR.MINOR.PATCH.
#pragma once

#include <stdint.h>
#include <string>

namespace mailbox {

struct Version {
  uint16_t major = 0;
  uint16_t minor = 0;
  uint16_t patch = 0;
};

// Accepts exactly three numbers from 0 to 65535 without leading zeros, e.g. "1.10.0".
bool parseVersion(const std::string &text, Version &out);

// Compared as numbers: 1.9.0 is older than 1.10.0.
bool operator<(const Version &a, const Version &b);

}  // namespace mailbox
