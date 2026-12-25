#include <string>

#include <unity.h>

#include "manifest.h"
#include "version.h"

using namespace mailbox;

void setUp() {}
void tearDown() {}

namespace {

const std::string kSha = "76bf0948dd89e41ce66d49cb019cf9ac233a9a5440c96e5d919520efb630b4de";
const std::string kValid =
    "{\"format\":1,\"latestVersion\":\"1.2.0\",\"criticalBelow\":\"1.1.3\","
    "\"file\":\"1.2.0/firmware.bin\",\"size\":14,\"sha256\":\"" + kSha + "\","
    "\"signature\":\"MEUCIQ==\",\"notes\":{\"en\":\"x\"},\"later\":[1]}";

Version version(const char *text) {
  Version v;
  TEST_ASSERT_TRUE_MESSAGE(parseVersion(text, v), text);
  return v;
}

void assertNoVersion(const std::string &text) {
  Version v;
  TEST_ASSERT_FALSE_MESSAGE(parseVersion(text, v), text.c_str());
}

std::string with(const std::string &from, const std::string &to) {
  std::string json = kValid;
  const size_t at = json.find(from);
  TEST_ASSERT_TRUE_MESSAGE(at != std::string::npos, from.c_str());
  return json.replace(at, from.size(), to);
}

Manifest parsed(const std::string &json) {
  Manifest m;
  TEST_ASSERT_TRUE_MESSAGE(parseManifest(json, m), json.c_str());
  return m;
}

// A refused manifest must not leave half of its values behind.
void assertRefused(const std::string &json) {
  Manifest m;
  m.latestVersion = "untouched";
  TEST_ASSERT_FALSE_MESSAGE(parseManifest(json, m), json.c_str());
  TEST_ASSERT_EQUAL_STRING("untouched", m.latestVersion.c_str());
}

}  // namespace

void test_version_numbers() {
  const Version v = version("1.20.65535");
  TEST_ASSERT_EQUAL_UINT16(1, v.major);
  TEST_ASSERT_EQUAL_UINT16(20, v.minor);
  TEST_ASSERT_EQUAL_UINT16(65535, v.patch);
  version("0.0.0");
}

void test_malformed_versions() {
  for (const char *text : {"", "1", "1.2", "1.2.", "1.2.3.", "1.2.3.4", ".1.2", "1..2", "v1.2.3",
                           "01.2.3", "1.00.3", "1.2.65536", "1.2.99999999999", "1.2.-3", "1.2.3 ",
                           " 1.2.3", "1.2.3-rc1"}) {
    assertNoVersion(text);
  }
  assertNoVersion(std::string("1.2.3\0", 6));
}

void test_versions_are_compared_as_numbers() {
  TEST_ASSERT_TRUE(version("1.9.0") < version("1.10.0"));
  TEST_ASSERT_TRUE(version("1.2.3") < version("1.2.4"));
  TEST_ASSERT_TRUE(version("1.65535.65535") < version("2.0.0"));
  TEST_ASSERT_FALSE(version("1.10.0") < version("1.9.9"));
  TEST_ASSERT_FALSE(version("1.2.3") < version("1.2.3"));
}

void test_valid_manifest() {
  const Manifest m = parsed(kValid);
  TEST_ASSERT_EQUAL_STRING("1.2.0", m.latestVersion.c_str());
  TEST_ASSERT_EQUAL_STRING("1.1.3", m.criticalBelow.c_str());
  TEST_ASSERT_EQUAL_STRING("1.2.0/firmware.bin", m.file.c_str());
  TEST_ASSERT_EQUAL_UINT32(14, m.size);
  TEST_ASSERT_EQUAL_STRING(kSha.c_str(), m.sha256.c_str());
  TEST_ASSERT_EQUAL_STRING("MEUCIQ==", m.signature.c_str());
}

// The same bytes as printed by the signing step in release.yml
void test_signed_text() {
  const std::string expected = "lora-smart-home-firmware\n1\nreceiver\n1.2.0\n1.1.3\n"
                               "1.2.0/firmware.bin\n14\n" + kSha + "\n";
  TEST_ASSERT_EQUAL_STRING(expected.c_str(), signedText(parsed(kValid)).c_str());
}

void test_signed_text_without_critical_versions() {
  const std::string expected = "lora-smart-home-firmware\n1\nreceiver\n1.2.0\n\n"
                               "1.2.0/firmware.bin\n14\n" + kSha + "\n";
  const Manifest m = parsed(with("\"criticalBelow\":\"1.1.3\",", ""));
  TEST_ASSERT_EQUAL_STRING(expected.c_str(), signedText(m).c_str());
}

void test_malformed_manifests() {
  assertRefused("");
  assertRefused("[]");
  assertRefused(kValid.substr(0, kValid.size() - 1));
  assertRefused(with("\"format\":1", "\"format\":2"));
  assertRefused(with("\"format\":1,", ""));
  assertRefused(with("\"1.2.0\"", "\"1.2\""));
  assertRefused(with("\"1.2.0\"", "120"));
  assertRefused(with("\"1.1.3\"", "\"\""));
  assertRefused(with("\"1.1.3\"", "null"));
  assertRefused(with("\"1.1.3\"", "\"1.2.1\""));       // above the latest version
  assertRefused(with("14", "0"));
  assertRefused(with("14", "-14"));
  assertRefused(with("14", "\"14\""));
  assertRefused(with("14", "3932161"));                // does not fit in an app slot
  assertRefused(with("76bf", "76BF"));
  assertRefused(with("76bf", "76b"));
  assertRefused(with("MEUCIQ==", ""));
  assertRefused(with("MEUCIQ==", std::string(97, 'A')));
}

void test_file_cannot_point_elsewhere() {
  assertRefused(with("1.2.0/firmware.bin", "1.1.0/firmware.bin"));
  assertRefused(with("1.2.0/firmware.bin", "../1.2.0/firmware.bin"));
  assertRefused(with("1.2.0/firmware.bin", "https://example.com/1.2.0/firmware.bin"));
  assertRefused(with("1.2.0/firmware.bin", ""));
}

void test_limits() {
  parsed(with("14", "3932160"));
  parsed(kValid + std::string(kMaxManifestBytes - kValid.size(), ' '));
  assertRefused(kValid + std::string(kMaxManifestBytes - kValid.size() + 1, ' '));
}

void test_newer_and_critical() {
  const Manifest m = parsed(kValid);
  TEST_ASSERT_TRUE(isNewer(m, version("1.1.9")));
  TEST_ASSERT_FALSE(isNewer(m, version("1.2.0")));
  TEST_ASSERT_FALSE(isNewer(m, version("1.10.0")));
  TEST_ASSERT_TRUE(isCritical(m, version("1.1.2")));
  TEST_ASSERT_FALSE(isCritical(m, version("1.1.3")));
  TEST_ASSERT_FALSE(isCritical(parsed(with("\"criticalBelow\":\"1.1.3\",", "")), version("0.0.1")));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_version_numbers);
  RUN_TEST(test_malformed_versions);
  RUN_TEST(test_versions_are_compared_as_numbers);
  RUN_TEST(test_valid_manifest);
  RUN_TEST(test_signed_text);
  RUN_TEST(test_signed_text_without_critical_versions);
  RUN_TEST(test_malformed_manifests);
  RUN_TEST(test_file_cannot_point_elsewhere);
  RUN_TEST(test_limits);
  RUN_TEST(test_newer_and_critical);
  return UNITY_END();
}
