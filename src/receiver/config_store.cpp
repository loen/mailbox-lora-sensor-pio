#include "config_store.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_rom_crc.h>
#include <esp_wifi.h>

#include <type_traits>

#include "config_json.h"

using namespace mailbox;

namespace config_store {

namespace {
const char kNamespace[] = "mailbox";
const char kKey[] = "config";       // one JSON document, so an update is all or nothing
const char kMailKey[] = "mail";     // counter * 2 + mail flag, one value for the same reason
const char kUpdateKey[] = "update";
}  // namespace

bool load(DeviceConfig &out) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return false;
  String json = prefs.getString(kKey, "");
  prefs.end();
  return configFromStorage(json.c_str(), out);
}

bool save(const DeviceConfig &config) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  const std::string json = configToStorage(config);
  const bool ok = prefs.putString(kKey, json.c_str()) == json.size();
  prefs.end();
  return ok;
}

void factoryReset() {
  Preferences prefs;
  if (prefs.begin(kNamespace, false)) {
    prefs.clear();
    prefs.end();
  }
  esp_wifi_restore();                 // the provisioning library keeps its own copy of the password
}

void saveMail(const MailState &state) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return;
  prefs.putULong64(kMailKey, (uint64_t) state.count * 2 + (state.mail ? 1 : 0));
  prefs.end();
}

bool loadMail(MailState &out) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return false;
  const bool stored = prefs.isKey(kMailKey);
  const uint64_t value = stored ? prefs.getULong64(kMailKey, 0) : 0;
  prefs.end();
  if (!stored) return false;
  out.count = (uint32_t) (value / 2);
  out.mail = value % 2 != 0;
  return true;
}

void saveUpdate(const std::string &json) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return;
  prefs.putString(kUpdateKey, json.c_str());
  prefs.end();
}

std::string loadUpdate() {
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return "";
  const String json = prefs.isKey(kUpdateKey) ? prefs.getString(kUpdateKey, "") : String();
  prefs.end();
  return json.c_str();
}

std::string newApiToken() {
  std::string token;
  for (int i = 0; i < 4; i++) {
    char part[9];
    snprintf(part, sizeof(part), "%08lx", (unsigned long) esp_random());
    token += part;
  }
  return token;
}

std::string deviceSuffix() {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char text[5];
  snprintf(text, sizeof(text), "%02x%02x", mac[4], mac[5]);
  return text;
}

}  // namespace config_store

// ================= State over a restart =================
namespace {

static_assert(std::is_trivially_copyable<RestartState>::value, "copied byte by byte");

// An update may start a version in which RestartState looks different or is kept at another
// address. Change the number whenever RestartState or MailState changes.
constexpr uint32_t kLayout = 0x4D410002;

struct SavedState {
  uint32_t layout;
  uint32_t checksum;
  uint8_t state[sizeof(RestartState)];
};
RTC_NOINIT_ATTR SavedState saved;              // random after power-on

uint32_t checksum() { return esp_rom_crc32_le(0, saved.state, sizeof(saved.state)); }

}  // namespace

void restartWith(const RestartState &state) {
  memcpy(saved.state, &state, sizeof(state));
  saved.checksum = checksum();
  saved.layout = kLayout;
  Serial.flush();
  esp_restart();
}

bool takeRestartState(RestartState &out) {
  const bool valid = esp_reset_reason() == ESP_RST_SW && saved.layout == kLayout &&
                     saved.checksum == checksum();
  saved.layout = 0;
  if (valid) memcpy(&out, saved.state, sizeof(out));
  return valid;
}
