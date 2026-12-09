// Link-layer helpers shared by both boards: ACK/resend tracking and the
// PING/PONG heartbeat monitor. Time is injected (ms), so everything is
// host-testable.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sb_protocol.h"

namespace sb {
namespace proto {

// Tracks frames that are waiting for an ACK.
// Rule (docs/PROTOCOL.md): no ACK within ackTimeoutMs -> resend once;
// still no ACK after another ackTimeoutMs -> give up and report failure.
template <size_t N>
class AckTracker {
 public:
  struct Entry {
    bool used = false;
    MsgType type = MsgType::UNKNOWN;
    uint32_t seq = 0;
    uint32_t sentAt = 0;
    uint8_t retries = 0;
    size_t len = 0;
    char line[kMaxLine + 1] = {};
  };

  using SendFn = void (*)(const char* line, size_t len, void* ctx);
  using FailFn = void (*)(const Entry& e, void* ctx);

  explicit AckTracker(uint32_t ackTimeoutMs = 500, uint8_t maxResends = 1)
      : timeout_(ackTimeoutMs), maxResends_(maxResends) {}

  // Returns false if every slot is busy (caller should keep the message queued).
  bool add(MsgType type, uint32_t seq, const char* line, size_t len, uint32_t nowMs) {
    if (len > kMaxLine) return false;
    for (auto& e : slots_) {
      if (!e.used) {
        e.used = true;
        e.type = type;
        e.seq = seq;
        e.sentAt = nowMs;
        e.retries = 0;
        e.len = len;
        memcpy(e.line, line, len);
        e.line[len] = '\0';
        return true;
      }
    }
    return false;
  }

  // Matches by seq and (if known) type. Returns true if something was acked.
  bool onAck(uint32_t seq, MsgType type) {
    for (auto& e : slots_) {
      if (e.used && e.seq == seq && (type == MsgType::UNKNOWN || e.type == type)) {
        e.used = false;
        return true;
      }
    }
    return false;
  }

  // Call often. Resends or fails timed-out entries. Returns number failed.
  size_t poll(uint32_t nowMs, SendFn send, FailFn fail, void* ctx) {
    size_t failed = 0;
    for (auto& e : slots_) {
      if (!e.used || static_cast<uint32_t>(nowMs - e.sentAt) < timeout_) continue;
      if (e.retries < maxResends_) {
        e.retries++;
        e.sentAt = nowMs;
        if (send) send(e.line, e.len, ctx);
      } else {
        e.used = false;
        failed++;
        if (fail) fail(e, ctx);
      }
    }
    return failed;
  }

  bool pending(uint32_t seq, MsgType type) const {
    for (const auto& e : slots_) {
      if (e.used && e.seq == seq && e.type == type) return true;
    }
    return false;
  }

  size_t inFlight() const {
    size_t n = 0;
    for (const auto& e : slots_) n += e.used ? 1 : 0;
    return n;
  }

  bool full() const { return inFlight() == N; }
  void clear() {
    for (auto& e : slots_) e.used = false;
  }

 private:
  Entry slots_[N];
  uint32_t timeout_;
  uint8_t maxResends_;
};

// Heartbeat: main sends PING every pingIntervalMs; each PING not answered by a
// PONG before the next PING counts as missed. `missedLimit` consecutive misses
// => camera faulty (refuse items). Any PONG clears the fault.
class PongMonitor {
 public:
  explicit PongMonitor(uint8_t missedLimit = 3) : limit_(missedLimit) {}

  void onPingSent(uint32_t seq) {
    if (awaiting_) {
      if (missed_ < 255) missed_++;
    }
    awaiting_ = true;
    lastPingSeq_ = seq;
  }

  void onPong(uint32_t /*seq*/) {
    awaiting_ = false;
    missed_ = 0;
  }

  bool faulty() const { return missed_ >= limit_; }
  uint8_t missed() const { return missed_; }

 private:
  uint8_t limit_;
  uint8_t missed_ = 0;
  bool awaiting_ = false;
  uint32_t lastPingSeq_ = 0;
};

}  // namespace proto
}  // namespace sb
