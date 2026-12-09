// Host tests for the main-controller state machine, card cache and config.
#include <string.h>
#include <unity.h>

#include <string>
#include <vector>

#include "bin_config.h"
#include "card_cache.h"
#include "controller.h"

using namespace sb;

void setUp() {}
void tearDown() {}

// ---- recording fake -------------------------------------------------------------
struct FakeIo : ControllerIo {
  uint32_t now = 1733800000;
  std::vector<std::string> lines;  // last LCD contents
  std::vector<proto::EvtMsg> evts;
  std::vector<proto::LockMsg> locks;
  std::vector<proto::TapMsg> taps;
  std::vector<std::string> alerts;
  std::vector<uint8_t> sorts;
  std::vector<int> remeasured;
  int captures = 0;
  uint32_t unlockedMs = 0;
  int unlocks = 0;
  Rgb colour = Rgb::OFF;
  bool fullLeds[4] = {};
  bool backlightOn = true, dim = false;
  int errorBeeps = 0;

  uint32_t unixTime() override { return now; }
  void lcd(const char* a, const char* b, const char* c, const char* d) override {
    lines = {a, b, c, d};
  }
  void backlight(bool on, bool d) override { backlightOn = on; dim = d; }
  void rgb(Rgb c) override { colour = c; }
  void fullLed(uint8_t i, bool on) override { fullLeds[i] = on; }
  void beep(Beep b) override { if (b == Beep::ERROR) errorBeeps++; }
  void requestCapture() override { captures++; }
  void startSort(uint8_t c) override { sorts.push_back(c); }
  void unlock(uint32_t ms) override { unlockedMs = ms; unlocks++; }
  void sendEvt(const proto::EvtMsg& m) override { evts.push_back(m); }
  void sendLock(const proto::LockMsg& m) override { locks.push_back(m); }
  void sendTap(const proto::TapMsg& m) override { taps.push_back(m); }
  void sendAlert(const char* t, const char* d) override { alerts.push_back(std::string(t) + ":" + d); }
  void remeasure(int i) override { remeasured.push_back(i); }

  bool lcdHas(const char* s) const {
    for (const auto& l : lines) if (l.find(s) != std::string::npos) return true;
    return false;
  }
};

static const char* kStudentUid = "04A1B2C3";
static const char* kAdminUid = "AABBCCDD";

static CardCache g_cards;

static void loadCards() {
  CardCache fresh;
  g_cards = fresh;
  CardEntry s;
  proto::copyStr(s.uid, sizeof(s.uid), kStudentUid);
  proto::copyStr(s.name, sizeof(s.name), "Juan");
  proto::copyStr(s.userRef, sizeof(s.userRef), "2021-0001");
  s.role = Role::STUDENT;
  s.points = 2;
  s.progress = 3;
  g_cards.add(s);
  CardEntry a;
  proto::copyStr(a.uid, sizeof(a.uid), kAdminUid);
  proto::copyStr(a.name, sizeof(a.name), "Admin Ana");
  a.role = Role::ADMIN;
  g_cards.add(a);
}

static proto::DetMsg det(const char* cls, float conf, uint16_t objects, bool inductive) {
  proto::DetMsg d;
  proto::copyStr(d.cls, sizeof(d.cls), cls);
  d.conf = conf;
  d.objects = objects;
  d.inductive = inductive;
  d.inferMs = 100;
  return d;
}

// Runs one full drop: ITEM -> CAP -> DET -> sort done.
static void drop(Controller& c, FakeIo& io, uint32_t& t, const proto::DetMsg& d) {
  c.onItem(t);
  TEST_ASSERT_EQUAL(State::AWAIT_DET, c.state());
  t += 400;
  c.onDet(d, t);
  if (c.state() == State::SORTING) {
    t += 3000;
    c.onSortDone(t);
  }
  (void)io;
}

void test_boot_goes_idle() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  TEST_ASSERT_EQUAL(State::IDLE, c.state());
  TEST_ASSERT_TRUE(io.lcdHas("Tap card"));
  TEST_ASSERT_EQUAL(-1, io.remeasured.back());
}

void test_student_session_and_counted_item() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  uint32_t t = 1000;
  c.begin(t);
  c.onCard("04:a1:b2:c3", t);  // separators/lowercase normalised
  TEST_ASSERT_EQUAL(State::SESSION, c.state());
  TEST_ASSERT_TRUE(io.lcdHas("Hi Juan"));
  TEST_ASSERT_TRUE(io.lcdHas("Progress: 3/5"));
  TEST_ASSERT_EQUAL(0, io.taps.size());

  drop(c, io, t, det("plastic", 0.91f, 1, false));
  TEST_ASSERT_EQUAL(1, io.captures);
  TEST_ASSERT_EQUAL(1, io.sorts.size());
  TEST_ASSERT_EQUAL(1, io.sorts[0]);
  TEST_ASSERT_EQUAL(State::RESULT, c.state());
  TEST_ASSERT_EQUAL(Rgb::BLUE, io.colour);
  TEST_ASSERT_EQUAL(1, io.evts.size());
  TEST_ASSERT_EQUAL_STRING("04A1B2C3", io.evts[0].uid);
  TEST_ASSERT_EQUAL_STRING("plastic", io.evts[0].finalClass);
  TEST_ASSERT_EQUAL(1, io.evts[0].compartment);
  TEST_ASSERT_EQUAL_UINT32(io.now, io.evts[0].ts);
  TEST_ASSERT_EQUAL(0, io.remeasured.back());
  // local tally: progress 3 -> 4
  TEST_ASSERT_EQUAL(4, g_cards.find(kStudentUid)->progress);
  TEST_ASSERT_TRUE(io.lcdHas("Progress: 4/5"));

  // 5th item -> point
  t += 3100;
  c.tick(t);
  TEST_ASSERT_EQUAL(State::SESSION, c.state());
  drop(c, io, t, det("metal", 0.8f, 1, true));
  TEST_ASSERT_EQUAL(Rgb::YELLOW, io.colour);
  TEST_ASSERT_EQUAL(3, g_cards.find(kStudentUid)->points);
  TEST_ASSERT_EQUAL(0, g_cards.find(kStudentUid)->progress);
}

void test_paper_not_counted_locally() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  uint32_t t = 0;
  c.begin(t);
  c.onCard(kStudentUid, t);
  drop(c, io, t, det("paper", 0.9f, 1, false));
  TEST_ASSERT_EQUAL(Rgb::GREEN, io.colour);
  TEST_ASSERT_EQUAL(2, io.sorts[0]);
  TEST_ASSERT_EQUAL(3, g_cards.find(kStudentUid)->progress);
}

void test_session_times_out() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onCard(kStudentUid, 0);
  c.tick(59999);
  TEST_ASSERT_EQUAL(State::SESSION, c.state());
  c.tick(60000);
  TEST_ASSERT_EQUAL(State::IDLE, c.state());
  TEST_ASSERT_FALSE(c.sessionActive());
}

void test_anonymous_drop_without_card() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  uint32_t t = 0;
  c.begin(t);
  drop(c, io, t, det("plastic", 0.95f, 1, false));
  TEST_ASSERT_EQUAL(1, io.evts.size());
  TEST_ASSERT_EQUAL_STRING("-", io.evts[0].uid);
  t += 4000;
  c.tick(t);
  TEST_ASSERT_EQUAL(State::IDLE, c.state());
}

void test_unknown_card_sends_tap_and_still_sorts() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  uint32_t t = 0;
  c.begin(t);
  c.onCard("DEADBEEF", t);
  TEST_ASSERT_EQUAL(State::SESSION, c.state());
  TEST_ASSERT_EQUAL(1, io.taps.size());
  TEST_ASSERT_EQUAL_STRING("DEADBEEF", io.taps[0].uid);
  TEST_ASSERT_TRUE(io.lcdHas("Unregistered"));
  drop(c, io, t, det("plastic", 0.95f, 1, false));
  TEST_ASSERT_EQUAL(1, io.sorts.size());
  TEST_ASSERT_EQUAL_STRING("DEADBEEF", io.evts[0].uid);  // logged with UID for relinking
}

void test_admin_unlocks_for_configured_time() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onCard(kAdminUid, 100);
  TEST_ASSERT_EQUAL(State::ADMIN_UNLOCK, c.state());
  TEST_ASSERT_EQUAL(1, io.unlocks);
  TEST_ASSERT_EQUAL_UINT32(5000, io.unlockedMs);
  TEST_ASSERT_EQUAL(1, io.locks.size());
  TEST_ASSERT_EQUAL_STRING("UNLOCK", io.locks[0].action);
  TEST_ASSERT_EQUAL_STRING(kAdminUid, io.locks[0].uid);
  c.tick(5099);
  TEST_ASSERT_EQUAL(State::ADMIN_UNLOCK, c.state());
  c.tick(5100);
  TEST_ASSERT_EQUAL(State::IDLE, c.state());
  TEST_ASSERT_EQUAL(-1, io.remeasured.back());
}

void test_unlock_ms_is_hard_capped_by_config() {
  BinConfig b;
  TEST_ASSERT_FALSE(b.apply("unlock_ms", "9000"));
  TEST_ASSERT_EQUAL_UINT32(5000, b.unlockMs);
  TEST_ASSERT_TRUE(b.apply("unlock_ms", "3000"));
  TEST_ASSERT_EQUAL_UINT32(3000, b.unlockMs);
}

void test_student_second_tap_is_denied_never_unlocks() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onCard(kStudentUid, 0);
  c.onCard(kStudentUid, 500);  // held on reader: ignored (repeat window)
  TEST_ASSERT_EQUAL(0, io.locks.size());
  c.onCard(kStudentUid, 3000);  // deliberate second tap -> unlock request
  TEST_ASSERT_EQUAL(0, io.unlocks);
  TEST_ASSERT_EQUAL(1, io.locks.size());
  TEST_ASSERT_EQUAL_STRING("DENIED", io.locks[0].action);
  TEST_ASSERT_TRUE(io.lcdHas("Admins only"));
  c.tick(3000 + cfg::kMessageShowMs);
  TEST_ASSERT_EQUAL(State::SESSION, c.state());
}

void test_card_ignored_while_sorting() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onItem(0);
  c.onDet(det("paper", 0.9f, 1, false), 100);
  TEST_ASSERT_EQUAL(State::SORTING, c.state());
  c.onCard(kAdminUid, 200);  // solenoid must never fire while servos move
  TEST_ASSERT_EQUAL(0, io.unlocks);
  TEST_ASSERT_EQUAL(State::SORTING, c.state());
}

void test_multiple_objects_rejected_no_tilt() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  uint32_t t = 0;
  c.begin(t);
  c.onCard(kStudentUid, t);
  drop(c, io, t, det("plastic", 0.95f, 2, false));
  TEST_ASSERT_EQUAL(0, io.sorts.size());
  TEST_ASSERT_TRUE(io.lcdHas("One item at a time"));
  TEST_ASSERT_EQUAL(1, io.evts.size());
  TEST_ASSERT_EQUAL(0, io.evts[0].compartment);
  TEST_ASSERT_EQUAL_STRING("unknown", io.evts[0].finalClass);
  TEST_ASSERT_EQUAL(3, g_cards.find(kStudentUid)->progress);  // not counted
}

void test_det_timeout_treated_as_unknown() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onItem(0);
  c.tick(2999);
  TEST_ASSERT_EQUAL(State::AWAIT_DET, c.state());
  c.tick(3000);
  TEST_ASSERT_EQUAL(State::SORTING, c.state());
  TEST_ASSERT_EQUAL(4, io.sorts[0]);  // unknown compartment
  c.onDet(det("plastic", 0.99f, 1, false), 3100);  // late DET is ignored
  TEST_ASSERT_EQUAL(1, io.sorts.size());
  c.onSortDone(5000);
  TEST_ASSERT_EQUAL_STRING("none", io.evts[0].fomoClass);
  TEST_ASSERT_EQUAL_STRING("unknown", io.evts[0].finalClass);
}

void test_full_compartment_blocks_sorting_and_alerts() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  uint32_t t = 0;
  c.begin(t);
  c.onFill(0, 90, t);
  TEST_ASSERT_TRUE(c.compartmentFull(0));
  TEST_ASSERT_TRUE(io.fullLeds[0]);
  TEST_ASSERT_EQUAL_STRING("BIN_FULL:plastic 90%", io.alerts.back().c_str());
  c.onCard(kStudentUid, t);
  drop(c, io, t, det("plastic", 0.95f, 1, false));
  TEST_ASSERT_EQUAL(0, io.sorts.size());
  TEST_ASSERT_EQUAL(State::BIN_FULL, c.state());
  TEST_ASSERT_TRUE(io.lcdHas("Plastic bin full"));
  TEST_ASSERT_EQUAL(0, io.evts.back().compartment);
  // another class still sorts
  t += 4000;
  c.tick(t);
  drop(c, io, t, det("paper", 0.95f, 1, false));
  TEST_ASSERT_EQUAL(1, io.sorts.size());
}

void test_full_clears_only_after_admin_unlock_and_low_reading() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onFill(2, 88, 0);
  c.onFill(2, 10, 100);  // no unlock yet
  TEST_ASSERT_TRUE(c.compartmentFull(2));
  c.onCard(kAdminUid, 200);
  c.tick(6000);
  c.onFill(2, 10, 6100);
  TEST_ASSERT_FALSE(c.compartmentFull(2));
  TEST_ASSERT_FALSE(io.fullLeds[2]);
  TEST_ASSERT_EQUAL_STRING("CLEAR:BIN_FULL metal", io.alerts.back().c_str());
}

void test_camera_fault_refuses_items() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onCameraHealth(true, 0);
  TEST_ASSERT_EQUAL(State::FAULT, c.state());
  TEST_ASSERT_EQUAL_STRING("FAULT:camera not responding", io.alerts.back().c_str());
  c.onItem(10);
  TEST_ASSERT_EQUAL(0, io.captures);
  TEST_ASSERT_EQUAL(1, io.errorBeeps);
  // admin can still unlock
  c.onCard(kAdminUid, 20);
  TEST_ASSERT_EQUAL(1, io.unlocks);
  c.tick(6000);
  c.onCameraHealth(false, 6000);
  TEST_ASSERT_EQUAL(State::IDLE, c.state());
}

void test_low_battery_alert_and_critical_pause() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onBattery(12.2f, 0);
  TEST_ASSERT_TRUE(c.lowPower());
  TEST_ASSERT_TRUE(io.dim);
  TEST_ASSERT_EQUAL_STRING("LOW_BATT:12.20V", io.alerts.back().c_str());
  c.onItem(10);  // still accepts items while merely low
  TEST_ASSERT_EQUAL(1, io.captures);
  c.tick(3010);  // timeout -> sorting
  c.onSortDone(4000);
  c.tick(8000);
  c.onBattery(11.5f, 8000);
  TEST_ASSERT_EQUAL(State::LOW_POWER, c.state());
  c.onItem(8100);
  TEST_ASSERT_EQUAL(1, io.captures);
  c.onBattery(12.0f, 9000);  // above critical + hysteresis
  TEST_ASSERT_EQUAL(State::IDLE, c.state());
  c.onBattery(12.6f, 9500);  // above low + hysteresis
  TEST_ASSERT_FALSE(c.lowPower());
  TEST_ASSERT_EQUAL_STRING("CLEAR:LOW_BATT", io.alerts.back().c_str());
}

void test_backlight_timeout() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  c.begin(0);
  c.onCard(kStudentUid, 0);
  c.tick(60000);
  TEST_ASSERT_EQUAL(State::IDLE, c.state());
  c.tick(60000 + 1);
  TEST_ASSERT_TRUE(io.backlightOn);
  c.tick(90001);
  TEST_ASSERT_FALSE(io.backlightOn);
  c.onCard(kStudentUid, 95000);
  TEST_ASSERT_TRUE(io.backlightOn);
}

// ---- card cache -------------------------------------------------------------------------
void test_card_cache_atomic_swap() {
  CardCache cc;
  proto::CardMsg m;
  proto::copyStr(m.uid, sizeof(m.uid), "0102");
  proto::copyStr(m.name, sizeof(m.name), "A");
  proto::copyStr(m.role, sizeof(m.role), "student");
  cc.beginUpdate(3, 2);
  cc.stage(m);
  TEST_ASSERT_EQUAL(0, cc.size());               // not visible until commit
  TEST_ASSERT_FALSE(cc.commit(3, 2));            // count mismatch -> rejected
  TEST_ASSERT_EQUAL(0, cc.size());
  cc.beginUpdate(4, 2);
  cc.stage(m);
  proto::copyStr(m.uid, sizeof(m.uid), "0a0b");
  proto::copyStr(m.role, sizeof(m.role), "admin");
  cc.stage(m);
  TEST_ASSERT_TRUE(cc.commit(4, 2));
  TEST_ASSERT_EQUAL(2, cc.size());
  TEST_ASSERT_EQUAL_UINT32(4, cc.version());
  TEST_ASSERT_NOT_NULL(cc.find("0A0B"));
  TEST_ASSERT_EQUAL(Role::ADMIN, cc.find("0a:0b")->role);
  TEST_ASSERT_NULL(cc.find("FFFF"));
}

void test_card_cache_persistence_round_trip() {
  CardCache a;
  proto::CardMsg m;
  a.beginUpdate(9, 1);
  proto::copyStr(m.uid, sizeof(m.uid), "04A1");
  proto::copyStr(m.userRef, sizeof(m.userRef), "2021-1");
  proto::copyStr(m.name, sizeof(m.name), "Maria");
  proto::copyStr(m.role, sizeof(m.role), "student");
  m.points = 7;
  m.progress = 2;
  a.stage(m);
  TEST_ASSERT_TRUE(a.commit(9, 1));
  static char buf[4096];
  TEST_ASSERT_GREATER_THAN(0, a.serialize(buf, sizeof(buf)));
  CardCache b;
  TEST_ASSERT_TRUE(b.deserialize(buf));
  TEST_ASSERT_EQUAL_UINT32(9, b.version());
  const CardEntry* e = b.find("04A1");
  TEST_ASSERT_NOT_NULL(e);
  TEST_ASSERT_EQUAL_STRING("Maria", e->name);
  TEST_ASSERT_EQUAL_UINT32(7, e->points);
  TEST_ASSERT_EQUAL(2, e->progress);
  TEST_ASSERT_FALSE(b.deserialize("garbage"));
}

// ---- config -----------------------------------------------------------------------------
void test_config_apply_and_round_trip() {
  BinConfig c;
  TEST_ASSERT_TRUE(c.apply("min_conf", "0.75"));
  TEST_ASSERT_TRUE(c.apply("servo_angle_3", "125"));
  TEST_ASSERT_TRUE(c.apply("empty_depth_1", "38.5"));
  TEST_ASSERT_TRUE(c.apply("session_s", "90"));
  TEST_ASSERT_FALSE(c.apply("servo_angle_5", "10"));
  TEST_ASSERT_FALSE(c.apply("servo_angle_1", "200"));
  TEST_ASSERT_FALSE(c.apply("min_conf", "1.5"));
  TEST_ASSERT_FALSE(c.apply("nope", "1"));
  TEST_ASSERT_FALSE(c.apply("full_pct", "abc"));
  char buf[1024];
  c.serialize(buf, sizeof(buf));
  BinConfig d;
  TEST_ASSERT_GREATER_THAN(20, d.deserialize(buf));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.75f, d.minConf);
  TEST_ASSERT_EQUAL(125, d.servoAngle[2]);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 38.5f, d.emptyDepthCm[0]);
  TEST_ASSERT_EQUAL_UINT32(90000, d.sessionMs);
}

void test_config_changes_fusion_threshold() {
  loadCards();
  FakeIo io;
  Controller c(io, g_cards);
  BinConfig b;
  b.apply("min_conf", "0.95");
  c.setConfig(b);
  uint32_t t = 0;
  c.begin(t);
  drop(c, io, t, det("plastic", 0.9f, 1, false));
  TEST_ASSERT_EQUAL(4, io.sorts[0]);  // below the cloud-tuned threshold -> unknown
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_boot_goes_idle);
  RUN_TEST(test_student_session_and_counted_item);
  RUN_TEST(test_paper_not_counted_locally);
  RUN_TEST(test_session_times_out);
  RUN_TEST(test_anonymous_drop_without_card);
  RUN_TEST(test_unknown_card_sends_tap_and_still_sorts);
  RUN_TEST(test_admin_unlocks_for_configured_time);
  RUN_TEST(test_unlock_ms_is_hard_capped_by_config);
  RUN_TEST(test_student_second_tap_is_denied_never_unlocks);
  RUN_TEST(test_card_ignored_while_sorting);
  RUN_TEST(test_multiple_objects_rejected_no_tilt);
  RUN_TEST(test_det_timeout_treated_as_unknown);
  RUN_TEST(test_full_compartment_blocks_sorting_and_alerts);
  RUN_TEST(test_full_clears_only_after_admin_unlock_and_low_reading);
  RUN_TEST(test_camera_fault_refuses_items);
  RUN_TEST(test_low_battery_alert_and_critical_pause);
  RUN_TEST(test_backlight_timeout);
  RUN_TEST(test_card_cache_atomic_swap);
  RUN_TEST(test_card_cache_persistence_round_trip);
  RUN_TEST(test_config_apply_and_round_trip);
  RUN_TEST(test_config_changes_fusion_threshold);
  return UNITY_END();
}
