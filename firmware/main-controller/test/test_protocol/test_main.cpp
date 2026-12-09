// Host tests for firmware/shared/protocol (UART framing, codecs, ACK/retry, heartbeat).
#include <string.h>
#include <unity.h>

#include <string>
#include <vector>

#include "sb_link.h"
#include "sb_messages.h"
#include "sb_protocol.h"

using namespace sb::proto;

void setUp() {}
void tearDown() {}

// ---- helpers ------------------------------------------------------------------
static std::vector<std::string> g_frames;
static void collect(const Frame& f, void*) {
  std::string s = typeName(f.type);
  s += "#" + std::to_string(f.seq);
  for (size_t i = 0; i < f.nfields; ++i) s += std::string("|") + f.field(i);
  g_frames.push_back(s);
}

static std::string withChecksum(const std::string& body) {
  char cs[3];
  snprintf(cs, sizeof(cs), "%02X", xorChecksum(body.c_str(), body.size()));
  return "$" + body + "*" + cs + "\n";
}

// ---- checksum / build ---------------------------------------------------------------
void test_checksum_known_value() {
  // 'P'^'I'^'N'^'G'^','^'7' computed by hand
  const char* body = "PING,7";
  uint8_t expect = 0;
  for (const char* p = body; *p; ++p) expect ^= static_cast<uint8_t>(*p);
  TEST_ASSERT_EQUAL_HEX8(expect, xorChecksum(body, strlen(body)));
}

void test_build_simple_frame() {
  char out[kMaxLine + 1];
  const char* f[] = {"plastic", "0.91", "1", "0", "152"};
  size_t n = buildFrame(out, sizeof(out), MsgType::DET, 42, f, 5);
  TEST_ASSERT_GREATER_THAN(0, n);
  TEST_ASSERT_EQUAL_STRING(withChecksum("DET,42,plastic,0.91,1,0,152").c_str(), out);
  TEST_ASSERT_EQUAL('\n', out[n - 1]);
}

void test_build_frame_no_fields() {
  char out[64];
  size_t n = buildFrame(out, sizeof(out), MsgType::PING, 3, nullptr, 0);
  TEST_ASSERT_EQUAL_STRING(withChecksum("PING,3").c_str(), out);
  TEST_ASSERT_EQUAL(strlen(out), n);
}

void test_build_sanitizes_reserved_chars() {
  char out[kMaxLine + 1];
  const char* f[] = {"Dela Cruz, Juan*$"};
  buildFrame(out, sizeof(out), MsgType::ERR, 1, f, 1);
  Frame fr;
  TEST_ASSERT_EQUAL(ParseError::OK, parseLine(out, strlen(out), fr));
  TEST_ASSERT_EQUAL(1, fr.nfields);
  TEST_ASSERT_EQUAL_STRING("Dela Cruz  Juan  ", fr.field(0));
}

void test_build_rejects_overlong() {
  char out[kMaxLine + 50];
  std::string big(kMaxLine, 'x');
  const char* f[] = {big.c_str()};
  TEST_ASSERT_EQUAL(0, buildFrame(out, sizeof(out), MsgType::ERR, 1, f, 1));
}

void test_build_respects_small_buffer() {
  char out[10];
  const char* f[] = {"abcdefghij"};
  TEST_ASSERT_EQUAL(0, buildFrame(out, sizeof(out), MsgType::ERR, 1, f, 1));
}

// ---- parse ---------------------------------------------------------------------------
void test_parse_valid() {
  std::string line = withChecksum("EVT,17,1715000000,04A1B2C3,plastic,0.88,1,0,plastic,1");
  Frame f;
  TEST_ASSERT_EQUAL(ParseError::OK, parseLine(line.c_str(), line.size(), f));
  TEST_ASSERT_EQUAL(MsgType::EVT, f.type);
  TEST_ASSERT_EQUAL_UINT32(17, f.seq);
  TEST_ASSERT_EQUAL(8, f.nfields);
  TEST_ASSERT_EQUAL_STRING("04A1B2C3", f.field(1));
  TEST_ASSERT_EQUAL_STRING("", f.field(99));
}

void test_parse_crlf_and_lowercase_hex() {
  std::string body = "PONG,9";
  char cs[3];
  snprintf(cs, sizeof(cs), "%02x", xorChecksum(body.c_str(), body.size()));
  std::string line = "$" + body + "*" + cs + "\r\n";
  Frame f;
  TEST_ASSERT_EQUAL(ParseError::OK, parseLine(line.c_str(), line.size(), f));
  TEST_ASSERT_EQUAL(MsgType::PONG, f.type);
}

void test_parse_bad_checksum() {
  std::string line = withChecksum("CAP,5");
  line[line.size() - 2] = line[line.size() - 2] == '0' ? '1' : '0';
  Frame f;
  TEST_ASSERT_EQUAL(ParseError::BAD_CHECKSUM, parseLine(line.c_str(), line.size(), f));
}

void test_parse_errors() {
  Frame f;
  TEST_ASSERT_EQUAL(ParseError::EMPTY, parseLine("\r\n", 2, f));
  TEST_ASSERT_EQUAL(ParseError::NO_START, parseLine("CAP,5*00", 8, f));
  TEST_ASSERT_EQUAL(ParseError::NO_CHECKSUM, parseLine("$CAP,5", 6, f));
  TEST_ASSERT_EQUAL(ParseError::NO_CHECKSUM, parseLine("$CAP,5*4", 8, f));
  TEST_ASSERT_EQUAL(ParseError::BAD_HEX, parseLine("$CAP,5*ZZ", 9, f));
  TEST_ASSERT_EQUAL(ParseError::TRAILING_JUNK, parseLine("$CAP,5*4AB", 10, f));
  std::string t = withChecksum("NOPE,5");
  TEST_ASSERT_EQUAL(ParseError::BAD_TYPE, parseLine(t.c_str(), t.size(), f));
  t = withChecksum("CAP");
  TEST_ASSERT_EQUAL(ParseError::BAD_SEQ, parseLine(t.c_str(), t.size(), f));
  t = withChecksum("CAP,x1");
  TEST_ASSERT_EQUAL(ParseError::BAD_SEQ, parseLine(t.c_str(), t.size(), f));
  t = withChecksum("CAP,-1");
  TEST_ASSERT_EQUAL(ParseError::BAD_SEQ, parseLine(t.c_str(), t.size(), f));
  t = withChecksum("CFG,1,a,b,c,d,e,f,g,h,i,j,k,l,m");  // 13 fields
  TEST_ASSERT_EQUAL(ParseError::TOO_MANY_FIELDS, parseLine(t.c_str(), t.size(), f));
  std::string longBody = "ERR,1," + std::string(kMaxLine, 'x');
  t = withChecksum(longBody);
  TEST_ASSERT_EQUAL(ParseError::TOO_LONG, parseLine(t.c_str(), t.size(), f));
}

void test_parse_exactly_max_length() {
  // Build a frame whose wire length (incl. '\n') is exactly kMaxLine.
  std::string body = "ERR,1,";
  const size_t overhead = 1 + 3 + 1;  // '$' + "*CS" + '\n'
  body += std::string(kMaxLine - overhead - body.size(), 'y');
  std::string line = withChecksum(body);
  TEST_ASSERT_EQUAL(kMaxLine, line.size());
  Frame f;
  TEST_ASSERT_EQUAL(ParseError::OK, parseLine(line.c_str(), line.size(), f));
  FrameReader r;
  g_frames.clear();
  r.setCallback(collect, nullptr);
  TEST_ASSERT_EQUAL(1, r.feed(line.c_str(), line.size()));
}

// ---- streaming reader ----------------------------------------------------------------
void test_reader_split_across_reads() {
  FrameReader r;
  g_frames.clear();
  r.setCallback(collect, nullptr);
  std::string line = withChecksum("DET,3,paper,0.75,1,0,140");
  for (size_t i = 0; i < line.size(); ++i) r.feed(line[i]);  // byte by byte
  TEST_ASSERT_EQUAL(1, g_frames.size());
  TEST_ASSERT_EQUAL_STRING("DET#3|paper|0.75|1|0|140", g_frames[0].c_str());
  // and split in two chunks
  r.feed(line.c_str(), 7);
  r.feed(line.c_str() + 7, line.size() - 7);
  TEST_ASSERT_EQUAL(2, g_frames.size());
}

void test_reader_two_frames_in_one_read() {
  FrameReader r;
  g_frames.clear();
  r.setCallback(collect, nullptr);
  std::string both = withChecksum("ITEM,1") + withChecksum("PING,2");
  TEST_ASSERT_EQUAL(2, r.feed(both.c_str(), both.size()));
  TEST_ASSERT_EQUAL_STRING("ITEM#1", g_frames[0].c_str());
  TEST_ASSERT_EQUAL_STRING("PING#2", g_frames[1].c_str());
}

void test_reader_counts_bad_checksum_and_recovers() {
  FrameReader r;
  g_frames.clear();
  r.setCallback(collect, nullptr);
  std::string bad = withChecksum("CAP,5");
  bad[bad.size() - 2] ^= 0x01;
  std::string good = withChecksum("CAP,6");
  std::string all = bad + good;
  r.feed(all.c_str(), all.size());
  TEST_ASSERT_EQUAL(1, r.stats().badChecksum);
  TEST_ASSERT_EQUAL(1, r.stats().ok);
  TEST_ASSERT_EQUAL_STRING("CAP#6", g_frames[0].c_str());
}

void test_reader_truncated_frame() {
  FrameReader r;
  g_frames.clear();
  r.setCallback(collect, nullptr);
  std::string good = withChecksum("ITEM,8");
  std::string all = std::string("$DET,7,pla") + good;  // first frame cut off by a new '$'
  r.feed(all.c_str(), all.size());
  TEST_ASSERT_EQUAL(1, r.stats().truncated);
  TEST_ASSERT_EQUAL(1, g_frames.size());
  TEST_ASSERT_EQUAL_STRING("ITEM#8", g_frames[0].c_str());
}

void test_reader_overlong_is_rejected_and_counted() {
  FrameReader r;
  g_frames.clear();
  r.setCallback(collect, nullptr);
  std::string huge = "$ERR,1," + std::string(kMaxLine * 2, 'z') + "*00\n";
  std::string good = withChecksum("PONG,4");
  r.feed(huge.c_str(), huge.size());
  r.feed(good.c_str(), good.size());
  TEST_ASSERT_EQUAL(1, r.stats().overlong);
  TEST_ASSERT_EQUAL(1, g_frames.size());
  TEST_ASSERT_EQUAL_STRING("PONG#4", g_frames[0].c_str());
}

void test_reader_ignores_noise_between_frames() {
  FrameReader r;
  g_frames.clear();
  r.setCallback(collect, nullptr);
  std::string all = "garbage\r\n\x01\x02" + withChecksum("CAP,1") + "more noise\n";
  r.feed(all.c_str(), all.size());
  TEST_ASSERT_EQUAL(1, g_frames.size());
  TEST_ASSERT_EQUAL(0, r.stats().malformed);
}

void test_reader_counts_malformed() {
  FrameReader r;
  g_frames.clear();
  r.setCallback(collect, nullptr);
  std::string all = "$CAP,5\n" + withChecksum("FOO,1");
  r.feed(all.c_str(), all.size());
  TEST_ASSERT_EQUAL(2, r.stats().malformed);
  TEST_ASSERT_EQUAL(0, g_frames.size());
}

// ---- typed codecs (round trips) --------------------------------------------------------
template <typename Enc, typename Dec>
static void roundTrip(Enc enc, Dec dec) {
  char out[kMaxLine + 1];
  size_t n = enc(out);
  TEST_ASSERT_GREATER_THAN(0, n);
  Frame f;
  TEST_ASSERT_EQUAL(ParseError::OK, parseLine(out, n, f));
  TEST_ASSERT_TRUE(dec(f));
}

void test_codec_det() {
  DetMsg in;
  copyStr(in.cls, sizeof(in.cls), "metal");
  in.conf = 0.876f;
  in.objects = 1;
  in.inductive = true;
  in.inferMs = 143;
  DetMsg o;
  roundTrip([&](char* b) { return encodeDet(b, kMaxLine + 1, 9, in); },
            [&](const Frame& f) { return decodeDet(f, o); });
  TEST_ASSERT_EQUAL_STRING("metal", o.cls);
  TEST_ASSERT_FLOAT_WITHIN(0.006f, 0.88f, o.conf);
  TEST_ASSERT_EQUAL(1, o.objects);
  TEST_ASSERT_TRUE(o.inductive);
  TEST_ASSERT_EQUAL_UINT32(143, o.inferMs);
}

void test_codec_det_none_when_empty_class() {
  DetMsg in;
  DetMsg o;
  roundTrip([&](char* b) { return encodeDet(b, kMaxLine + 1, 1, in); },
            [&](const Frame& f) { return decodeDet(f, o); });
  TEST_ASSERT_EQUAL_STRING("none", o.cls);
}

void test_codec_evt() {
  EvtMsg in;
  in.ts = 1715000000;
  copyStr(in.uid, sizeof(in.uid), "04A1B2C3D4");
  copyStr(in.fomoClass, sizeof(in.fomoClass), "plastic");
  in.conf = 0.9f;
  in.objects = 1;
  in.inductive = false;
  copyStr(in.finalClass, sizeof(in.finalClass), "plastic");
  in.compartment = 1;
  EvtMsg o;
  roundTrip([&](char* b) { return encodeEvt(b, kMaxLine + 1, 100, in); },
            [&](const Frame& f) { return decodeEvt(f, o); });
  TEST_ASSERT_EQUAL_UINT32(1715000000, o.ts);
  TEST_ASSERT_EQUAL_STRING("04A1B2C3D4", o.uid);
  TEST_ASSERT_EQUAL_STRING("plastic", o.finalClass);
  TEST_ASSERT_EQUAL(1, o.compartment);
}

void test_codec_evt_no_card_uses_dash() {
  EvtMsg in;
  copyStr(in.finalClass, sizeof(in.finalClass), "unknown");
  char out[kMaxLine + 1];
  encodeEvt(out, sizeof(out), 1, in);
  TEST_ASSERT_NOT_NULL(strstr(out, ",-,"));
}

void test_codec_evt_rejects_bad_compartment() {
  std::string line = withChecksum("EVT,1,0,-,none,0.00,0,0,unknown,9");
  Frame f;
  TEST_ASSERT_EQUAL(ParseError::OK, parseLine(line.c_str(), line.size(), f));
  EvtMsg o;
  TEST_ASSERT_FALSE(decodeEvt(f, o));
}

void test_codec_stat() {
  StatMsg in;
  in.fill[0] = 10; in.fill[1] = 20; in.fill[2] = 85; in.fill[3] = 100;
  in.battV = 12.64f; in.loadMa = 410; in.solarMa = 950;
  StatMsg o;
  roundTrip([&](char* b) { return encodeStat(b, kMaxLine + 1, 2, in); },
            [&](const Frame& f) { return decodeStat(f, o); });
  TEST_ASSERT_EQUAL(85, o.fill[2]);
  TEST_ASSERT_EQUAL(100, o.fill[3]);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 12.64f, o.battV);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 950.f, o.solarMa);
}

void test_codec_stat_rejects_fill_over_100() {
  std::string line = withChecksum("STAT,1,101,0,0,0,12.0,1,1");
  Frame f;
  parseLine(line.c_str(), line.size(), f);
  StatMsg o;
  TEST_ASSERT_FALSE(decodeStat(f, o));
}

void test_codec_alert_lock_tap() {
  AlertMsg a;
  copyStr(a.type, sizeof(a.type), "BIN_FULL");
  copyStr(a.detail, sizeof(a.detail), "plastic 87%");
  AlertMsg ao;
  roundTrip([&](char* b) { return encodeAlert(b, kMaxLine + 1, 3, a); },
            [&](const Frame& f) { return decodeAlert(f, ao); });
  TEST_ASSERT_EQUAL_STRING("plastic 87%", ao.detail);

  LockMsg l;
  l.ts = 5;
  copyStr(l.uid, sizeof(l.uid), "AABBCCDD");
  copyStr(l.action, sizeof(l.action), "DENIED");
  LockMsg lo;
  roundTrip([&](char* b) { return encodeLock(b, kMaxLine + 1, 4, l); },
            [&](const Frame& f) { return decodeLock(f, lo); });
  TEST_ASSERT_EQUAL_STRING("DENIED", lo.action);

  std::string bad = withChecksum("LOCK,1,5,AABB,OPEN");
  Frame f;
  parseLine(bad.c_str(), bad.size(), f);
  TEST_ASSERT_FALSE(decodeLock(f, lo));

  TapMsg t;
  t.ts = 77;
  copyStr(t.uid, sizeof(t.uid), "11223344");
  TapMsg to;
  roundTrip([&](char* b) { return encodeTap(b, kMaxLine + 1, 5, t); },
            [&](const Frame& f) { return decodeTap(f, to); });
  TEST_ASSERT_EQUAL_UINT32(77, to.ts);
  TEST_ASSERT_EQUAL_STRING("11223344", to.uid);
}

void test_codec_cfg_pairs() {
  CfgPair in[3];
  copyStr(in[0].key, sizeof(in[0].key), "min_conf");
  copyStr(in[0].value, sizeof(in[0].value), "0.75");
  copyStr(in[1].key, sizeof(in[1].key), "servo_angle_2");
  copyStr(in[1].value, sizeof(in[1].value), "65");
  copyStr(in[2].key, sizeof(in[2].key), "empty_depth_4");
  copyStr(in[2].value, sizeof(in[2].value), "42.5");
  CfgPair out[8];
  int n = -1;
  roundTrip([&](char* b) { return encodeCfg(b, kMaxLine + 1, 11, in, 3); },
            [&](const Frame& f) { n = decodeCfg(f, out, 8); return n >= 0; });
  TEST_ASSERT_EQUAL(3, n);
  TEST_ASSERT_EQUAL_STRING("servo_angle_2", out[1].key);
  TEST_ASSERT_EQUAL_STRING("42.5", out[2].value);

  std::string bad = withChecksum("CFG,1,novalue");
  Frame f;
  parseLine(bad.c_str(), bad.size(), f);
  TEST_ASSERT_EQUAL(-1, decodeCfg(f, out, 8));
}

void test_codec_card_and_batch() {
  CardMsg c;
  copyStr(c.uid, sizeof(c.uid), "04A1B2C3D4E5F6");
  copyStr(c.userRef, sizeof(c.userRef), "2021-00123");
  copyStr(c.name, sizeof(c.name), "Juan Dela Cruz");
  copyStr(c.role, sizeof(c.role), "student");
  c.points = 12;
  c.progress = 3;
  CardMsg o;
  roundTrip([&](char* b) { return encodeCard(b, kMaxLine + 1, 20, c); },
            [&](const Frame& f) { return decodeCard(f, o); });
  TEST_ASSERT_EQUAL_STRING("Juan Dela Cruz", o.name);
  TEST_ASSERT_EQUAL_UINT32(12, o.points);
  TEST_ASSERT_EQUAL(3, o.progress);

  // 4-field form (spec) still accepted
  std::string four = withChecksum("CARD,2,AABB,-,Admin,admin");
  Frame f;
  parseLine(four.c_str(), four.size(), f);
  TEST_ASSERT_TRUE(decodeCard(f, o));
  TEST_ASSERT_EQUAL_STRING("admin", o.role);
  TEST_ASSERT_EQUAL_UINT32(0, o.points);

  std::string badRole = withChecksum("CARD,2,AABB,-,X,guest");
  parseLine(badRole.c_str(), badRole.size(), f);
  TEST_ASSERT_FALSE(decodeCard(f, o));

  uint32_t v = 0, cnt = 0;
  roundTrip([&](char* b) { return encodeCardBegin(b, kMaxLine + 1, 21, 7, 42); },
            [&](const Frame& fr) { return decodeCardBatch(fr, v, cnt); });
  TEST_ASSERT_EQUAL_UINT32(7, v);
  TEST_ASSERT_EQUAL_UINT32(42, cnt);
}

void test_codec_hello_time_err_ack() {
  HelloMsg h;
  copyStr(h.fw, sizeof(h.fw), "vision-1.0.0");
  copyStr(h.model, sizeof(h.model), "ei-1179211-v11");
  HelloMsg ho;
  roundTrip([&](char* b) { return encodeHello(b, kMaxLine + 1, 1, h); },
            [&](const Frame& f) { return decodeHello(f, ho); });
  TEST_ASSERT_EQUAL_STRING("ei-1179211-v11", ho.model);

  uint32_t ts = 0;
  roundTrip([&](char* b) { return encodeTime(b, kMaxLine + 1, 2, 1733800000u); },
            [&](const Frame& f) { return decodeTime(f, ts); });
  TEST_ASSERT_EQUAL_UINT32(1733800000u, ts);

  char code[16];
  roundTrip([&](char* b) { return encodeErr(b, kMaxLine + 1, 3, "SD_FAIL"); },
            [&](const Frame& f) { return decodeErr(f, code, sizeof(code)); });
  TEST_ASSERT_EQUAL_STRING("SD_FAIL", code);

  AckMsg a;
  a.ackedSeq = 55;
  a.ackedType = MsgType::EVT;
  AckMsg ao;
  roundTrip([&](char* b) { return encodeAck(b, kMaxLine + 1, a); },
            [&](const Frame& f) { return decodeAck(f, ao); });
  TEST_ASSERT_EQUAL_UINT32(55, ao.ackedSeq);
  TEST_ASSERT_EQUAL(MsgType::EVT, ao.ackedType);
}

void test_needs_ack_rules() {
  TEST_ASSERT_FALSE(needsAck(MsgType::ACK));
  TEST_ASSERT_FALSE(needsAck(MsgType::PING));
  TEST_ASSERT_FALSE(needsAck(MsgType::PONG));
  const MsgType acked[] = {MsgType::HELLO, MsgType::ITEM, MsgType::CAP,   MsgType::DET,
                           MsgType::EVT,   MsgType::STAT, MsgType::ALERT, MsgType::LOCK,
                           MsgType::TAP,   MsgType::CFG,  MsgType::CARD,  MsgType::CARDBEGIN,
                           MsgType::CARDEND, MsgType::TIME, MsgType::ERR};
  for (MsgType t : acked) TEST_ASSERT_TRUE(needsAck(t));
}

// ---- ACK tracker -------------------------------------------------------------------------
static int g_sent = 0, g_failed = 0;
static void onSend(const char*, size_t, void*) { g_sent++; }
static void onFail(const AckTracker<4>::Entry&, void*) { g_failed++; }

void test_ack_tracker_ack_in_time() {
  AckTracker<4> t(500, 1);
  g_sent = g_failed = 0;
  TEST_ASSERT_TRUE(t.add(MsgType::EVT, 10, "$x\n", 3, 1000));
  t.poll(1499, onSend, onFail, nullptr);
  TEST_ASSERT_EQUAL(0, g_sent);
  TEST_ASSERT_TRUE(t.onAck(10, MsgType::EVT));
  t.poll(5000, onSend, onFail, nullptr);
  TEST_ASSERT_EQUAL(0, g_sent);
  TEST_ASSERT_EQUAL(0, g_failed);
  TEST_ASSERT_EQUAL(0, t.inFlight());
}

void test_ack_tracker_resend_once_then_fail() {
  AckTracker<4> t(500, 1);
  g_sent = g_failed = 0;
  t.add(MsgType::EVT, 10, "$x\n", 3, 1000);
  t.poll(1500, onSend, onFail, nullptr);  // 500 ms -> resend
  TEST_ASSERT_EQUAL(1, g_sent);
  TEST_ASSERT_EQUAL(0, g_failed);
  t.poll(1999, onSend, onFail, nullptr);
  TEST_ASSERT_EQUAL(1, g_sent);
  t.poll(2000, onSend, onFail, nullptr);  // second timeout -> FAULT
  TEST_ASSERT_EQUAL(1, g_failed);
  TEST_ASSERT_EQUAL(0, t.inFlight());
}

void test_ack_tracker_type_disambiguates_same_seq() {
  AckTracker<4> t(500, 1);
  t.add(MsgType::EVT, 5, "a", 1, 0);
  t.add(MsgType::LOCK, 5, "b", 1, 0);
  TEST_ASSERT_TRUE(t.onAck(5, MsgType::LOCK));
  TEST_ASSERT_TRUE(t.pending(5, MsgType::EVT));
  TEST_ASSERT_FALSE(t.pending(5, MsgType::LOCK));
  TEST_ASSERT_FALSE(t.onAck(6, MsgType::EVT));
}

void test_ack_tracker_full() {
  AckTracker<4> t;
  for (uint32_t i = 0; i < 4; ++i) TEST_ASSERT_TRUE(t.add(MsgType::TAP, i, "x", 1, 0));
  TEST_ASSERT_TRUE(t.full());
  TEST_ASSERT_FALSE(t.add(MsgType::TAP, 9, "x", 1, 0));
}

void test_ack_tracker_wraparound_time() {
  AckTracker<4> t(500, 1);
  g_sent = g_failed = 0;
  t.add(MsgType::EVT, 1, "x", 1, 0xFFFFFF00u);
  t.poll(0x000000F0u, onSend, onFail, nullptr);  // only 496 ms later
  TEST_ASSERT_EQUAL(0, g_sent);
  t.poll(0x00000100u, onSend, onFail, nullptr);  // 512 ms later
  TEST_ASSERT_EQUAL(1, g_sent);
}

// ---- heartbeat ---------------------------------------------------------------------------
void test_pong_monitor_three_missed_is_fault() {
  PongMonitor m(3);
  m.onPingSent(1);
  m.onPong(1);
  TEST_ASSERT_FALSE(m.faulty());
  m.onPingSent(2);  // unanswered
  m.onPingSent(3);  // missed 1
  m.onPingSent(4);  // missed 2
  TEST_ASSERT_FALSE(m.faulty());
  m.onPingSent(5);  // missed 3
  TEST_ASSERT_TRUE(m.faulty());
  m.onPong(5);
  TEST_ASSERT_FALSE(m.faulty());
  TEST_ASSERT_EQUAL(0, m.missed());
}

// Golden frames shared with tools/uart-sim/test_sbproto.py: both languages
// must produce exactly these bytes.
void test_golden_frames_match_python_tool() {
  char line[kMaxLine + 1];
  DetMsg d;
  copyStr(d.cls, sizeof(d.cls), "plastic");
  d.conf = 0.91f;
  d.objects = 1;
  d.inductive = false;
  d.inferMs = 412;
  encodeDet(line, sizeof(line), 7, d);
  TEST_ASSERT_EQUAL_STRING("$DET,7,plastic,0.91,1,0,412*32\n", line);

  AckMsg a;
  a.ackedSeq = 42;
  a.ackedType = MsgType::EVT;
  encodeAck(line, sizeof(line), a);
  TEST_ASSERT_EQUAL_STRING("$ACK,0,42,EVT*14\n", line);

  EvtMsg e;
  e.ts = 1765000000;
  copyStr(e.uid, sizeof(e.uid), "04A1B2C3");
  copyStr(e.fomoClass, sizeof(e.fomoClass), "none");
  e.conf = 0.f;
  e.objects = 0;
  e.inductive = true;
  copyStr(e.finalClass, sizeof(e.finalClass), "metal");
  e.compartment = 3;
  encodeEvt(line, sizeof(line), 12, e);
  TEST_ASSERT_EQUAL_STRING("$EVT,12,1765000000,04A1B2C3,none,0.00,0,1,metal,3*4E\n", line);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_checksum_known_value);
  RUN_TEST(test_build_simple_frame);
  RUN_TEST(test_build_frame_no_fields);
  RUN_TEST(test_build_sanitizes_reserved_chars);
  RUN_TEST(test_build_rejects_overlong);
  RUN_TEST(test_build_respects_small_buffer);
  RUN_TEST(test_parse_valid);
  RUN_TEST(test_parse_crlf_and_lowercase_hex);
  RUN_TEST(test_parse_bad_checksum);
  RUN_TEST(test_parse_errors);
  RUN_TEST(test_parse_exactly_max_length);
  RUN_TEST(test_reader_split_across_reads);
  RUN_TEST(test_reader_two_frames_in_one_read);
  RUN_TEST(test_reader_counts_bad_checksum_and_recovers);
  RUN_TEST(test_reader_truncated_frame);
  RUN_TEST(test_reader_overlong_is_rejected_and_counted);
  RUN_TEST(test_reader_ignores_noise_between_frames);
  RUN_TEST(test_reader_counts_malformed);
  RUN_TEST(test_codec_det);
  RUN_TEST(test_codec_det_none_when_empty_class);
  RUN_TEST(test_codec_evt);
  RUN_TEST(test_codec_evt_no_card_uses_dash);
  RUN_TEST(test_codec_evt_rejects_bad_compartment);
  RUN_TEST(test_codec_stat);
  RUN_TEST(test_codec_stat_rejects_fill_over_100);
  RUN_TEST(test_codec_alert_lock_tap);
  RUN_TEST(test_codec_cfg_pairs);
  RUN_TEST(test_codec_card_and_batch);
  RUN_TEST(test_codec_hello_time_err_ack);
  RUN_TEST(test_needs_ack_rules);
  RUN_TEST(test_ack_tracker_ack_in_time);
  RUN_TEST(test_ack_tracker_resend_once_then_fail);
  RUN_TEST(test_ack_tracker_type_disambiguates_same_seq);
  RUN_TEST(test_ack_tracker_full);
  RUN_TEST(test_ack_tracker_wraparound_time);
  RUN_TEST(test_pong_monitor_three_missed_is_fault);
  RUN_TEST(test_golden_frames_match_python_tool);
  return UNITY_END();
}
