// Settings in flash (NVS), and what has to survive the restart between the working modes.
#pragma once

#include <string>

#include "device_config.h"
#include "mail_tracker.h"

namespace config_store {

bool load(mailbox::DeviceConfig &out);         // false when nothing usable is stored
bool save(const mailbox::DeviceConfig &config);
void factoryReset();

// The mail flag and the opening counter, kept over a reset or a power cut.
void saveMail(const mailbox::MailState &state);
bool loadMail(mailbox::MailState &out);        // false when nothing is stored

// Result and progress of firmware updates, see update_status.h. Empty when nothing is stored.
void saveUpdate(const std::string &json);
std::string loadUpdate();

// Random secret for the REST API. The radio must be on: it feeds the random generator.
std::string newApiToken();

// "3f2a" – the end of the MAC address, tells apart several devices.
std::string deviceSuffix();

}  // namespace config_store

// Kept in RTC memory over a software restart, so changing the settings does not lose the mail.
struct RestartState {
  mailbox::MailState mail;
  uint32_t mailAgeMs;      // how long ago the flap was opened
  bool mailTimeKnown;
  bool setupRequested;
};

[[noreturn]] void restartWith(const RestartState &state);
bool takeRestartState(RestartState &out);      // false after power-on, reset or a crash
