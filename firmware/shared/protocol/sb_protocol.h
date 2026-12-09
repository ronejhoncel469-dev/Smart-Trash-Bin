// Smart-bin UART protocol (S3-CAM <-> main ESP32). Source of truth: docs/PROTOCOL.md
//
//   $<TYPE>,<seq>,<field>,<field>...*<CS>\n
//
// CS = XOR of every byte between '$' and '*', as 2 uppercase hex digits.
// Pure C++ (no Arduino). Fully unit-tested on the host: `pio test -e native`.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sb {
namespace proto {

// Max line length INCLUDING '$', checksum and the trailing '\n'.
constexpr size_t kMaxLine = 200;
// Max number of payload fields after <seq>.
constexpr size_t kMaxFields = 12;

enum class MsgType : uint8_t {
  HELLO,
  PING,
  PONG,
  ITEM,
  CAP,
  DET,
  EVT,
  STAT,
  ALERT,
  LOCK,
  TAP,
  CFG,
  CARD,
  CARDBEGIN,
  CARDEND,
  TIME,
  ERR,
  ACK,
  UNKNOWN
};

const char* typeName(MsgType t);
// Returns MsgType::UNKNOWN when the name is not recognised.
MsgType typeFromName(const char* name, size_t len);
// Every message except ACK / PING / PONG must be acknowledged.
bool needsAck(MsgType t);

uint8_t xorChecksum(const char* data, size_t len);

// Characters that may never appear inside a field.
bool isReservedChar(char c);

// Builds a full frame into `out` (NUL-terminated, ends with '\n').
// Reserved characters inside fields are replaced by ' ' (sanitised).
// Returns the frame length (without the NUL), or 0 if it would exceed kMaxLine
// or `cap`.
size_t buildFrame(char* out, size_t cap, MsgType type, uint32_t seq,
                  const char* const* fields, size_t nfields);

enum class ParseError : uint8_t {
  OK,
  EMPTY,
  NO_START,         // line does not start with '$'
  NO_CHECKSUM,      // no '*' or fewer than 2 hex digits after it
  BAD_HEX,          // checksum digits are not hex
  BAD_CHECKSUM,     // checksum mismatch
  TOO_LONG,         // longer than kMaxLine
  BAD_TYPE,         // unknown TYPE
  BAD_SEQ,          // missing or non-numeric seq
  TOO_MANY_FIELDS,  // more than kMaxFields
  TRAILING_JUNK     // bytes after the checksum (other than '\r')
};

const char* parseErrorName(ParseError e);

// A parsed frame. Field pointers point into `buf` (owned by the frame).
struct Frame {
  MsgType type = MsgType::UNKNOWN;
  uint32_t seq = 0;
  uint8_t nfields = 0;
  const char* fields[kMaxFields] = {};
  char buf[kMaxLine + 1] = {};

  const char* field(size_t i) const { return i < nfields ? fields[i] : ""; }
};

// Parses one line (without or with the trailing "\n" / "\r\n").
ParseError parseLine(const char* line, size_t len, Frame& out);

struct ReaderStats {
  uint32_t ok = 0;
  uint32_t badChecksum = 0;
  uint32_t overlong = 0;
  uint32_t truncated = 0;  // a new '$' arrived before the previous line ended
  uint32_t malformed = 0;  // any other parse error
};

// Streaming line assembler: feed raw UART bytes in any chunking; complete
// valid frames are delivered through the callback. Bad lines are counted.
class FrameReader {
 public:
  using Callback = void (*)(const Frame& f, void* ctx);

  FrameReader() = default;
  void setCallback(Callback cb, void* ctx) {
    cb_ = cb;
    ctx_ = ctx;
  }
  // Returns the number of valid frames delivered.
  size_t feed(const char* data, size_t len);
  size_t feed(char c) { return feed(&c, 1); }
  void reset();
  const ReaderStats& stats() const { return stats_; }

 private:
  void finishLine();

  char line_[kMaxLine + 1] = {};
  size_t len_ = 0;
  bool inFrame_ = false;
  bool overflow_ = false;
  Frame frame_;
  ReaderStats stats_;
  Callback cb_ = nullptr;
  void* ctx_ = nullptr;
};

}  // namespace proto
}  // namespace sb
