// Persistent outbox for EVT / LOCK / TAP frames that must survive a reboot
// until the S3 ACKs them. Pure C++ (host-tested); the link task saves the
// serialised form to LittleFS after every change.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sb_protocol.h"

namespace sb {

class Outbox {
 public:
  static constexpr size_t kCapacity = 100;

  struct Item {
    proto::MsgType type = proto::MsgType::UNKNOWN;
    uint32_t seq = 0;
    uint32_t lastTryMs = 0;
    bool tried = false;
    char line[proto::kMaxLine + 1] = {};
  };

  // Appends a ready-built frame line. When full, the OLDEST item is dropped
  // (counted in dropped()) so new events are never refused.
  void push(proto::MsgType type, uint32_t seq, const char* line);
  // Removes the item acknowledged by the S3. Returns true if found.
  bool remove(proto::MsgType type, uint32_t seq);

  // Next item that should be (re)sent now: never tried, or last try at least
  // retryMs ago. Skips items for which `inFlight` returns true.
  using InFlightFn = bool (*)(proto::MsgType type, uint32_t seq, void* ctx);
  Item* next(uint32_t nowMs, uint32_t retryMs, InFlightFn inFlight, void* ctx);
  void markTried(Item* it, uint32_t nowMs);

  size_t size() const { return count_; }
  uint32_t dropped() const { return dropped_; }
  const Item& at(size_t i) const { return items_[i]; }
  void clear() { count_ = 0; }

  // One frame per line: "<TYPE> <seq> <frame without newline>\n".
  size_t serialize(char* out, size_t cap) const;
  size_t deserialize(const char* text);  // returns number of items loaded

 private:
  Item items_[kCapacity];
  size_t count_ = 0;
  uint32_t dropped_ = 0;
};

}  // namespace sb
