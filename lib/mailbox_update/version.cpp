#include "version.h"

#include <tuple>

namespace mailbox {

bool parseVersion(const std::string &text, Version &out) {
  uint16_t parts[3];
  size_t pos = 0;
  for (int i = 0; i < 3; i++) {
    if (i > 0 && (pos >= text.size() || text[pos++] != '.')) return false;
    const size_t start = pos;
    uint32_t value = 0;
    while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
      value = value * 10 + (uint32_t) (text[pos++] - '0');
      if (value > UINT16_MAX) return false;
    }
    const size_t digits = pos - start;
    if (digits == 0 || (digits > 1 && text[start] == '0')) return false;
    parts[i] = (uint16_t) value;
  }
  if (pos != text.size()) return false;
  out.major = parts[0];
  out.minor = parts[1];
  out.patch = parts[2];
  return true;
}

bool operator<(const Version &a, const Version &b) {
  return std::tie(a.major, a.minor, a.patch) < std::tie(b.major, b.minor, b.patch);
}

}  // namespace mailbox
