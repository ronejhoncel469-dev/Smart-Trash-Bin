#include "sb_messages.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace sb {
namespace proto {

void copyStr(char* dst, size_t cap, const char* src) {
  if (dst == nullptr || cap == 0) return;
  size_t i = 0;
  for (; src && src[i] && i + 1 < cap; ++i) dst[i] = src[i];
  dst[i] = '\0';
}

bool parseU32(const char* s, uint32_t& out) {
  if (s == nullptr || *s == '\0' || *s == '-') return false;
  char* end = nullptr;
  const unsigned long v = strtoul(s, &end, 10);
  if (end == nullptr || *end != '\0') return false;
  out = static_cast<uint32_t>(v);
  return true;
}

bool parseFloat(const char* s, float& out) {
  if (s == nullptr || *s == '\0') return false;
  char* end = nullptr;
  const double v = strtod(s, &end);
  if (end == nullptr || *end != '\0') return false;
  out = static_cast<float>(v);
  return true;
}

namespace {

bool parseBool01(const char* s, bool& out) {
  if (s && s[0] == '0' && s[1] == '\0') { out = false; return true; }
  if (s && s[0] == '1' && s[1] == '\0') { out = true; return true; }
  return false;
}

bool parseU16(const char* s, uint16_t& out) {
  uint32_t v;
  if (!parseU32(s, v) || v > 0xFFFF) return false;
  out = static_cast<uint16_t>(v);
  return true;
}

bool parseU8(const char* s, uint8_t& out) {
  uint32_t v;
  if (!parseU32(s, v) || v > 0xFF) return false;
  out = static_cast<uint8_t>(v);
  return true;
}

// Small fixed-size scratch for numeric fields.
struct Num {
  char b[16];
};

Num fmtU(uint32_t v) {
  Num n;
  snprintf(n.b, sizeof(n.b), "%lu", static_cast<unsigned long>(v));
  return n;
}

Num fmtF(float v, int decimals) {
  Num n;
  snprintf(n.b, sizeof(n.b), "%.*f", decimals, static_cast<double>(v));
  return n;
}

}  // namespace

size_t encodeHello(char* out, size_t cap, uint32_t seq, const HelloMsg& m) {
  const char* f[] = {m.fw, m.model};
  return buildFrame(out, cap, MsgType::HELLO, seq, f, 2);
}

size_t encodePing(char* out, size_t cap, uint32_t seq) {
  return buildFrame(out, cap, MsgType::PING, seq, nullptr, 0);
}

size_t encodePong(char* out, size_t cap, uint32_t seq) {
  return buildFrame(out, cap, MsgType::PONG, seq, nullptr, 0);
}

size_t encodeItem(char* out, size_t cap, uint32_t seq) {
  return buildFrame(out, cap, MsgType::ITEM, seq, nullptr, 0);
}

size_t encodeCap(char* out, size_t cap, uint32_t seq) {
  return buildFrame(out, cap, MsgType::CAP, seq, nullptr, 0);
}

size_t encodeDet(char* out, size_t cap, uint32_t seq, const DetMsg& m) {
  const Num conf = fmtF(m.conf, 2), obj = fmtU(m.objects), ms = fmtU(m.inferMs);
  const char* f[] = {m.cls[0] ? m.cls : "none", conf.b, obj.b, m.inductive ? "1" : "0", ms.b};
  return buildFrame(out, cap, MsgType::DET, seq, f, 5);
}

size_t encodeEvt(char* out, size_t cap, uint32_t seq, const EvtMsg& m) {
  const Num ts = fmtU(m.ts), conf = fmtF(m.conf, 2), obj = fmtU(m.objects),
            comp = fmtU(m.compartment);
  const char* f[] = {ts.b, m.uid[0] ? m.uid : "-", m.fomoClass[0] ? m.fomoClass : "none",
                     conf.b, obj.b, m.inductive ? "1" : "0", m.finalClass, comp.b};
  return buildFrame(out, cap, MsgType::EVT, seq, f, 8);
}

size_t encodeStat(char* out, size_t cap, uint32_t seq, const StatMsg& m) {
  const Num f0 = fmtU(m.fill[0]), f1 = fmtU(m.fill[1]), f2 = fmtU(m.fill[2]),
            f3 = fmtU(m.fill[3]), bv = fmtF(m.battV, 2), lm = fmtF(m.loadMa, 0),
            sm = fmtF(m.solarMa, 0);
  const char* f[] = {f0.b, f1.b, f2.b, f3.b, bv.b, lm.b, sm.b};
  return buildFrame(out, cap, MsgType::STAT, seq, f, 7);
}

size_t encodeAlert(char* out, size_t cap, uint32_t seq, const AlertMsg& m) {
  const char* f[] = {m.type, m.detail[0] ? m.detail : "-"};
  return buildFrame(out, cap, MsgType::ALERT, seq, f, 2);
}

size_t encodeLock(char* out, size_t cap, uint32_t seq, const LockMsg& m) {
  const Num ts = fmtU(m.ts);
  const char* f[] = {ts.b, m.uid[0] ? m.uid : "-", m.action};
  return buildFrame(out, cap, MsgType::LOCK, seq, f, 3);
}

size_t encodeTap(char* out, size_t cap, uint32_t seq, const TapMsg& m) {
  const Num ts = fmtU(m.ts);
  const char* f[] = {ts.b, m.uid};
  return buildFrame(out, cap, MsgType::TAP, seq, f, 2);
}

size_t encodeCfg(char* out, size_t cap, uint32_t seq, const CfgPair* pairs, size_t n) {
  if (n > kMaxFields) return 0;
  char kv[kMaxFields][24 + kTextLen + 1];
  const char* f[kMaxFields];
  for (size_t i = 0; i < n; ++i) {
    // '=' separates key and value; keys must not contain '='.
    snprintf(kv[i], sizeof(kv[i]), "%s=%s", pairs[i].key, pairs[i].value);
    f[i] = kv[i];
  }
  return buildFrame(out, cap, MsgType::CFG, seq, f, n);
}

size_t encodeCard(char* out, size_t cap, uint32_t seq, const CardMsg& m) {
  const Num pts = fmtU(m.points), prog = fmtU(m.progress);
  const char* f[] = {m.uid, m.userRef[0] ? m.userRef : "-", m.name[0] ? m.name : "-", m.role,
                     pts.b, prog.b};
  return buildFrame(out, cap, MsgType::CARD, seq, f, 6);
}

size_t encodeCardBegin(char* out, size_t cap, uint32_t seq, uint32_t version, uint32_t count) {
  const Num v = fmtU(version), c = fmtU(count);
  const char* f[] = {v.b, c.b};
  return buildFrame(out, cap, MsgType::CARDBEGIN, seq, f, 2);
}

size_t encodeCardEnd(char* out, size_t cap, uint32_t seq, uint32_t version, uint32_t count) {
  const Num v = fmtU(version), c = fmtU(count);
  const char* f[] = {v.b, c.b};
  return buildFrame(out, cap, MsgType::CARDEND, seq, f, 2);
}

size_t encodeTime(char* out, size_t cap, uint32_t seq, uint32_t unixTs) {
  const Num t = fmtU(unixTs);
  const char* f[] = {t.b};
  return buildFrame(out, cap, MsgType::TIME, seq, f, 1);
}

size_t encodeErr(char* out, size_t cap, uint32_t seq, const char* code) {
  const char* f[] = {code};
  return buildFrame(out, cap, MsgType::ERR, seq, f, 1);
}

size_t encodeAck(char* out, size_t cap, const AckMsg& m) {
  const Num s = fmtU(m.ackedSeq);
  const char* f[] = {s.b, typeName(m.ackedType)};
  return buildFrame(out, cap, MsgType::ACK, 0, f, 2);
}

bool decodeHello(const Frame& f, HelloMsg& m) {
  if (f.type != MsgType::HELLO || f.nfields != 2) return false;
  copyStr(m.fw, sizeof(m.fw), f.field(0));
  copyStr(m.model, sizeof(m.model), f.field(1));
  return true;
}

bool decodeDet(const Frame& f, DetMsg& m) {
  if (f.type != MsgType::DET || f.nfields != 5) return false;
  copyStr(m.cls, sizeof(m.cls), f.field(0));
  return parseFloat(f.field(1), m.conf) && parseU16(f.field(2), m.objects) &&
         parseBool01(f.field(3), m.inductive) && parseU32(f.field(4), m.inferMs);
}

bool decodeEvt(const Frame& f, EvtMsg& m) {
  if (f.type != MsgType::EVT || f.nfields != 8) return false;
  copyStr(m.uid, sizeof(m.uid), f.field(1));
  copyStr(m.fomoClass, sizeof(m.fomoClass), f.field(2));
  copyStr(m.finalClass, sizeof(m.finalClass), f.field(6));
  return parseU32(f.field(0), m.ts) && parseFloat(f.field(3), m.conf) &&
         parseU16(f.field(4), m.objects) && parseBool01(f.field(5), m.inductive) &&
         parseU8(f.field(7), m.compartment) && m.compartment <= 4;
}

bool decodeStat(const Frame& f, StatMsg& m) {
  if (f.type != MsgType::STAT || f.nfields != 7) return false;
  for (int i = 0; i < 4; ++i) {
    if (!parseU8(f.field(i), m.fill[i]) || m.fill[i] > 100) return false;
  }
  return parseFloat(f.field(4), m.battV) && parseFloat(f.field(5), m.loadMa) &&
         parseFloat(f.field(6), m.solarMa);
}

bool decodeAlert(const Frame& f, AlertMsg& m) {
  if (f.type != MsgType::ALERT || f.nfields != 2 || f.field(0)[0] == '\0') return false;
  copyStr(m.type, sizeof(m.type), f.field(0));
  copyStr(m.detail, sizeof(m.detail), f.field(1));
  return true;
}

bool decodeLock(const Frame& f, LockMsg& m) {
  if (f.type != MsgType::LOCK || f.nfields != 3) return false;
  copyStr(m.uid, sizeof(m.uid), f.field(1));
  copyStr(m.action, sizeof(m.action), f.field(2));
  if (strcmp(m.action, "UNLOCK") != 0 && strcmp(m.action, "DENIED") != 0) return false;
  return parseU32(f.field(0), m.ts);
}

bool decodeTap(const Frame& f, TapMsg& m) {
  if (f.type != MsgType::TAP || f.nfields != 2 || f.field(1)[0] == '\0') return false;
  copyStr(m.uid, sizeof(m.uid), f.field(1));
  return parseU32(f.field(0), m.ts);
}

int decodeCfg(const Frame& f, CfgPair* pairs, size_t maxPairs) {
  if (f.type != MsgType::CFG) return -1;
  size_t n = 0;
  for (size_t i = 0; i < f.nfields && n < maxPairs; ++i) {
    const char* kv = f.field(i);
    const char* eq = strchr(kv, '=');
    if (eq == nullptr || eq == kv) return -1;
    const size_t klen = static_cast<size_t>(eq - kv);
    if (klen >= sizeof(pairs[n].key)) return -1;
    memcpy(pairs[n].key, kv, klen);
    pairs[n].key[klen] = '\0';
    copyStr(pairs[n].value, sizeof(pairs[n].value), eq + 1);
    ++n;
  }
  return static_cast<int>(n);
}

bool decodeCard(const Frame& f, CardMsg& m) {
  if (f.type != MsgType::CARD || (f.nfields != 4 && f.nfields != 6) || f.field(0)[0] == '\0') {
    return false;
  }
  copyStr(m.uid, sizeof(m.uid), f.field(0));
  copyStr(m.userRef, sizeof(m.userRef), f.field(1));
  copyStr(m.name, sizeof(m.name), f.field(2));
  copyStr(m.role, sizeof(m.role), f.field(3));
  m.points = 0;
  m.progress = 0;
  if (f.nfields == 6 && !(parseU32(f.field(4), m.points) && parseU8(f.field(5), m.progress))) {
    return false;
  }
  return strcmp(m.role, "student") == 0 || strcmp(m.role, "admin") == 0;
}

bool decodeCardBatch(const Frame& f, uint32_t& version, uint32_t& count) {
  if ((f.type != MsgType::CARDBEGIN && f.type != MsgType::CARDEND) || f.nfields != 2) return false;
  return parseU32(f.field(0), version) && parseU32(f.field(1), count);
}

bool decodeTime(const Frame& f, uint32_t& unixTs) {
  if (f.type != MsgType::TIME || f.nfields != 1) return false;
  return parseU32(f.field(0), unixTs);
}

bool decodeErr(const Frame& f, char* code, size_t cap) {
  if (f.type != MsgType::ERR || f.nfields != 1) return false;
  copyStr(code, cap, f.field(0));
  return true;
}

bool decodeAck(const Frame& f, AckMsg& m) {
  if (f.type != MsgType::ACK || f.nfields < 1 || f.nfields > 2) return false;
  if (!parseU32(f.field(0), m.ackedSeq)) return false;
  m.ackedType = MsgType::UNKNOWN;
  if (f.nfields == 2) {
    m.ackedType = typeFromName(f.field(1), strlen(f.field(1)));
  }
  return true;
}

}  // namespace proto
}  // namespace sb
