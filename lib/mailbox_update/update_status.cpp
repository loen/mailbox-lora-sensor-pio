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
}

void UpdateStatus::finish() {
  state = UpdateState::Idle;
  target.clear();
  doneBytes = totalBytes = 0;
}

void UpdateStatus::fail(const std::string &error, uint32_t random) {
  resultId = resultId == 0 ? random : resultId + 1;
  if (resultId == 0) resultId = 1;
  resultTarget = target;
  resultError = error;
  finish();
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
  if (s.state == UpdateState::Downloading) {
    doc["percent"] = s.totalBytes == 0 ? 0 : (int) ((uint64_t) s.doneBytes * 100 / s.totalBytes);
  }
  if (s.resultId != 0) {
    JsonObject result = doc["last_result"].to<JsonObject>();
    result["id"] = s.resultId;
    result["target"] = s.resultTarget;
    result["result"] = "failed";
    result["error"] = s.resultError;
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
  if (s.resultId != 0) {
    doc["result"]["id"] = s.resultId;
    doc["result"]["target"] = s.resultTarget;
    doc["result"]["error"] = s.resultError;
  }
  return serialize(doc);
}

bool updateFromStorage(const std::string &json, uint32_t random, UpdateStatus &out,
                       bool &interrupted) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  UpdateStatus s;
  s.resultId = doc["result"]["id"] | (uint32_t) 0;
  s.resultTarget = doc["result"]["target"] | "";
  s.resultError = doc["result"]["error"] | "";
  s.target = doc["target"] | "";
  interrupted = !s.target.empty();
  if (interrupted) s.fail("interrupted", random);
  out = s;
  return true;
}

}  // namespace mailbox
