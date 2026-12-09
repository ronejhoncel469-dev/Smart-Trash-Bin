#include "sb_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace sb {
namespace proto {

namespace {

struct TypeEntry {
  MsgType type;
  const char* name;
};

const TypeEntry kTypes[] = {
    {MsgType::HELLO, "HELLO"},         {MsgType::PING, "PING"},
    {MsgType::PONG, "PONG"},           {MsgType::ITEM, "ITEM"},
    {MsgType::CAP, "CAP"},             {MsgType::DET, "DET"},
    {MsgType::EVT, "EVT"},             {MsgType::STAT, "STAT"},
    {MsgType::ALERT, "ALERT"},         {MsgType::LOCK, "LOCK"},
    {MsgType::TAP, "TAP"},             {MsgType::CFG, "CFG"},
    {MsgType::CARD, "CARD"},           {MsgType::CARDBEGIN, "CARDBEGIN"},
    {MsgType::CARDEND, "CARDEND"},     {MsgType::TIME, "TIME"},
    {MsgType::ERR, "ERR"},             {MsgType::ACK, "ACK"},
};

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

const char kHex[] = "0123456789ABCDEF";

}  // namespace

const char* typeName(MsgType t) {
  for (const auto& e : kTypes) {
    if (e.type == t) return e.name;
  }
  return "UNKNOWN";
}

MsgType typeFromName(const char* name, size_t len) {
  for (const auto& e : kTypes) {
    if (strlen(e.name) == len && strncmp(e.name, name, len) == 0) return e.type;
  }
  return MsgType::UNKNOWN;
}

bool needsAck(MsgType t) {
  return !(t == MsgType::ACK || t == MsgType::PING || t == MsgType::PONG ||
           t == MsgType::UNKNOWN);
}

uint8_t xorChecksum(const char* data, size_t len) {
  uint8_t cs = 0;
  for (size_t i = 0; i < len; ++i) cs ^= static_cast<uint8_t>(data[i]);
  return cs;
}

bool isReservedChar(char c) {
  return c == '$' || c == '*' || c == ',' || c == '\n' || c == '\r' || c == '\0';
}

size_t buildFrame(char* out, size_t cap, MsgType type, uint32_t seq,
                  const char* const* fields, size_t nfields) {
  if (out == nullptr || cap == 0) return 0;
  if (nfields > kMaxFields || type == MsgType::UNKNOWN) {
    out[0] = '\0';
    return 0;
  }
  const size_t limit = (cap - 1 < kMaxLine) ? cap - 1 : kMaxLine;
  size_t n = 0;
  auto put = [&](char c) -> bool {
    if (n >= limit) return false;
    out[n++] = c;
    return true;
  };
  auto putStr = [&](const char* s, bool sanitize) -> bool {
    for (; s && *s; ++s) {
      char c = *s;
      if (sanitize && isReservedChar(c)) c = ' ';
      if (!put(c)) return false;
    }
    return true;
  };

  bool ok = put('$') && putStr(typeName(type), false) && put(',');
  char seqBuf[12];
  snprintf(seqBuf, sizeof(seqBuf), "%lu", static_cast<unsigned long>(seq));
  ok = ok && putStr(seqBuf, false);
  for (size_t i = 0; ok && i < nfields; ++i) {
    ok = put(',') && putStr(fields[i], true);
  }
  if (!ok) {
    out[0] = '\0';
    return 0;
  }
  const uint8_t cs = xorChecksum(out + 1, n - 1);
  ok = put('*') && put(kHex[cs >> 4]) && put(kHex[cs & 0x0F]) && put('\n');
  if (!ok) {
    out[0] = '\0';
    return 0;
  }
  out[n] = '\0';
  return n;
}

const char* parseErrorName(ParseError e) {
  switch (e) {
    case ParseError::OK: return "OK";
    case ParseError::EMPTY: return "EMPTY";
    case ParseError::NO_START: return "NO_START";
    case ParseError::NO_CHECKSUM: return "NO_CHECKSUM";
    case ParseError::BAD_HEX: return "BAD_HEX";
    case ParseError::BAD_CHECKSUM: return "BAD_CHECKSUM";
    case ParseError::TOO_LONG: return "TOO_LONG";
    case ParseError::BAD_TYPE: return "BAD_TYPE";
    case ParseError::BAD_SEQ: return "BAD_SEQ";
    case ParseError::TOO_MANY_FIELDS: return "TOO_MANY_FIELDS";
    case ParseError::TRAILING_JUNK: return "TRAILING_JUNK";
  }
  return "?";
}

ParseError parseLine(const char* line, size_t len, Frame& out) {
  out = Frame();
  // Strip trailing "\n" / "\r\n" (and lone '\r').
  while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) --len;
  if (len == 0) return ParseError::EMPTY;
  // +1 for the '\n' that was (or would be) on the wire.
  if (len + 1 > kMaxLine) return ParseError::TOO_LONG;
  if (line[0] != '$') return ParseError::NO_START;

  // Find the LAST '*': fields may not contain '*', so it must be the checksum marker.
  const char* star = nullptr;
  for (size_t i = len; i-- > 1;) {
    if (line[i] == '*') {
      star = line + i;
      break;
    }
  }
  if (star == nullptr) return ParseError::NO_CHECKSUM;
  const size_t after = static_cast<size_t>((line + len) - (star + 1));
  if (after < 2) return ParseError::NO_CHECKSUM;
  if (after > 2) return ParseError::TRAILING_JUNK;
  const int hi = hexVal(star[1]);
  const int lo = hexVal(star[2]);
  if (hi < 0 || lo < 0) return ParseError::BAD_HEX;
  const size_t bodyLen = static_cast<size_t>(star - (line + 1));
  if (xorChecksum(line + 1, bodyLen) != static_cast<uint8_t>((hi << 4) | lo)) {
    return ParseError::BAD_CHECKSUM;
  }

  // Copy body into the frame buffer and split on ','.
  memcpy(out.buf, line + 1, bodyLen);
  out.buf[bodyLen] = '\0';
  char* tokens[kMaxFields + 2];
  size_t ntok = 0;
  char* p = out.buf;
  tokens[ntok++] = p;
  for (; *p; ++p) {
    if (*p == ',') {
      *p = '\0';
      if (ntok >= kMaxFields + 2) return ParseError::TOO_MANY_FIELDS;
      tokens[ntok++] = p + 1;
    }
  }

  out.type = typeFromName(tokens[0], strlen(tokens[0]));
  if (out.type == MsgType::UNKNOWN) return ParseError::BAD_TYPE;
  if (ntok < 2 || tokens[1][0] == '\0') return ParseError::BAD_SEQ;
  char* end = nullptr;
  const unsigned long seq = strtoul(tokens[1], &end, 10);
  if (end == nullptr || *end != '\0' || tokens[1][0] == '-') return ParseError::BAD_SEQ;
  out.seq = static_cast<uint32_t>(seq);
  out.nfields = static_cast<uint8_t>(ntok - 2);
  for (size_t i = 0; i < out.nfields; ++i) out.fields[i] = tokens[i + 2];
  return ParseError::OK;
}

void FrameReader::reset() {
  len_ = 0;
  inFrame_ = false;
  overflow_ = false;
}

void FrameReader::finishLine() {
  if (overflow_) {
    stats_.overlong++;
  } else {
    const ParseError e = parseLine(line_, len_, frame_);
    if (e == ParseError::OK) {
      stats_.ok++;
      if (cb_) cb_(frame_, ctx_);
    } else if (e == ParseError::BAD_CHECKSUM) {
      stats_.badChecksum++;
    } else if (e == ParseError::TOO_LONG) {
      stats_.overlong++;
    } else {
      stats_.malformed++;
    }
  }
  reset();
}

size_t FrameReader::feed(const char* data, size_t len) {
  const uint32_t before = stats_.ok;
  for (size_t i = 0; i < len; ++i) {
    const char c = data[i];
    if (c == '$') {
      if (inFrame_) stats_.truncated++;  // previous line never finished
      reset();
      inFrame_ = true;
      line_[len_++] = c;
      continue;
    }
    if (!inFrame_) continue;  // noise between frames
    if (c == '\n') {
      finishLine();
      continue;
    }
    if (overflow_) continue;
    // Leave room for the '\n' that terminates the line.
    if (len_ + 1 >= kMaxLine) {
      overflow_ = true;
      continue;
    }
    line_[len_++] = c;
  }
  return stats_.ok - before;
}

}  // namespace proto
}  // namespace sb
