#include "rest_api.h"

#include <WebServer.h>

#include "config_json.h"

using namespace mailbox;

namespace rest_api {

namespace {

WebServer server(kPort);
RestBackend *backend = nullptr;

void reply(int code, const std::string &json) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", json.c_str());
}

void replyError(int code, const ConfigError &error) {
  reply(code, errorToJson(error));
}

// Every request needs the token handed over during setup. Being a custom header value, it also
// keeps web pages opened in a browser on the same network from calling the API.
bool authorized() {
  const std::string header = server.header("Authorization").c_str();
  const std::string scheme = "Bearer ";
  if (header.compare(0, scheme.size(), scheme) == 0 &&
      tokenMatches(backend->config().apiToken, header.substr(scheme.size()))) {
    return true;
  }
  replyError(401, {"unauthorized", ""});
  return false;
}

void getStatus() {
  if (authorized()) reply(200, backend->statusJson());
}

void getConfig() {
  if (authorized()) reply(200, configToPublicJson(backend->config()));
}

void patchConfig() {
  if (!authorized()) return;
  if (backend->wifiChangeInProgress()) return replyError(409, {"busy", "wifi"});

  DeviceConfig updated = backend->config();
  if (ConfigError e = applyConfigPatch(server.arg("plain").c_str(), true, updated)) {
    return replyError(400, e);
  }
  const WifiConfig &old = backend->config().wifi;
  const bool wifiChanged = updated.wifi.ssid != old.ssid || updated.wifi.password != old.password;
  if (wifiChanged && backend->updateStatus().inProgress()) {
    return replyError(409, {"busy", "update"});       // it would cut off the download
  }
  if (!backend->apply(updated)) return replyError(500, {"save_failed", ""});
  // 202: the new network is still going to be tried, see "wifi.change" in the status
  reply(wifiChanged ? 202 : 200, configToPublicJson(updated));
}

void replyUpdate(int code) {
  reply(code, updateToJson(backend->updateStatus(), backend->installedVersion()));
}

void getUpdate() {
  if (authorized()) replyUpdate(200);
}

void postUpdate() {
  if (!authorized()) return;
  if (backend->wifiChangeInProgress()) return replyError(409, {"busy", "wifi"});
  if (backend->updateStatus().inProgress()) return replyError(409, {"busy", "update"});

  std::string target;
  if (ConfigError e = parseUpdateRequest(server.arg("plain").c_str(), backend->installedVersion(),
                                         target)) {
    return replyError(400, e);
  }
  if (!backend->startUpdate(target)) return replyError(409, {"busy", "update"});
  replyUpdate(202);
}

}  // namespace

void begin(RestBackend &b) {
  backend = &b;
  server.on("/api/v1/status", HTTP_GET, getStatus);
  server.on("/api/v1/config", HTTP_GET, getConfig);
  server.on("/api/v1/config", HTTP_PATCH, patchConfig);
  server.on("/api/v1/update", HTTP_GET, getUpdate);
  server.on("/api/v1/update", HTTP_POST, postUpdate);
  server.onNotFound([] { replyError(404, {"not_found", ""}); });
  server.begin();
}

void poll() {
  server.handleClient();
}

}  // namespace rest_api
