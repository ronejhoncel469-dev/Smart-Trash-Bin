// Host tests for the persistent EVT/LOCK/TAP outbox (reboot-safe queue).
#include <string.h>
#include <unity.h>

#include "outbox.h"
#include "sb_messages.h"

using namespace sb;
using namespace sb::proto;

void setUp() {}
void tearDown() {}

static void evtLine(char* out, uint32_t seq) {
  EvtMsg e;
  e.ts = 1000 + seq;
  copyStr(e.finalClass, sizeof(e.finalClass), "plastic");
  e.compartment = 1;
  encodeEvt(out, kMaxLine + 1, seq, e);
}

static bool neverInFlight(MsgType, uint32_t, void*) { return false; }
static bool seq1InFlight(MsgType, uint32_t seq, void*) { return seq == 1; }

void test_push_remove_order() {
  static Outbox ob;
  ob.clear();
  char l[kMaxLine + 1];
  for (uint32_t s = 1; s <= 3; ++s) {
    evtLine(l, s);
    ob.push(MsgType::EVT, s, l);
  }
  TEST_ASSERT_EQUAL(3, ob.size());
  TEST_ASSERT_TRUE(ob.remove(MsgType::EVT, 2));
  TEST_ASSERT_FALSE(ob.remove(MsgType::LOCK, 1));  // type must match
  TEST_ASSERT_EQUAL(2, ob.size());
  TEST_ASSERT_EQUAL_UINT32(1, ob.at(0).seq);
  TEST_ASSERT_EQUAL_UINT32(3, ob.at(1).seq);
  // stored without the trailing newline
  TEST_ASSERT_NULL(strchr(ob.at(0).line, '\n'));
}

void test_next_respects_retry_and_in_flight() {
  static Outbox ob;
  ob.clear();
  char l[kMaxLine + 1];
  evtLine(l, 1);
  ob.push(MsgType::EVT, 1, l);
  evtLine(l, 2);
  ob.push(MsgType::EVT, 2, l);
  Outbox::Item* it = ob.next(0, 10000, neverInFlight, nullptr);
  TEST_ASSERT_NOT_NULL(it);
  TEST_ASSERT_EQUAL_UINT32(1, it->seq);  // oldest first
  ob.markTried(it, 0);
  it = ob.next(100, 10000, neverInFlight, nullptr);
  TEST_ASSERT_EQUAL_UINT32(2, it->seq);
  ob.markTried(it, 100);
  TEST_ASSERT_NULL(ob.next(5000, 10000, neverInFlight, nullptr));
  it = ob.next(10000, 10000, neverInFlight, nullptr);
  TEST_ASSERT_EQUAL_UINT32(1, it->seq);  // retried after the back-off
  it = ob.next(20000, 10000, seq1InFlight, nullptr);
  TEST_ASSERT_EQUAL_UINT32(2, it->seq);
}

void test_overflow_drops_oldest() {
  static Outbox ob;
  ob.clear();
  char l[kMaxLine + 1];
  for (uint32_t s = 1; s <= Outbox::kCapacity + 5; ++s) {
    evtLine(l, s);
    ob.push(MsgType::EVT, s, l);
  }
  TEST_ASSERT_EQUAL(Outbox::kCapacity, ob.size());
  TEST_ASSERT_EQUAL_UINT32(5, ob.dropped());
  TEST_ASSERT_EQUAL_UINT32(6, ob.at(0).seq);
}

void test_survives_reboot_round_trip() {
  static Outbox a, b;
  a.clear();
  char l[kMaxLine + 1];
  evtLine(l, 7);
  a.push(MsgType::EVT, 7, l);
  LockMsg lk;
  lk.ts = 5;
  copyStr(lk.uid, sizeof(lk.uid), "AABB");
  copyStr(lk.action, sizeof(lk.action), "UNLOCK");
  encodeLock(l, sizeof(l), 3, lk);
  a.push(MsgType::LOCK, 3, l);
  static char buf[8192];
  TEST_ASSERT_GREATER_THAN(0, a.serialize(buf, sizeof(buf)));
  TEST_ASSERT_EQUAL(2, b.deserialize(buf));
  TEST_ASSERT_EQUAL(MsgType::LOCK, b.at(1).type);
  TEST_ASSERT_EQUAL_STRING(a.at(0).line, b.at(0).line);
}

void test_torn_write_is_skipped() {
  static Outbox a, b;
  a.clear();
  char l[kMaxLine + 1];
  evtLine(l, 1);
  a.push(MsgType::EVT, 1, l);
  evtLine(l, 2);
  a.push(MsgType::EVT, 2, l);
  static char buf[8192];
  size_t n = a.serialize(buf, sizeof(buf));
  buf[n - 10] = '\0';  // power cut while writing the last line
  TEST_ASSERT_EQUAL(1, b.deserialize(buf));
  TEST_ASSERT_EQUAL_UINT32(1, b.at(0).seq);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_push_remove_order);
  RUN_TEST(test_next_respects_retry_and_in_flight);
  RUN_TEST(test_overflow_drops_oldest);
  RUN_TEST(test_survives_reboot_round_trip);
  RUN_TEST(test_torn_write_is_skipped);
  return UNITY_END();
}
