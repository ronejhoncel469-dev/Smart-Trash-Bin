// Host tests for the SD event log + sync index, including the phase-8 check:
// a 24 h offline backlog (500 events) syncs with no duplicates and no gaps,
// even with dropped replies and a reboot in the middle.
#include <ArduinoJson.h>
#include <string.h>
#include <unity.h>

#include <map>
#include <set>
#include <string>

#include "sync_log.h"

using namespace sb;
using namespace sb::sync;

void setUp() {}
void tearDown() {}

static proto::EvtMsg evt(uint32_t ts, const char* cls) {
  proto::EvtMsg e;
  e.ts = ts;
  proto::copyStr(e.uid, sizeof(e.uid), "04A1B2C3");
  proto::copyStr(e.fomoClass, sizeof(e.fomoClass), cls);
  e.conf = 0.876f;
  e.objects = 1;
  proto::copyStr(e.finalClass, sizeof(e.finalClass), cls);
  e.compartment = 1;
  return e;
}

void test_index_round_trip_and_monotonic() {
  SyncIndex a;
  a.acked[0] = 12;
  a.acked[1] = 3;
  a.appended[0] = 15;
  a.scanFrom = 4096;
  SyncIndex b;
  TEST_ASSERT_TRUE(b.parse(a.format().c_str()));
  TEST_ASSERT_EQUAL_UINT32(12, b.acked[0]);
  TEST_ASSERT_EQUAL_UINT32(3, b.acked[1]);
  TEST_ASSERT_EQUAL_UINT32(15, b.appended[0]);
  TEST_ASSERT_EQUAL_UINT32(4096, b.scanFrom);
  b.applyAck(Kind::EVT, 10);  // never goes back
  TEST_ASSERT_EQUAL_UINT32(12, b.acked[0]);
  b.applyAck(Kind::EVT, 20);
  TEST_ASSERT_EQUAL_UINT32(20, b.acked[0]);
  SyncIndex c;
  TEST_ASSERT_FALSE(c.parse("garbage"));
}

void test_record_lines_are_valid_json() {
  const std::string l = evtLine(7, evt(1733800000, "plastic"));
  JsonDocument d;
  TEST_ASSERT_TRUE(deserializeJson(d, l) == DeserializationError::Ok);
  TEST_ASSERT_EQUAL_STRING("evt", d["k"]);
  TEST_ASSERT_EQUAL_UINT32(7, d["seq"].as<uint32_t>());
  TEST_ASSERT_EQUAL_STRING("plastic", d["final_class"]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.88f, d["conf"].as<float>());
  TEST_ASSERT_FALSE(d["inductive"].as<bool>());
  proto::LockMsg lk;
  lk.ts = 5;
  proto::copyStr(lk.uid, sizeof(lk.uid), "AABB");
  proto::copyStr(lk.action, sizeof(lk.action), "DENIED");
  TEST_ASSERT_NOT_NULL(strstr(lockLine(2, lk).c_str(), "\"action\":\"DENIED\""));
}

void test_plan_batches_oldest_first_per_kind() {
  std::string log;
  for (uint32_t s = 1; s <= 25; ++s) log += evtLine(s, evt(1000 + s, "paper")) + "\n";
  proto::LockMsg lk;
  proto::copyStr(lk.uid, sizeof(lk.uid), "AA");
  proto::copyStr(lk.action, sizeof(lk.action), "UNLOCK");
  log += lockLine(1, lk) + "\n";
  StringSource src(log);
  SyncIndex idx;
  Plan p = plan(src, idx, Kind::EVT, 20);
  TEST_ASSERT_EQUAL(20, p.batch.records.size());
  TEST_ASSERT_EQUAL_UINT32(1, p.batch.minSeq);
  TEST_ASSERT_EQUAL_UINT32(20, p.batch.maxSeq);
  TEST_ASSERT_EQUAL_UINT32(25, p.pending[0]);
  TEST_ASSERT_EQUAL_UINT32(1, p.pending[1]);
  TEST_ASSERT_NULL(strstr(p.batch.records[0].c_str(), "\"k\""));  // "k" stripped
  TEST_ASSERT_EQUAL_UINT32(0, p.newScanFrom);
  idx.applyAck(Kind::EVT, 20);
  idx.scanFrom = p.newScanFrom;
  p = plan(src, idx, Kind::EVT, 20);
  TEST_ASSERT_EQUAL(5, p.batch.records.size());
  TEST_ASSERT_EQUAL_UINT32(21, p.batch.minSeq);
  Plan pl = plan(src, idx, Kind::LOCK, 20);
  TEST_ASSERT_EQUAL(1, pl.batch.records.size());
  const std::string body = lockBody("BIN-001", pl.batch);
  TEST_ASSERT_NOT_NULL(strstr(body.c_str(), "\"device_id\":\"BIN-001\""));
}

void test_plan_skips_corrupt_lines_and_moves_scan_offset() {
  std::string log = evtLine(1, evt(1, "metal")) + "\n" + "{\"k\":\"evt\",\"seq\":2,\"ts\"" + "\n" +
                    evtLine(3, evt(3, "metal")) + "\n";
  StringSource src(log);
  SyncIndex idx;
  idx.applyAck(Kind::EVT, 1);
  Plan p = plan(src, idx, Kind::EVT, 20);
  TEST_ASSERT_EQUAL(1, p.batch.records.size());  // torn line 2 skipped
  TEST_ASSERT_EQUAL_UINT32(3, p.batch.minSeq);
  const size_t third = log.find(evtLine(3, evt(3, "metal")));
  TEST_ASSERT_EQUAL_UINT32(third, p.newScanFrom);
}

void test_parse_acked_seq() {
  uint32_t a = 0;
  TEST_ASSERT_TRUE(parseAckedSeq("{\"acked_seq\":57}", a));
  TEST_ASSERT_EQUAL_UINT32(57, a);
  TEST_ASSERT_FALSE(parseAckedSeq("{\"error\":\"unauthorized\"}", a));
  TEST_ASSERT_FALSE(parseAckedSeq("not json", a));
}

void test_tap_body() {
  proto::TapMsg t;
  t.ts = 9;
  proto::copyStr(t.uid, sizeof(t.uid), "DEADBEEF");
  const std::string b = tapBody("BIN-001", tapLine(4, t));
  JsonDocument d;
  deserializeJson(d, b);
  TEST_ASSERT_EQUAL_UINT32(4, d["seq"].as<uint32_t>());
  TEST_ASSERT_EQUAL_STRING("DEADBEEF", d["uid"]);
  TEST_ASSERT_EQUAL_STRING("BIN-001", d["device_id"]);
}

// ---- fake server implementing the API's acked_seq rule ---------------------------------------
struct FakeServer {
  std::map<uint32_t, std::string> rows;  // UNIQUE(device_id, seq)
  uint32_t inserts = 0, duplicates = 0;
  uint32_t ingest(const std::string& body) {
    JsonDocument d;
    deserializeJson(d, body);
    uint32_t minSeq = UINT32_MAX;
    for (JsonObject e : d["events"].as<JsonArray>()) {
      const uint32_t s = e["seq"];
      if (s < minSeq) minSeq = s;
      if (rows.count(s)) duplicates++;
      else {
        rows[s] = e["final_class"].as<std::string>();
        inserts++;
      }
    }
    uint32_t acked = minSeq;
    while (rows.count(acked + 1)) acked++;
    return acked;
  }
};

void test_offline_backlog_500_events_syncs_without_dupes_or_gaps() {
  // 24 h offline: 500 events (plus some locks/taps interleaved) pile up on the SD.
  std::string log;
  SyncIndex idx;
  for (uint32_t s = 1; s <= 500; ++s) {
    log += evtLine(s, evt(1733800000 + s * 170, (s % 3) ? "plastic" : "paper")) + "\n";
    idx.appended[0] = s;
    if (s % 50 == 0) {
      proto::TapMsg t;
      t.ts = s;
      proto::copyStr(t.uid, sizeof(t.uid), "CAFE");
      log += tapLine(s / 50, t) + "\n";
    }
  }
  FakeServer server;
  StringSource src(log);
  int requests = 0, dropped = 0;
  bool rebooted = false;
  for (int guard = 0; guard < 200; ++guard) {
    Plan p = plan(src, idx, Kind::EVT, 20);
    idx.scanFrom = p.newScanFrom;
    if (p.batch.records.empty()) break;
    TEST_ASSERT_LESS_OR_EQUAL(20, p.batch.records.size());
    const uint32_t acked = server.ingest(eventsBody("BIN-001", p.batch));
    ++requests;
    // every 7th reply is lost on the way back (modem timeout): device retries
    if (requests % 7 == 0) {
      ++dropped;
      continue;
    }
    idx.applyAck(Kind::EVT, acked);
    // power cut halfway: reload the index from its saved text
    if (!rebooted && idx.acked[0] >= 250) {
      SyncIndex reloaded;
      TEST_ASSERT_TRUE(reloaded.parse(idx.format().c_str()));
      idx = reloaded;
      rebooted = true;
    }
  }
  TEST_ASSERT_TRUE(rebooted);
  TEST_ASSERT_GREATER_THAN(0, dropped);
  TEST_ASSERT_EQUAL_UINT32(500, server.rows.size());  // no gaps
  TEST_ASSERT_EQUAL_UINT32(500, server.inserts);      // each stored exactly once
  TEST_ASSERT_GREATER_THAN(0, server.duplicates);     // retries were deduped by the server
  TEST_ASSERT_EQUAL_UINT32(500, idx.acked[0]);
  for (uint32_t s = 1; s <= 500; ++s) TEST_ASSERT_EQUAL(1, server.rows.count(s));
  // taps are still pending, untouched by the event sync
  Plan t = plan(src, idx, Kind::TAP, 20);
  TEST_ASSERT_EQUAL(10, t.batch.records.size());
}

void test_device_side_gap_does_not_stall_sync() {
  // seq 3 never reached the SD (e.g. lost before an old firmware fix)
  std::string log = evtLine(1, evt(1, "metal")) + "\n" + evtLine(2, evt(2, "metal")) + "\n" +
                    evtLine(4, evt(4, "metal")) + "\n" + evtLine(5, evt(5, "metal")) + "\n";
  FakeServer server;
  StringSource src(log);
  SyncIndex idx;
  for (int i = 0; i < 5; ++i) {
    Plan p = plan(src, idx, Kind::EVT, 20);
    if (p.batch.records.empty()) break;
    idx.applyAck(Kind::EVT, server.ingest(eventsBody("BIN-001", p.batch)));
  }
  TEST_ASSERT_EQUAL_UINT32(5, idx.acked[0]);
  TEST_ASSERT_EQUAL_UINT32(4, server.rows.size());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_index_round_trip_and_monotonic);
  RUN_TEST(test_record_lines_are_valid_json);
  RUN_TEST(test_plan_batches_oldest_first_per_kind);
  RUN_TEST(test_plan_skips_corrupt_lines_and_moves_scan_offset);
  RUN_TEST(test_parse_acked_seq);
  RUN_TEST(test_tap_body);
  RUN_TEST(test_offline_backlog_500_events_syncs_without_dupes_or_gaps);
  RUN_TEST(test_device_side_gap_does_not_stall_sync);
  return UNITY_END();
}
