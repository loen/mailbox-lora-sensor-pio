#include <string>

#include <unity.h>

#include "update_status.h"

using namespace mailbox;

void setUp() {}
void tearDown() {}

namespace {

void assertJson(const char *expected, const UpdateStatus &s) {
  TEST_ASSERT_EQUAL_STRING(expected, updateToJson(s, "1.1.0").c_str());
}

void assertRefused(const char *code, const char *field, const char *json,
                   const char *installed = "1.1.0") {
  std::string target = "untouched";
  const ConfigError e = parseUpdateRequest(json, installed, target);
  TEST_ASSERT_TRUE_MESSAGE((bool) e, json);
  TEST_ASSERT_EQUAL_STRING(code, e.code);
  TEST_ASSERT_EQUAL_STRING(field, e.field);
  TEST_ASSERT_EQUAL_STRING("untouched", target.c_str());
}

UpdateStatus stored(const UpdateStatus &s) {
  UpdateStatus out;
  TEST_ASSERT_TRUE(updateFromStorage(updateToStorage(s), out));
  return out;
}

// An update to 1.2.0 that was stored when the new version was about to be started.
UpdateStatus restartingTo120() {
  UpdateStatus s;
  s.start("1.2.0");
  s.state = UpdateState::WaitingRestart;
  s.restarting = true;
  return stored(s);
}

StartedImage image(const char *version, bool onTrial, bool otherRejected) {
  StartedImage i;
  i.version = version;
  i.onTrial = onTrial;
  i.otherRejected = otherRejected;
  return i;
}

void assertResult(const char *error, const UpdateStatus &s) {
  TEST_ASSERT_FALSE(s.inProgress());
  TEST_ASSERT_FALSE(s.restarting);
  TEST_ASSERT_EQUAL_UINT32(500, s.resultId);
  TEST_ASSERT_EQUAL_STRING("1.2.0", s.resultTarget.c_str());
  TEST_ASSERT_EQUAL_STRING(error, s.resultError.c_str());
}

}  // namespace

void test_idle() {
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"idle\"}", UpdateStatus());
  TEST_ASSERT_EQUAL_STRING("{\"version\":1,\"installed\":\"\",\"state\":\"idle\"}",
                           updateToJson(UpdateStatus(), "").c_str());
}

void test_progress() {
  UpdateStatus s;
  s.start("1.2.0");
  TEST_ASSERT_TRUE(s.inProgress());
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"checking\",\"target\":\"1.2.0\","
             "\"automatic\":false}", s);
  s.state = UpdateState::Downloading;
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"downloading\","
             "\"target\":\"1.2.0\",\"automatic\":false,\"percent\":0}", s);
  s.totalBytes = 3932160;                       // times 100 does not fit in 32 bits
  s.doneBytes = 3932159;
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"downloading\","
             "\"target\":\"1.2.0\",\"automatic\":false,\"percent\":99}", s);
  s.state = UpdateState::Verifying;
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"verifying\","
             "\"target\":\"1.2.0\",\"automatic\":false}", s);
  s.state = UpdateState::WaitingRestart;
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"waiting_restart\","
             "\"target\":\"1.2.0\",\"automatic\":false}", s);
  s.state = UpdateState::Confirming;
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"confirming\","
             "\"target\":\"1.2.0\",\"automatic\":false}", s);
  s.succeed(7);
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"idle\",\"last_result\":{\"id\":7,"
             "\"target\":\"1.2.0\",\"result\":\"installed\",\"automatic\":false}}", s);
}

void test_failure_is_reported_until_the_next_one() {
  UpdateStatus s;
  s.start("1.2.0");
  s.fail("download_failed", 77);
  TEST_ASSERT_FALSE(s.inProgress());
  assertJson("{\"version\":1,\"installed\":\"1.1.0\",\"state\":\"idle\",\"last_result\":{\"id\":77,"
             "\"target\":\"1.2.0\",\"result\":\"failed\",\"error\":\"download_failed\","
             "\"automatic\":false}}", s);
  s.start("1.3.0");
  TEST_ASSERT_EQUAL_UINT32(77, s.resultId);
  s.fail("checksum_mismatch", 5);
  TEST_ASSERT_EQUAL_UINT32(78, s.resultId);
  TEST_ASSERT_EQUAL_STRING("1.3.0", s.resultTarget.c_str());
}

void test_result_id_is_never_zero() {
  UpdateStatus s;
  s.fail("flash_failed", 0);
  TEST_ASSERT_EQUAL_UINT32(1, s.resultId);
  s.resultId = UINT32_MAX;
  s.fail("flash_failed", 9);
  TEST_ASSERT_EQUAL_UINT32(1, s.resultId);
}

void test_accepted_request() {
  std::string target;
  TEST_ASSERT_FALSE((bool) parseUpdateRequest("{\"version\":1,\"target\":\"1.10.0\"}", "1.9.0",
                                              target));
  TEST_ASSERT_EQUAL_STRING("1.10.0", target.c_str());
}

void test_refused_requests() {
  assertRefused("invalid_json", "", "");
  assertRefused("invalid_json", "", "[]");
  assertRefused("unsupported_version", "version", "{\"target\":\"1.2.0\"}");
  assertRefused("unsupported_version", "version", "{\"version\":2,\"target\":\"1.2.0\"}");
  assertRefused("required", "target", "{\"version\":1}");
  assertRefused("invalid_type", "target", "{\"version\":1,\"target\":120}");
  assertRefused("invalid_type", "target", "{\"version\":1,\"target\":null}");
  assertRefused("invalid_value", "target", "{\"version\":1,\"target\":\"1.2\"}");
  assertRefused("invalid_value", "target", "{\"version\":1,\"target\":\"1.1.0\"}");
  assertRefused("invalid_value", "target", "{\"version\":1,\"target\":\"1.0.9\"}");
}

void test_development_build_is_never_updated() {
  assertRefused("not_allowed", "target", "{\"version\":1,\"target\":\"1.2.0\"}", "");
}

void test_storage_keeps_the_result() {
  UpdateStatus s;
  TEST_ASSERT_EQUAL_UINT32(0, stored(s).resultId);
  s.start("1.2.0");
  s.fail("image_invalid", UINT32_MAX);
  assertJson(updateToJson(s, "1.1.0").c_str(), stored(s));
  s = stored(s);
  TEST_ASSERT_FALSE(resumeUpdate(s, image("1.1.0", false, true), 500));
  TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, s.resultId);
}

void test_interrupted_update() {
  UpdateStatus s;
  s.start("1.2.0");
  s = stored(s);
  // the slot may still be marked because of an earlier update
  TEST_ASSERT_TRUE(resumeUpdate(s, image("1.1.0", false, true), 500));
  assertResult("interrupted", s);

  s = stored(s);                                // reported once, not after every restart
  TEST_ASSERT_FALSE(resumeUpdate(s, image("1.1.0", false, true), 9));
  assertResult("interrupted", s);
}

void test_reset_just_before_the_new_version_was_chosen() {
  UpdateStatus s = restartingTo120();
  TEST_ASSERT_TRUE(resumeUpdate(s, image("1.1.0", false, false), 500));
  assertResult("interrupted", s);
}

void test_new_version_on_trial() {
  UpdateStatus s = restartingTo120();
  TEST_ASSERT_FALSE(resumeUpdate(s, image("1.2.0", true, false), 500));
  TEST_ASSERT_TRUE(s.state == UpdateState::Confirming);
  TEST_ASSERT_EQUAL_STRING("1.2.0", s.target.c_str());
  s.succeed(500);
  assertResult("", s);
}

void test_trial_without_a_stored_update() {
  UpdateStatus s;
  TEST_ASSERT_FALSE(resumeUpdate(s, image("1.2.0", true, false), 500));
  TEST_ASSERT_TRUE(s.inProgress());
  TEST_ASSERT_EQUAL_STRING("1.2.0", s.target.c_str());
}

void test_old_version_is_back() {
  UpdateStatus s = restartingTo120();
  TEST_ASSERT_TRUE(resumeUpdate(s, image("1.1.0", false, true), 500));
  assertResult("rolled_back", s);
}

void test_reset_between_confirming_and_storing_it() {
  UpdateStatus s = restartingTo120();
  TEST_ASSERT_TRUE(resumeUpdate(s, image("1.2.0", false, false), 500));
  assertResult("", s);
}

void test_unreadable_storage() {
  UpdateStatus s;
  TEST_ASSERT_FALSE(updateFromStorage("", s));
  TEST_ASSERT_FALSE(updateFromStorage("{\"target\":", s));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_idle);
  RUN_TEST(test_progress);
  RUN_TEST(test_failure_is_reported_until_the_next_one);
  RUN_TEST(test_result_id_is_never_zero);
  RUN_TEST(test_accepted_request);
  RUN_TEST(test_refused_requests);
  RUN_TEST(test_development_build_is_never_updated);
  RUN_TEST(test_storage_keeps_the_result);
  RUN_TEST(test_interrupted_update);
  RUN_TEST(test_reset_just_before_the_new_version_was_chosen);
  RUN_TEST(test_new_version_on_trial);
  RUN_TEST(test_trial_without_a_stored_update);
  RUN_TEST(test_old_version_is_back);
  RUN_TEST(test_reset_between_confirming_and_storing_it);
  RUN_TEST(test_unreadable_storage);
  return UNITY_END();
}
