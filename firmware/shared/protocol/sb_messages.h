// Typed message codecs on top of sb_protocol. One struct per message type.
// encode*() builds a complete frame line; decode*() validates field count and
// converts types. All strings are copied into fixed-size buffers.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sb_protocol.h"

namespace sb {
namespace proto {

constexpr size_t kUidLen = 24;      // hex UID, e.g. "04A1B2C3D4E5F6"
constexpr size_t kClassLen = 12;    // "plastic", "paper", "metal", "unknown", "other", "none"
constexpr size_t kNameLen = 17;     // 16 chars for the LCD + NUL
constexpr size_t kRefLen = 20;      // student number / admin ref
constexpr size_t kTextLen = 48;     // alert detail, fw version, cfg value

struct HelloMsg {
  char fw[kTextLen] = {};
  char model[kTextLen] = {};
};

struct DetMsg {
  char cls[kClassLen] = {};  // FOMO best class or "none"
  float conf = 0.f;
  uint16_t objects = 0;
  bool inductive = false;
  uint32_t inferMs = 0;
};

struct EvtMsg {
  uint32_t ts = 0;               // unix seconds (0 if time unknown)
  char uid[kUidLen] = {};        // "-" if no card
  char fomoClass[kClassLen] = {};
  float conf = 0.f;
  uint16_t objects = 0;
  bool inductive = false;
  char finalClass[kClassLen] = {};
  uint8_t compartment = 0;       // 1..4, 0 = not sorted (rejected / full)
};

struct StatMsg {
  uint8_t fill[4] = {};          // percent: plastic, paper, metal, unknown
  float battV = 0.f;
  float loadMa = 0.f;
  float solarMa = 0.f;
};

struct AlertMsg {
  char type[16] = {};            // BIN_FULL, LOW_BATT, FAULT (+ CLEAR_* when cleared)
  char detail[kTextLen] = {};
};

struct LockMsg {
  uint32_t ts = 0;
  char uid[kUidLen] = {};
  char action[8] = {};           // UNLOCK / DENIED
};

struct TapMsg {
  uint32_t ts = 0;
  char uid[kUidLen] = {};
};

struct CardMsg {
  char uid[kUidLen] = {};
  char userRef[kRefLen] = {};
  char name[kNameLen] = {};
  char role[8] = {};             // student / admin
  // Optional extension (fields 5,6): server balance at download time so the
  // LCD can show "points and progress" offline. Absent -> 0.
  uint32_t points = 0;
  uint8_t progress = 0;          // items toward next point (0..4)
};

struct CfgPair {
  char key[24] = {};
  char value[kTextLen] = {};
};

struct AckMsg {
  uint32_t ackedSeq = 0;
  MsgType ackedType = MsgType::UNKNOWN;
};

// ---- encoders: return frame length (0 on overflow) -----------------------
size_t encodeHello(char* out, size_t cap, uint32_t seq, const HelloMsg& m);
size_t encodePing(char* out, size_t cap, uint32_t seq);
size_t encodePong(char* out, size_t cap, uint32_t seq);
size_t encodeItem(char* out, size_t cap, uint32_t seq);
size_t encodeCap(char* out, size_t cap, uint32_t seq);
size_t encodeDet(char* out, size_t cap, uint32_t seq, const DetMsg& m);
size_t encodeEvt(char* out, size_t cap, uint32_t seq, const EvtMsg& m);
size_t encodeStat(char* out, size_t cap, uint32_t seq, const StatMsg& m);
size_t encodeAlert(char* out, size_t cap, uint32_t seq, const AlertMsg& m);
size_t encodeLock(char* out, size_t cap, uint32_t seq, const LockMsg& m);
size_t encodeTap(char* out, size_t cap, uint32_t seq, const TapMsg& m);
size_t encodeCfg(char* out, size_t cap, uint32_t seq, const CfgPair* pairs, size_t n);
size_t encodeCard(char* out, size_t cap, uint32_t seq, const CardMsg& m);
size_t encodeCardBegin(char* out, size_t cap, uint32_t seq, uint32_t version, uint32_t count);
size_t encodeCardEnd(char* out, size_t cap, uint32_t seq, uint32_t version, uint32_t count);
size_t encodeTime(char* out, size_t cap, uint32_t seq, uint32_t unixTs);
size_t encodeErr(char* out, size_t cap, uint32_t seq, const char* code);
size_t encodeAck(char* out, size_t cap, const AckMsg& m);

// ---- decoders: return false if type or field count/format is wrong -------
bool decodeHello(const Frame& f, HelloMsg& m);
bool decodeDet(const Frame& f, DetMsg& m);
bool decodeEvt(const Frame& f, EvtMsg& m);
bool decodeStat(const Frame& f, StatMsg& m);
bool decodeAlert(const Frame& f, AlertMsg& m);
bool decodeLock(const Frame& f, LockMsg& m);
bool decodeTap(const Frame& f, TapMsg& m);
// Fills up to maxPairs; returns number of pairs (or -1 on bad format).
int decodeCfg(const Frame& f, CfgPair* pairs, size_t maxPairs);
bool decodeCard(const Frame& f, CardMsg& m);
bool decodeCardBatch(const Frame& f, uint32_t& version, uint32_t& count);
bool decodeTime(const Frame& f, uint32_t& unixTs);
bool decodeErr(const Frame& f, char* code, size_t cap);
bool decodeAck(const Frame& f, AckMsg& m);

// Helpers shared by both boards.
void copyStr(char* dst, size_t cap, const char* src);
bool parseU32(const char* s, uint32_t& out);
bool parseFloat(const char* s, float& out);

}  // namespace proto
}  // namespace sb
