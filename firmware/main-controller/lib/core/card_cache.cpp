#include "card_cache.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace sb {

void CardCache::normalizeUid(const char* in, char* out, size_t cap) {
  size_t n = 0;
  for (; in && *in && n + 1 < cap; ++in) {
    char c = *in;
    if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')) out[n++] = c;
  }
  if (cap) out[n] = '\0';
}

const CardEntry* CardCache::find(const char* uid) const {
  char norm[proto::kUidLen];
  normalizeUid(uid, norm, sizeof(norm));
  if (norm[0] == '\0') return nullptr;
  for (size_t i = 0; i < count_; ++i) {
    if (strcmp(cards_[i].uid, norm) == 0) return &cards_[i];
  }
  return nullptr;
}

CardEntry* CardCache::findMutable(const char* uid) {
  return const_cast<CardEntry*>(static_cast<const CardCache*>(this)->find(uid));
}

void CardCache::beginUpdate(uint32_t version, uint32_t /*expectedCount*/) {
  staging_ = true;
  stageOverflow_ = false;
  stagedCount_ = 0;
  stagedVersion_ = version;
}

static Role roleFrom(const char* s) {
  if (strcmp(s, "admin") == 0) return Role::ADMIN;
  if (strcmp(s, "student") == 0) return Role::STUDENT;
  return Role::NONE;
}

bool CardCache::stage(const proto::CardMsg& m) {
  if (!staging_) return false;
  if (stagedCount_ >= kMaxCards) {
    stageOverflow_ = true;
    return false;
  }
  CardEntry& e = staged_[stagedCount_];
  e = CardEntry();
  normalizeUid(m.uid, e.uid, sizeof(e.uid));
  proto::copyStr(e.userRef, sizeof(e.userRef), m.userRef);
  proto::copyStr(e.name, sizeof(e.name), m.name);
  e.role = roleFrom(m.role);
  e.points = m.points;
  e.progress = m.progress;
  if (e.uid[0] == '\0' || e.role == Role::NONE) return false;
  ++stagedCount_;
  return true;
}

bool CardCache::commit(uint32_t version, uint32_t count) {
  if (!staging_ || stageOverflow_ || version != stagedVersion_ || count != stagedCount_) {
    staging_ = false;
    return false;
  }
  memcpy(cards_, staged_, sizeof(CardEntry) * stagedCount_);
  count_ = stagedCount_;
  version_ = version;
  staging_ = false;
  return true;
}

void CardCache::addCountedItem(const char* uid, uint8_t itemsPerPoint) {
  CardEntry* e = findMutable(uid);
  if (e == nullptr || itemsPerPoint == 0) return;
  e->progress++;
  if (e->progress >= itemsPerPoint) {
    e->progress = 0;
    e->points++;
  }
}

bool CardCache::add(const CardEntry& e) {
  if (count_ >= kMaxCards) return false;
  cards_[count_] = e;
  normalizeUid(e.uid, cards_[count_].uid, sizeof(cards_[count_].uid));
  ++count_;
  return true;
}

size_t CardCache::serialize(char* out, size_t cap) const {
  size_t n = 0;
  int w = snprintf(out, cap, "v=%lu\n", static_cast<unsigned long>(version_));
  if (w < 0 || static_cast<size_t>(w) >= cap) return 0;
  n = static_cast<size_t>(w);
  for (size_t i = 0; i < count_; ++i) {
    const CardEntry& e = cards_[i];
    w = snprintf(out + n, cap - n, "%s|%s|%s|%s|%lu|%u\n", e.uid, e.userRef, e.name,
                 e.role == Role::ADMIN ? "admin" : "student", static_cast<unsigned long>(e.points),
                 static_cast<unsigned>(e.progress));
    if (w < 0 || static_cast<size_t>(w) >= cap - n) return 0;  // does not fit
    n += static_cast<size_t>(w);
  }
  return n;
}

bool CardCache::deserialize(const char* text) {
  if (text == nullptr || strncmp(text, "v=", 2) != 0) return false;
  const uint32_t version = static_cast<uint32_t>(strtoul(text + 2, nullptr, 10));
  const char* p = strchr(text, '\n');
  beginUpdate(version, 0);
  char line[128];
  while (p && *p) {
    if (*p == '\n') ++p;
    size_t len = 0;
    while (p[len] && p[len] != '\n') ++len;
    if (len == 0) {
      if (!p[len]) break;
      continue;
    }
    if (len >= sizeof(line)) {
      abortUpdate();
      return false;
    }
    memcpy(line, p, len);
    line[len] = '\0';
    p += len;
    // split on '|'
    char* parts[6] = {};
    size_t np = 0;
    char* s = line;
    parts[np++] = s;
    for (; *s && np < 6; ++s) {
      if (*s == '|') {
        *s = '\0';
        parts[np++] = s + 1;
      }
    }
    if (np != 6) {
      abortUpdate();
      return false;
    }
    proto::CardMsg m;
    proto::copyStr(m.uid, sizeof(m.uid), parts[0]);
    proto::copyStr(m.userRef, sizeof(m.userRef), parts[1]);
    proto::copyStr(m.name, sizeof(m.name), parts[2]);
    proto::copyStr(m.role, sizeof(m.role), parts[3]);
    m.points = static_cast<uint32_t>(strtoul(parts[4], nullptr, 10));
    m.progress = static_cast<uint8_t>(strtoul(parts[5], nullptr, 10));
    stage(m);
  }
  return commit(version, static_cast<uint32_t>(stagedCount_));
}

}  // namespace sb
