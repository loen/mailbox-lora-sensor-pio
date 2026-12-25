#include "updater.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>

#include <string>

#include "config_store.h"
#include "firmware_download.h"
#include "manifest.h"
#include "network.h"
#include "signature.h"

using namespace mailbox;

#define HTTP_TIMEOUT_MS 10000

namespace updater {

namespace {

// Fixed, so that nobody on the local network can point the receiver at another server.
const char kServer[] = "https://d27wlyqu4roc1e.cloudfront.net/receiver/";

TaskHandle_t task = NULL;
SemaphoreHandle_t mutex = NULL;
UpdateStatus current;               // guarded by `mutex`

struct Lock {
  Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mutex); }
};

// Returns nullptr when `out` holds a manifest with a valid signature, otherwise an error code.
const char *fetchManifest(Manifest &out) {
  // The certificate chain and the host name are checked, but not the dates: the libraries are
  // built without that. The signature protects the content in any case.
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  if (!http.begin(client, String(kServer) + "manifest.json")) return "server_unreachable";
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("Update: server answered %d\n", code);
    return "server_unreachable";
  }
  const int size = http.getSize();              // -1 when the server does not say
  if (size <= 0 || size > (int) kMaxManifestBytes) return "manifest_invalid";
  std::string json((size_t) size, '\0');
  if (http.getStream().readBytes(&json[0], json.size()) != json.size()) {
    return "server_unreachable";
  }

  Manifest manifest;
  if (!parseManifest(json, manifest)) return "manifest_invalid";
  if (!signatureValid(signedText(manifest), manifest.signature)) return "signature_invalid";
  out = manifest;
  return nullptr;
}

void checkForNewVersion() {
  Manifest manifest;
  Version installed;
  if (const char *error = fetchManifest(manifest)) {
    Serial.printf("Update: check failed, %s\n", error);
  } else if (!parseVersion(installedVersion(), installed)) {
    Serial.printf("Update: %s is released, this is a development build\n",
                  manifest.latestVersion.c_str());
  } else if (isNewer(manifest, installed)) {
    Serial.printf("Update: %s is available%s\n", manifest.latestVersion.c_str(),
                  isCritical(manifest, installed) ? " (critical)" : "");
  } else {
    Serial.println("Update: this is the newest version");
  }
}

// Returns nullptr on success, otherwise an error code.
const char *update(const std::string &target) {
  Manifest manifest;
  if (const char *error = fetchManifest(manifest)) return error;
  if (manifest.latestVersion != target) return "target_changed";

  Serial.printf("Update: downloading %s\n", target.c_str());
  {
    Lock lock;
    current.state = UpdateState::Downloading;
    current.totalBytes = manifest.size;
  }
  return downloadFirmware(
      kServer + manifest.file, manifest,
      [](uint32_t bytes) {
        Lock lock;
        current.doneBytes = bytes;
      },
      [] {
        Lock lock;
        current.state = UpdateState::Verifying;
      });
}

void updateTask(void *) {
  while (!network::wifiOk()) vTaskDelay(pdMS_TO_TICKS(500));
  checkForNewVersion();

  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const std::string target = status().target;
    const char *error = update(target);
    UpdateStatus result;
    {
      Lock lock;
      if (error) current.fail(error, esp_random());
      else current.finish();
      result = current;
    }
    config_store::saveUpdate(updateToStorage(result));
    if (error) Serial.printf("Update: failed, %s\n", error);
    else Serial.printf("Update: %s downloaded and checked, not installed\n", target.c_str());
  }
}

}  // namespace

const char *installedVersion() { return FIRMWARE_VERSION; }

void begin() {
  mutex = xSemaphoreCreateMutex();
  bool interrupted = false;
  if (updateFromStorage(config_store::loadUpdate(), esp_random(), current, interrupted) &&
      interrupted) {
    Serial.printf("Update: %s was interrupted\n", current.resultTarget.c_str());
    config_store::saveUpdate(updateToStorage(current));
  }
  xTaskCreatePinnedToCore(updateTask, "update", 10240, NULL, 1, &task, 0);
}

bool start(const std::string &target) {
  UpdateStatus started;
  {
    Lock lock;
    if (current.inProgress()) return false;
    current.start(target);
    started = current;
  }
  config_store::saveUpdate(updateToStorage(started));   // noticed after a reset
  xTaskNotifyGive(task);
  return true;
}

UpdateStatus status() {
  Lock lock;
  return current;
}

}  // namespace updater
