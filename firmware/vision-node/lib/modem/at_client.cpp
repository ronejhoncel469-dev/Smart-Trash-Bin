#include "at_client.h"

#include <string.h>

#include "at_parse.h"

namespace sb {
namespace at {

namespace {
bool before(uint32_t now, uint32_t deadline) { return static_cast<int32_t>(deadline - now) > 0; }
}  // namespace

int AtClient::readByte(uint32_t deadline) {
  for (;;) {
    const int c = s_.read();
    if (c >= 0) return c;
    if (!before(s_.millis(), deadline)) return -1;
    s_.idle();
  }
}

bool AtClient::readLine(char* out, size_t cap, uint32_t deadline) {
  for (;;) {
    const int c = readByte(deadline);
    if (c < 0) return false;
    if (c == '\r') continue;
    if (c == '\n') {
      line_[partial_] = '\0';
      const size_t n = partial_;
      partial_ = 0;
      if (n == 0) continue;  // skip blank lines
      size_t i = 0;
      for (; i + 1 < cap && i < n; ++i) out[i] = line_[i];
      if (cap) out[i] = '\0';
      return true;
    }
    if (partial_ + 1 < kLineMax) line_[partial_++] = static_cast<char>(c);
  }
}

void AtClient::sendRaw(const char* data, size_t len) {
  s_.write(reinterpret_cast<const uint8_t*>(data), len);
}

void AtClient::sendCmd(const char* cmd) {
  sendRaw(cmd, strlen(cmd));
  sendRaw("\r", 1);
}

Result AtClient::command(const char* cmd, uint32_t timeoutMs, const char* capturePrefix, char* out,
                         size_t outCap) {
  poll();  // flush stale URCs first
  lastError_[0] = '\0';
  sendCmd(cmd);
  const uint32_t deadline = s_.millis() + timeoutMs;
  bool captured = false;
  char line[kLineMax];
  while (readLine(line, sizeof(line), deadline)) {
    switch (classify(line)) {
      case LineKind::OK:
        return Result::OK;
      case LineKind::ERROR:
      case LineKind::CME_ERROR:
      case LineKind::CMS_ERROR: {
        size_t i = 0;
        for (; line[i] && i + 1 < sizeof(lastError_); ++i) lastError_[i] = line[i];
        lastError_[i] = '\0';
        return Result::ERROR;
      }
      default:
        if (strcmp(line, cmd) == 0) break;  // echo (if ATE0 not yet applied)
        if (!captured && capturePrefix && startsWith(line, capturePrefix)) {
          captured = true;
          if (out && outCap) {
            size_t i = 0;
            for (; line[i] && i + 1 < outCap; ++i) out[i] = line[i];
            out[i] = '\0';
          }
        } else if (urc_) {
          urc_(line, urcCtx_);
        }
        break;
    }
  }
  return Result::TIMEOUT;
}

bool AtClient::waitLine(const char* prefix, uint32_t timeoutMs, char* out, size_t outCap) {
  const uint32_t deadline = s_.millis() + timeoutMs;
  char line[kLineMax];
  while (readLine(line, sizeof(line), deadline)) {
    if (startsWith(line, prefix)) {
      if (out && outCap) {
        size_t i = 0;
        for (; line[i] && i + 1 < outCap; ++i) out[i] = line[i];
        out[i] = '\0';
      }
      return true;
    }
    const LineKind k = classify(line);
    if (k == LineKind::ERROR || k == LineKind::CME_ERROR || k == LineKind::CMS_ERROR) {
      size_t i = 0;
      for (; line[i] && i + 1 < sizeof(lastError_); ++i) lastError_[i] = line[i];
      lastError_[i] = '\0';
      return false;
    }
    if (k != LineKind::OK && urc_) urc_(line, urcCtx_);
  }
  return false;
}

bool AtClient::waitPrompt(char c, uint32_t timeoutMs) {
  const uint32_t deadline = s_.millis() + timeoutMs;
  for (;;) {
    const int b = readByte(deadline);
    if (b < 0) return false;
    if (b == c) return true;
  }
}

bool AtClient::readBytes(char* buf, size_t n, uint32_t timeoutMs) {
  const uint32_t deadline = s_.millis() + timeoutMs;
  for (size_t i = 0; i < n; ++i) {
    const int b = readByte(deadline);
    if (b < 0) return false;
    buf[i] = static_cast<char>(b);
  }
  return true;
}

void AtClient::poll() {
  char line[kLineMax];
  // Non-blocking: deadline = now.
  while (readLine(line, sizeof(line), s_.millis())) {
    if (urc_) urc_(line, urcCtx_);
  }
}

}  // namespace at
}  // namespace sb
