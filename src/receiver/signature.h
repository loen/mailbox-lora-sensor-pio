#pragma once

#include <string>

// Whether `signature` (base64) over `text` was made with the private key belonging to
// keys/firmware_signing.pub.pem, which is compiled into the firmware. Takes about 0.4 s.
bool signatureValid(const std::string &text, const std::string &signature);
