#include "manifest.h"

#include <ArduinoJson.h>

namespace mailbox {

namespace {

constexpr int kFormat = 1;
constexpr size_t kSha256Digits = 64;
constexpr size_t kMaxSignature = 96;      // base64 of a P-256 signature, at most 72 bytes

bool isSha256(const std::string &s) {
  if (s.size() != kSha256Digits) return false;
  for (char c : s) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

}  // namespace

bool parseManifest(const std::string &json, Manifest &out) {
  if (json.size() > kMaxManifestBytes) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  if (!doc["format"].is<int>() || doc["format"].as<int>() != kFormat) return false;

  Manifest m;
  Version latest;
  m.latestVersion = doc["latestVersion"] | "";
  if (!parseVersion(m.latestVersion, latest)) return false;

  JsonVariantConst critical = doc["criticalBelow"];
  if (!critical.isUnbound()) {
    Version below;
    m.criticalBelow = critical | "";
    if (!parseVersion(m.criticalBelow, below) || latest < below) return false;
  }

  // no free choice of a path, so a manifest cannot point anywhere else
  m.file = doc["file"] | "";
  if (m.file != m.latestVersion + "/firmware.bin") return false;

  if (!doc["size"].is<uint32_t>()) return false;
  m.size = doc["size"].as<uint32_t>();
  if (m.size == 0 || m.size > kMaxFirmwareBytes) return false;

  m.sha256 = doc["sha256"] | "";
  if (!isSha256(m.sha256)) return false;

  m.signature = doc["signature"] | "";
  if (m.signature.empty() || m.signature.size() > kMaxSignature) return false;

  out = m;
  return true;
}

std::string signedText(const Manifest &m) {
  return "lora-smart-home-firmware\n1\nreceiver\n" + m.latestVersion + "\n" + m.criticalBelow +
         "\n" + m.file + "\n" + std::to_string(m.size) + "\n" + m.sha256 + "\n";
}

bool isNewer(const Manifest &m, const Version &installed) {
  Version latest;
  return parseVersion(m.latestVersion, latest) && installed < latest;
}

bool isCritical(const Manifest &m, const Version &installed) {
  Version below;
  return parseVersion(m.criticalBelow, below) && installed < below;
}

}  // namespace mailbox
