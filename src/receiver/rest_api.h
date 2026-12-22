// REST API on the local network: the app reads the state and changes the settings while the
// receiver works normally. Described in docs/provisioning.md.
#pragma once

#include <string>

#include "device_config.h"

class RestBackend {
 public:
  virtual ~RestBackend() = default;
  virtual const mailbox::DeviceConfig &config() = 0;
  virtual std::string statusJson() = 0;
  virtual bool wifiChangeInProgress() = 0;
  // Takes over new, already validated settings. Returns false when they could not be saved.
  virtual bool apply(const mailbox::DeviceConfig &updated) = 0;
};

namespace rest_api {

constexpr uint16_t kPort = 80;

void begin(RestBackend &backend);   // once, when the network is up
void poll();                        // call often, from the task that owns the backend

}  // namespace rest_api
