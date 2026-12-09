// Local RFID card cache with atomic list replacement (CARDBEGIN..CARDEND).
// Pure C++ (host-tested). Persisted to LittleFS by the link task.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sb_messages.h"

namespace sb {

enum class Role : uint8_t { NONE, STUDENT, ADMIN };

struct CardEntry {
  char uid[proto::kUidLen] = {};
  char userRef[proto::kRefLen] = {};
  char name[proto::kNameLen] = {};
  Role role = Role::NONE;
  uint32_t points = 0;
  uint8_t progress = 0;
};

class CardCache {
 public:
  static constexpr size_t kMaxCards = 256;

  // Normalises a UID: uppercase hex, no separators.
  static void normalizeUid(const char* in, char* out, size_t cap);

  const CardEntry* find(const char* uid) const;
  CardEntry* findMutable(const char* uid);
  size_t size() const { return count_; }
  uint32_t version() const { return version_; }

  // ---- atomic replace ---------------------------------------------------------
  void beginUpdate(uint32_t version, uint32_t expectedCount);
  bool stage(const proto::CardMsg& m);  // false if staging overflowed / not begun
  // Swaps the staged list in when the count matches. Returns true on success.
  bool commit(uint32_t version, uint32_t count);
  void abortUpdate() { staging_ = false; }
  bool updating() const { return staging_; }

  // Local tally after a counted item (server stays the authority).
  void addCountedItem(const char* uid, uint8_t itemsPerPoint);

  // Persistence: one card per line "uid|ref|name|role|points|progress",
  // first line "v=<version>".
  size_t serialize(char* out, size_t cap) const;
  bool deserialize(const char* text);

  // Test helper
  bool add(const CardEntry& e);

 private:
  CardEntry cards_[kMaxCards];
  size_t count_ = 0;
  uint32_t version_ = 0;

  CardEntry staged_[kMaxCards];
  size_t stagedCount_ = 0;
  uint32_t stagedVersion_ = 0;
  bool staging_ = false;
  bool stageOverflow_ = false;
};

}  // namespace sb
