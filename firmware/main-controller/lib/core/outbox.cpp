#include "outbox.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace sb {

void Outbox::push(proto::MsgType type, uint32_t seq, const char* line) {
  if (count_ == kCapacity) {
    memmove(&items_[0], &items_[1], sizeof(Item) * (kCapacity - 1));
    --count_;
    ++dropped_;
  }
  Item& it = items_[count_++];
  it = Item();
  it.type = type;
  it.seq = seq;
  size_t n = 0;
  for (; line[n] && line[n] != '\n' && n < proto::kMaxLine; ++n) it.line[n] = line[n];
  it.line[n] = '\0';
}

bool Outbox::remove(proto::MsgType type, uint32_t seq) {
  for (size_t i = 0; i < count_; ++i) {
    if (items_[i].type == type && items_[i].seq == seq) {
      memmove(&items_[i], &items_[i + 1], sizeof(Item) * (count_ - i - 1));
      --count_;
      return true;
    }
  }
  return false;
}

Outbox::Item* Outbox::next(uint32_t nowMs, uint32_t retryMs, InFlightFn inFlight, void* ctx) {
  for (size_t i = 0; i < count_; ++i) {
    Item& it = items_[i];
    if (inFlight && inFlight(it.type, it.seq, ctx)) continue;
    if (!it.tried || static_cast<uint32_t>(nowMs - it.lastTryMs) >= retryMs) return &it;
  }
  return nullptr;
}

void Outbox::markTried(Item* it, uint32_t nowMs) {
  if (it == nullptr) return;
  it->tried = true;
  it->lastTryMs = nowMs;
}

size_t Outbox::serialize(char* out, size_t cap) const {
  size_t n = 0;
  if (cap) out[0] = '\0';
  for (size_t i = 0; i < count_; ++i) {
    const int w = snprintf(out + n, cap - n, "%s %lu %s\n", proto::typeName(items_[i].type),
                           static_cast<unsigned long>(items_[i].seq), items_[i].line);
    if (w < 0 || static_cast<size_t>(w) >= cap - n) break;
    n += static_cast<size_t>(w);
  }
  return n;
}

size_t Outbox::deserialize(const char* text) {
  count_ = 0;
  size_t loaded = 0;
  while (text && *text) {
    size_t len = 0;
    while (text[len] && text[len] != '\n') ++len;
    // "<TYPE> <seq> <line>"
    const char* sp1 = static_cast<const char*>(memchr(text, ' ', len));
    if (sp1 != nullptr) {
      const char* rest = sp1 + 1;
      const char* sp2 = static_cast<const char*>(memchr(rest, ' ', len - (rest - text)));
      if (sp2 != nullptr) {
        const proto::MsgType t = proto::typeFromName(text, static_cast<size_t>(sp1 - text));
        const uint32_t seq = static_cast<uint32_t>(strtoul(rest, nullptr, 10));
        const size_t lineLen = len - static_cast<size_t>(sp2 + 1 - text);
        if (t != proto::MsgType::UNKNOWN && lineLen <= proto::kMaxLine) {
          char line[proto::kMaxLine + 1];
          memcpy(line, sp2 + 1, lineLen);
          line[lineLen] = '\0';
          proto::Frame f;
          // Only keep lines that still parse (protects against a torn write).
          if (proto::parseLine(line, lineLen, f) == proto::ParseError::OK && f.type == t &&
              f.seq == seq) {
            push(t, seq, line);
            ++loaded;
          }
        }
      }
    }
    text += len;
    if (*text == '\n') ++text;
  }
  return loaded;
}

}  // namespace sb
