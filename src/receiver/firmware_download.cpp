#include "firmware_download.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

#include <vector>

#include "network.h"

using namespace mailbox;

#define HTTP_TIMEOUT_MS     10000     // also the longest pause in the data
#define ATTEMPTS            3         // connections; each continues where the last one broke
#define RETRY_DELAY_MS      5000
#define WIFI_WAIT_MS        60000     // before each attempt
#define DOWNLOAD_LIMIT_MS   1800000   // a server that sends hardly anything cannot block updates
#define BUFFER_BYTES        4096

namespace {

// Writes the image to the free slot and calculates its checksum on the way.
class ImageWriter {
 public:
  ImageWriter() { mbedtls_sha256_init(&sha_); }
  ~ImageWriter() {
    if (open_) esp_ota_abort(handle_);
    mbedtls_sha256_free(&sha_);
  }
  ImageWriter(const ImageWriter &) = delete;
  ImageWriter &operator=(const ImageWriter &) = delete;

  bool begin() {
    // Sequential writes erase the slot step by step. Erasing it at once would stop LoRa.
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
    open_ = slot != NULL && esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &handle_) == ESP_OK;
    return open_ && mbedtls_sha256_starts(&sha_, 0) == 0;
  }

  const char *write(const uint8_t *data, size_t size) {
    // the first bytes already tell whether this is an image at all
    if (const char *error = errorCode(esp_ota_write(handle_, data, size))) return error;
    if (mbedtls_sha256_update(&sha_, data, size) != 0) return "flash_failed";
    written_ += size;
    return nullptr;
  }

  const char *finish(const std::string &expectedSha256) {
    uint8_t hash[32];
    if (mbedtls_sha256_finish(&sha_, hash) != 0) return "flash_failed";
    std::string hex;
    for (uint8_t b : hash) {
      char digits[3];
      snprintf(digits, sizeof(digits), "%02x", b);
      hex += digits;
    }
    if (hex != expectedSha256) return "checksum_mismatch";
    open_ = false;                              // esp_ota_end() releases it in any case
    // Reads the image back from flash: format, board and the checksum inside it
    return errorCode(esp_ota_end(handle_));
  }

  uint32_t written() const { return written_; }

 private:
  static const char *errorCode(esp_err_t result) {
    if (result == ESP_ERR_OTA_VALIDATE_FAILED) return "image_invalid";
    return result == ESP_OK ? nullptr : "flash_failed";
  }

  mbedtls_sha256_context sha_;
  esp_ota_handle_t handle_ = 0;
  bool open_ = false;
  uint32_t written_ = 0;
};

bool waitForWifi() {
  const uint32_t start = millis();
  while (!network::wifiOk()) {
    if (millis() - start >= WIFI_WAIT_MS) return false;
    vTaskDelay(pdMS_TO_TICKS(200));
  }
  return true;
}

constexpr char kBroken[] = "download_failed";    // the only error worth another attempt

// One connection: fetches everything that is still missing. Returns nullptr when all is there.
const char *transfer(const std::string &url, uint32_t size, uint32_t startedMs, ImageWriter &image,
                     std::vector<uint8_t> &buffer,
                     const std::function<void(uint32_t)> &progress) {
  const uint32_t offset = image.written();
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  HTTPClient http;
  http.setReuse(false);
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  if (!http.begin(client, url.c_str())) return kBroken;
  if (offset > 0) http.addHeader("Range", ("bytes=" + std::to_string(offset) + "-").c_str());
  const int code = http.GET();
  if (code != (offset > 0 ? HTTP_CODE_PARTIAL_CONTENT : HTTP_CODE_OK)) {
    Serial.printf("Update: server answered %d\n", code);
    return kBroken;
  }
  if (http.getSize() < 0) return kBroken;
  if ((uint32_t) http.getSize() != size - offset) return "checksum_mismatch";

  uint32_t lastData = millis();
  while (image.written() < size) {
    if (millis() - startedMs >= DOWNLOAD_LIMIT_MS) return kBroken;
    const int available = client.available();
    if (available <= 0) {
      if (!client.connected() || millis() - lastData >= HTTP_TIMEOUT_MS) return kBroken;
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    const size_t wanted = min({(size_t) available, buffer.size(), (size_t) (size - image.written())});
    const int got = client.read(buffer.data(), wanted);
    if (got <= 0) return kBroken;
    lastData = millis();
    if (const char *error = image.write(buffer.data(), (size_t) got)) return error;
    progress(image.written());
  }
  return nullptr;
}

}  // namespace

const char *downloadFirmware(const std::string &url, const Manifest &manifest,
                             const std::function<void(uint32_t)> &progress,
                             const std::function<void()> &verifying) {
  ImageWriter image;
  if (!image.begin()) return "flash_failed";
  std::vector<uint8_t> buffer(BUFFER_BYTES);

  const uint32_t startedMs = millis();
  for (int attempt = 1;; attempt++) {
    const char *error = waitForWifi()
        ? transfer(url, manifest.size, startedMs, image, buffer, progress)
        : kBroken;
    if (error == nullptr) break;
    if (error != kBroken) return error;
    Serial.printf("Update: connection lost after %lu bytes\n", (unsigned long) image.written());
    if (attempt == ATTEMPTS || millis() - startedMs >= DOWNLOAD_LIMIT_MS) return kBroken;
    vTaskDelay(pdMS_TO_TICKS(RETRY_DELAY_MS));
  }
  verifying();
  return image.finish(manifest.sha256);
}
