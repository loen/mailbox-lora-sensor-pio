#include "updater.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>

#include <string>

#include "config_store.h"
#include "firmware_download.h"
#include "manifest.h"
#include "network.h"
#include "signature.h"
#include "update_trial.h"

using namespace mailbox;

#define HTTP_TIMEOUT_MS 10000
#define TRIAL_RESTART_MS (kTrialMaxMs + 60000)   // when loop() has not ended the trial by then

// Overrides a weak function of the Arduino core, which would otherwise confirm every new version
// before setup().
extern "C" bool verifyRollbackLater() { return true; }

namespace updater {

namespace {

// Fixed, so that nobody on the local network can point the receiver at another server.
const char kServer[] = "https://d27wlyqu4roc1e.cloudfront.net/receiver/";

TaskHandle_t task = NULL;
SemaphoreHandle_t mutex = NULL;
UpdateStatus current;               // guarded by `mutex`
bool trial = false;
esp_timer_handle_t trialTimer = NULL;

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

esp_ota_img_states_t slotState(const esp_partition_t *slot) {
  esp_ota_img_states_t state;
  return slot != NULL && esp_ota_get_state_partition(slot, &state) == ESP_OK ? state
                                                                             : ESP_OTA_IMG_UNDEFINED;
}

void fail(const char *error) {
  UpdateStatus result;
  {
    Lock lock;
    current.fail(error, esp_random());
    result = current;
  }
  config_store::saveUpdate(updateToStorage(result));
  Serial.printf("Update: failed, %s\n", error);
}

void updateTask(void *) {
  while (!network::wifiOk()) vTaskDelay(pdMS_TO_TICKS(500));
  checkForNewVersion();

  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const std::string target = status().target;
    if (const char *error = update(target)) {
      fail(error);
    } else {
      Serial.printf("Update: %s downloaded and checked\n", target.c_str());
      Lock lock;
      current.state = UpdateState::WaitingRestart;
    }
  }
}

}  // namespace

const char *installedVersion() { return FIRMWARE_VERSION; }

void init() {
  mutex = xSemaphoreCreateMutex();
  trial = slotState(esp_ota_get_running_partition()) == ESP_OTA_IMG_PENDING_VERIFY;
  if (!trial) return;
  Serial.println("Update: this version is on trial");
  esp_timer_create_args_t args = {};
  args.callback = [](void *) { esp_restart(); };
  args.name = "trial";
  ESP_ERROR_CHECK(esp_timer_create(&args, &trialTimer));
  ESP_ERROR_CHECK(esp_timer_start_once(trialTimer, (uint64_t) TRIAL_RESTART_MS * 1000));
}

bool onTrial() { return trial; }

void begin() {
  StartedImage image;
  image.version = installedVersion();
  image.onTrial = trial;
  const esp_ota_img_states_t other = slotState(esp_ota_get_next_update_partition(NULL));
  image.otherRejected = other == ESP_OTA_IMG_ABORTED || other == ESP_OTA_IMG_INVALID;
  updateFromStorage(config_store::loadUpdate(), current);
  if (resumeUpdate(current, image, esp_random())) {
    Serial.printf("Update: %s %s\n", current.resultTarget.c_str(),
                  current.resultError.empty() ? "installed" : current.resultError.c_str());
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

bool restartPending() {
  Lock lock;
  return current.state == UpdateState::WaitingRestart;
}

bool startNewVersion() {
  UpdateStatus restarting;
  {
    Lock lock;
    current.restarting = true;
    restarting = current;
  }
  config_store::saveUpdate(updateToStorage(restarting));   // first, so that it is known afterwards
  const esp_err_t result = esp_ota_set_boot_partition(esp_ota_get_next_update_partition(NULL));
  if (result != ESP_OK) {
    fail(result == ESP_ERR_OTA_VALIDATE_FAILED ? "image_invalid" : "flash_failed");
    return false;
  }
  Serial.printf("Update: starting %s\n", restarting.target.c_str());
  return true;
}

void confirm() {
  if (!trial) return;
  if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) {
    Serial.println("!! Update: confirming failed");   // the next restart goes back
    return;
  }
  trial = false;
  esp_timer_stop(trialTimer);
  UpdateStatus result;
  {
    Lock lock;
    current.succeed(esp_random());
    result = current;
  }
  config_store::saveUpdate(updateToStorage(result));
  Serial.printf("Update: %s installed\n", result.resultTarget.c_str());
}

}  // namespace updater
