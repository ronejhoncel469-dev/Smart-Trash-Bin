// Small, testable AT-command layer: send a command, collect lines until
// OK / ERROR / +CME ERROR / timeout, wait for URCs and prompts, read raw bytes.
// The serial port is abstracted (AtStream) so the whole modem driver runs on
// the host against a scripted fake modem.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sb {
namespace at {

class AtStream {
 public:
  virtual ~AtStream() = default;
  virtual size_t write(const uint8_t* data, size_t len) = 0;
  virtual int read() = 0;  // -1 when nothing is available
  virtual uint32_t millis() = 0;
  virtual void idle() {}   // called while waiting (vTaskDelay / feed WDT)
};

enum class Result : uint8_t { OK, ERROR, TIMEOUT };

class AtClient {
 public:
  static constexpr size_t kLineMax = 256;
  using UrcFn = void (*)(const char* line, void* ctx);

  explicit AtClient(AtStream& s) : s_(s) {}
  void onUrc(UrcFn fn, void* ctx) {
    urc_ = fn;
    urcCtx_ = ctx;
  }

  // Sends "<cmd>\r" and waits for the final result. If `capturePrefix` is
  // given, the first line starting with it is copied into `out`.
  Result command(const char* cmd, uint32_t timeoutMs, const char* capturePrefix = nullptr,
                 char* out = nullptr, size_t outCap = 0);

  // Waits for a line starting with `prefix` (other lines go to the URC hook).
  bool waitLine(const char* prefix, uint32_t timeoutMs, char* out = nullptr, size_t outCap = 0);
  // Waits for a single prompt character (e.g. '>' for AT+CMGS), no newline.
  bool waitPrompt(char c, uint32_t timeoutMs);
  // Reads exactly n raw bytes (e.g. HTTPREAD payload).
  bool readBytes(char* buf, size_t n, uint32_t timeoutMs);

  void sendRaw(const char* data, size_t len);
  void sendCmd(const char* cmd);  // "<cmd>\r" without waiting
  // Drains anything pending and passes complete lines to the URC hook.
  void poll();

  const char* lastError() const { return lastError_; }

 private:
  // Reads one line (without CR/LF). Returns false on timeout.
  bool readLine(char* out, size_t cap, uint32_t deadline);
  int readByte(uint32_t deadline);

  AtStream& s_;
  UrcFn urc_ = nullptr;
  void* urcCtx_ = nullptr;
  char line_[kLineMax] = {};
  char lastError_[48] = {};
  size_t partial_ = 0;
};

}  // namespace at
}  // namespace sb
