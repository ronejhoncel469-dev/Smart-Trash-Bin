// Offline event log (/events.jsonl on the microSD) and the sync index
// (/sync.idx). Pure C++ + ArduinoJson, host-tested.
//
// Every EVT / LOCK / TAP from the main board is appended as one JSON line
// BEFORE it is ACKed. Upload sends records oldest-first in batches of <= 20;
// the server replies acked_seq = highest seq s >= min(batch seq) such that all
// seqs in [min, s] are stored. The device sets idx[kind] = max(idx, acked).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "sb_messages.h"

namespace sb {
namespace sync {

enum class Kind : uint8_t { EVT = 0, LOCK = 1, TAP = 2 };
constexpr size_t kKinds = 3;
const char* kindName(Kind k);  // "evt", "lock", "tap"
bool kindFromName(const char* s, Kind& out);

struct SyncIndex {
  uint32_t acked[kKinds] = {0, 0, 0};     // last server-acknowledged seq per kind
  uint32_t appended[kKinds] = {0, 0, 0};  // last seq written to the log (duplicate filter)
  uint32_t scanFrom = 0;                  // byte offset: everything before is fully acked

  std::string format() const;
  bool parse(const char* text);
  // Monotonic: never moves backwards.
  void applyAck(Kind k, uint32_t ackedSeq);
};

// One JSON line per record (no trailing newline).
std::string evtLine(uint32_t seq, const proto::EvtMsg& m);
std::string lockLine(uint32_t seq, const proto::LockMsg& m);
std::string tapLine(uint32_t seq, const proto::TapMsg& m);

// Abstract line reader so the planner runs on files (device) and strings (tests).
class LineSource {
 public:
  virtual ~LineSource() = default;
  virtual bool seek(uint32_t offset) = 0;
  // Reads the next line (without '\n'). Returns false at EOF. `offset` is the
  // byte offset where the line starts. Lines longer than cap are skipped.
  virtual bool next(std::string& line, uint32_t& offset) = 0;
  virtual uint32_t size() = 0;
};

class StringSource : public LineSource {
 public:
  explicit StringSource(const std::string& s) : s_(s) {}
  bool seek(uint32_t offset) override;
  bool next(std::string& line, uint32_t& offset) override;
  uint32_t size() override { return static_cast<uint32_t>(s_.size()); }

 private:
  const std::string& s_;
  size_t pos_ = 0;
};

struct Batch {
  Kind kind = Kind::EVT;
  std::vector<std::string> records;  // JSON objects WITHOUT the "k" field
  uint32_t minSeq = 0;
  uint32_t maxSeq = 0;
};

struct Plan {
  Batch batch;          // records of `kind` with seq > acked, oldest first, <= max
  uint32_t newScanFrom; // first offset that still holds an unacked record (any kind)
  uint32_t pending[kKinds] = {0, 0, 0};  // unacked records per kind (backlog)
};

Plan plan(LineSource& src, const SyncIndex& idx, Kind kind, size_t maxRecords);

// Request bodies for the API (docs/PROTOCOL.md, HTTP API).
std::string eventsBody(const char* deviceId, const Batch& b);
std::string lockBody(const char* deviceId, const Batch& b);
std::string tapBody(const char* deviceId, const std::string& record);  // single tap

// Parses {"acked_seq": N}. Returns false if missing.
bool parseAckedSeq(const char* json, uint32_t& acked);

}  // namespace sync
}  // namespace sb
