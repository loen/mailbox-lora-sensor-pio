#include "update_status.h"

#include <ArduinoJson.h>

#include "version.h"

namespace mailbox {

namespace {

constexpr int kApiVersion = 1;

const char *stateName(UpdateState state) {
  switch (state) {
    case UpdateState::Checking: return "checking";
    case UpdateState::Downloading: return "downloading";
    case UpdateState::Verifying: return "verifying";
    case UpdateState::WaitingRestart: return "waiting_restart";
    case UpdateState::Confirming: return "confirming";
    case UpdateState::Idle: break;
  }
  return "idle";
}

std::string serialize(const JsonDocument &doc) {
  std::string out;
  serializeJson(doc, out);
  return out;
}

}  // namespace

void UpdateStatus::start(const std::string &version) {
  state = UpdateState::Checking;
  target = version;
  doneBytes = totalBytes = 0;
  restarting = false;
}

int UpdateStatus::percent() const {
  return totalBytes == 0 ? 0 : (int) ((uint64_t) doneBytes * 100 / totalBytes);
}

void UpdateStatus::finish(const std::string &error, uint32_t random) {
  resultId = resultId == 0 ? random : resultId + 1;
  if (resultId == 0) resultId = 1;
  resultTarget = target;
  resultError = error;
  state = UpdateState::Idle;
  target.clear();
  doneBytes = totalBytes = 0;
  restarting = false;
}

std::string updateToJson(const UpdateStatus &s, const std::string &installed) {
  JsonDocument doc;
  doc["version"] = kApiVersion;
  doc["installed"] = installed;
  doc["state"] = stateName(s.state);
  if (s.inProgress()) {
    doc["target"] = s.target;
    doc["automatic"] = false;
  }
  if (s.state == UpdateState::Downloading) doc["percent"] = s.percent();
  if (s.resultId != 0) {
    JsonObject result = doc["last_result"].to<JsonObject>();
    result["id"] = s.resultId;
    result["target"] = s.resultTarget;
    result["result"] = s.resultError.empty() ? "installed" : "failed";
    if (!s.resultError.empty()) result["error"] = s.resultError;
    result["automatic"] = false;
  }
  return serialize(doc);
}

ConfigError parseUpdateRequest(const std::string &json, const std::string &installed,
                               std::string &target) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc.is<JsonObjectConst>()) return {"invalid_json", ""};
  if (doc["version"] != kApiVersion) return {"unsupported_version", "version"};

  Version current, wanted;
  if (!parseVersion(installed, current)) return {"not_allowed", "target"};
  JsonVariantConst value = doc["target"];
  if (value.isUnbound()) return {"required", "target"};
  if (!value.is<const char *>()) return {"invalid_type", "target"};
  const std::string text = value.as<std::string>();
  if (!parseVersion(text, wanted) || !(current < wanted)) return {"invalid_value", "target"};
  target = text;
  return {};
}

std::string updateToStorage(const UpdateStatus &s) {
  JsonDocument doc;
  if (s.inProgress()) doc["target"] = s.target;
  if (s.restarting) doc["restarting"] = true;
  if (s.resultId != 0) {
    doc["result"]["id"] = s.resultId;
    doc["result"]["target"] = s.resultTarget;
    doc["result"]["error"] = s.resultError;
  }
  return serialize(doc);
}

bool updateFromStorage(const std::string &json, UpdateStatus &out) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  UpdateStatus s;
  s.resultId = doc["result"]["id"] | (uint32_t) 0;
  s.resultTarget = doc["result"]["target"] | "";
  s.resultError = doc["result"]["error"] | "";
  s.target = doc["target"] | "";
  s.restarting = doc["restarting"] | false;
  out = s;
  return true;
}

bool resumeUpdate(UpdateStatus &s, const StartedImage &image, uint32_t random) {
  if (image.onTrial) {
    if (s.target.empty()) s.target = image.version;
    s.state = UpdateState::Confirming;
    return false;                               // the stored target tells the old version later
  }
  if (s.target.empty()) return false;
  if (s.target == image.version) {
    s.succeed(random);                          // confirmed, but reset before that was stored
  } else {
    s.fail(s.restarting && image.otherRejected ? "rolled_back" : "interrupted", random);
  }
  return true;
}

}  // namespace mailbox
