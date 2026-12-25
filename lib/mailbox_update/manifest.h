// The manifest on the update server: which firmware is the newest one and how to check it.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>

#include "version.h"

namespace mailbox {

constexpr size_t kMaxManifestBytes = 4096;
constexpr uint32_t kMaxFirmwareBytes = 0x3C0000;   // one app slot, see partitions_receiver.csv

struct Manifest {
  std::string latestVersion;
  std::string criticalBelow;   // empty = critical for no version
  std::string file;            // path below the server address
  uint32_t size = 0;
  std::string sha256;          // 64 lowercase hex digits
  std::string signature;       // base64
};

// Reads the manifest and checks every field. Says nothing about who wrote it: the signature over
// signedText() has to be verified before anything in it is used.
bool parseManifest(const std::string &json, Manifest &out);

// The bytes that the release workflow signs (.github/workflows/release.yml).
std::string signedText(const Manifest &manifest);

bool isNewer(const Manifest &manifest, const Version &installed);

// A security fix that `installed` is missing.
bool isCritical(const Manifest &manifest, const Version &installed);

}  // namespace mailbox
