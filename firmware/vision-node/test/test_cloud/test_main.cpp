// Host tests for cloud JSON handling (status/config/cards), CFG frame packing,
// the SMS alert gate and the FOMO/inductive helpers.
#include <ArduinoJson.h>
#include <string.h>
#include <unity.h>

#include "cloud_logic.h"
#include "sb_messages.h"
#include "sb_protocol.h"

using namespace sb;
using namespace sb::cloud;

void setUp() {}
void tearDown() {}

void test_status_reply() {
  StatusReply r;
  TEST_ASSERT_TRUE(parseStatusReply("{\"config_version\":4,\"cards_version\":9,\"time\":1733800000}", r));
  TEST_ASSERT_EQUAL_UINT32(4, r.configVersion);
  TEST_ASSERT_EQUAL_UINT32(9, r.cardsVersion);
  TEST_ASSERT_EQUAL_UINT32(1733800000u, r.time);
  TEST_ASSERT_FALSE(parseStatusReply("{\"error\":\"bad key\"}", r));
}

void test_status_body() {
  proto::StatMsg s;
  s.fill[0] = 10; s.fill[1] = 20; s.fill[2] = 30; s.fill[3] = 90;
  s.battV = 12.456f; s.loadMa = 401.6f; s.solarMa = 0;
  const std::string b = statusBody("BIN-001", s, -73, "vision-1.0.0", "ei-1179211-v11", 12);
  JsonDocument d;
  TEST_ASSERT_TRUE(deserializeJson(d, b) == DeserializationError::Ok);
  TEST_ASSERT_EQUAL(90, d["fill"][3].as<int>());
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 12.46f, d["batt_v"].as<float>());
  TEST_ASSERT_EQUAL(402, d["load_ma"].as<int>());
  TEST_ASSERT_EQUAL(-73, d["rssi"].as<int>());
  TEST_ASSERT_EQUAL(12, d["backlog"].as<int>());
}

static const char* kConfigJson =
    "{\"version\":3,\"min_conf\":0.75,\"metal_min_conf\":0.6,\"servo_angles\":[0,60,120,180],"
    "\"flap_tilt\":70,\"empty_depths\":[40,41.5,40,38],\"full_pct\":85,\"clear_pct\":20,"
    "\"low_batt_v\":12.3,\"crit_batt_v\":11.6,\"session_s\":60,\"unlock_ms\":5000,"
    "\"admin_sms\":[\"+639171234567\",\"\"],\"collect_mode\":true,\"apn\":\"internet\","
    "\"fomo_threshold\":0.55}";

void test_parse_config_splits_local_and_main() {
  LocalConfig local;
  std::vector<proto::CfgPair> pairs;
  TEST_ASSERT_TRUE(parseConfig(kConfigJson, local, pairs));
  TEST_ASSERT_EQUAL_UINT32(3, local.version);
  TEST_ASSERT_EQUAL_STRING("internet", local.apn.c_str());
  TEST_ASSERT_EQUAL(1, local.smsNumbers.size());  // empty entry dropped
  TEST_ASSERT_TRUE(local.collectMode);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.55f, local.fomoThreshold);
  bool sawAngle3 = false, sawDepth2 = false;
  for (const auto& p : pairs) {
    if (strcmp(p.key, "servo_angle_3") == 0) sawAngle3 = strcmp(p.value, "120") == 0;
    if (strcmp(p.key, "empty_depth_2") == 0) sawDepth2 = strcmp(p.value, "41.50") == 0;
    TEST_ASSERT_TRUE(strcmp(p.key, "apn") != 0);  // S3-only keys never go to main
  }
  TEST_ASSERT_TRUE(sawAngle3);
  TEST_ASSERT_TRUE(sawDepth2);
  TEST_ASSERT_EQUAL(17, pairs.size());
}

void test_cfg_frames_fit_line_limit_and_round_trip() {
  LocalConfig local;
  std::vector<proto::CfgPair> pairs;
  parseConfig(kConfigJson, local, pairs);
  uint32_t seq = 100;
  const auto frames = buildCfgFrames(pairs, seq);
  TEST_ASSERT_GREATER_THAN(1, frames.size());
  size_t total = 0;
  for (const auto& f : frames) {
    TEST_ASSERT_LESS_OR_EQUAL(proto::kMaxLine, f.size());
    proto::Frame fr;
    TEST_ASSERT_EQUAL(proto::ParseError::OK, proto::parseLine(f.c_str(), f.size(), fr));
    proto::CfgPair out[proto::kMaxFields];
    const int n = proto::decodeCfg(fr, out, proto::kMaxFields);
    TEST_ASSERT_GREATER_THAN(0, n);
    total += static_cast<size_t>(n);
  }
  TEST_ASSERT_EQUAL(pairs.size(), total);
  TEST_ASSERT_EQUAL_UINT32(100 + frames.size(), seq);
}

void test_parse_cards() {
  uint32_t v = 0;
  std::vector<proto::CardMsg> cards;
  TEST_ASSERT_TRUE(parseCards(
      "{\"version\":7,\"cards\":[{\"uid\":\"04A1B2C3\",\"user_ref\":\"2021-00123\",\"name\":\"Juan Dela Cruz\","
      "\"role\":\"student\",\"points\":3,\"progress\":4},{\"uid\":\"AABBCCDD\",\"user_ref\":\"admin\","
      "\"name\":\"Ana\",\"role\":\"admin\"},{\"uid\":\"\"}]}",
      v, cards));
  TEST_ASSERT_EQUAL_UINT32(7, v);
  TEST_ASSERT_EQUAL(2, cards.size());
  TEST_ASSERT_EQUAL_STRING("Juan Dela Cruz", cards[0].name);
  TEST_ASSERT_EQUAL(4, cards[0].progress);
  TEST_ASSERT_EQUAL_STRING("admin", cards[1].role);
  TEST_ASSERT_FALSE(parseCards("{\"cards\":[]}", v, cards));
}

void test_alert_gate_one_sms_until_cleared() {
  AlertGate g;
  TEST_ASSERT_TRUE(g.shouldSms("BIN_FULL", "plastic 87%"));
  TEST_ASSERT_FALSE(g.shouldSms("BIN_FULL", "plastic 90%"));  // same compartment
  TEST_ASSERT_TRUE(g.shouldSms("BIN_FULL", "metal 86%"));     // different compartment
  TEST_ASSERT_TRUE(g.shouldSms("LOW_BATT", "12.10V"));
  TEST_ASSERT_FALSE(g.shouldSms("LOW_BATT", "12.00V"));
  TEST_ASSERT_FALSE(g.shouldSms("FAULT", "camera"));          // no SMS for faults
  g.clear("BIN_FULL plastic");
  TEST_ASSERT_TRUE(g.shouldSms("BIN_FULL", "plastic 85%"));
  g.clear("LOW_BATT");
  TEST_ASSERT_TRUE(g.shouldSms("LOW_BATT", "12.20V"));
  TEST_ASSERT_LESS_OR_EQUAL(160, smsText("BIN-001", "BIN_FULL", "plastic 87%").size());
}

void test_summarize_detections() {
  Box boxes[] = {{"plastic", 0.91f, 40, 40, 8, 8},
                 {"plastic", 0.60f, 48, 40, 8, 8},   // neighbouring cell: same object
                 {"paper", 0.40f, 8, 8, 8, 8}};      // below threshold
  Summary s = summarize(boxes, 3, 0.5f, 16);
  TEST_ASSERT_EQUAL_STRING("plastic", s.label);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.91f, s.conf);
  TEST_ASSERT_EQUAL(1, s.objects);
  Box two[] = {{"metal", 0.8f, 8, 8, 8, 8}, {"paper", 0.7f, 72, 72, 8, 8}};
  s = summarize(two, 2, 0.5f, 16);
  TEST_ASSERT_EQUAL(2, s.objects);
  TEST_ASSERT_EQUAL_STRING("metal", s.label);
  s = summarize(nullptr, 0, 0.5f, 16);
  TEST_ASSERT_EQUAL_STRING("none", s.label);
  TEST_ASSERT_EQUAL(0, s.objects);
  // threshold is strict: value must be > 0.5
  Box edge[] = {{"paper", 0.5f, 0, 0, 8, 8}};
  TEST_ASSERT_EQUAL(0, summarize(edge, 1, 0.5f, 16).objects);
}

void test_inductive_majority() {
  const int metal[] = {0, 0, 1, 0, 1};
  const int none[] = {1, 1, 0, 1, 1};
  TEST_ASSERT_TRUE(majorityLow(metal, 5));
  TEST_ASSERT_FALSE(majorityLow(none, 5));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_status_reply);
  RUN_TEST(test_status_body);
  RUN_TEST(test_parse_config_splits_local_and_main);
  RUN_TEST(test_cfg_frames_fit_line_limit_and_round_trip);
  RUN_TEST(test_parse_cards);
  RUN_TEST(test_alert_gate_one_sms_until_cleared);
  RUN_TEST(test_summarize_detections);
  RUN_TEST(test_inductive_majority);
  return UNITY_END();
}
