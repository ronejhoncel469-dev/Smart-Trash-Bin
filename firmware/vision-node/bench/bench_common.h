// Shared helpers for the vision-node bench sketches (docs/BENCH_TESTS.md).
#pragma once

#include <Arduino.h>

#include "config.h"
#include "pins.h"

namespace bench {
constexpr uint32_t kBaud = 115200;

inline void begin(const char* name) {
  Serial.begin(kBaud);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);  // USB CDC: wait briefly for the monitor
  Serial.printf("\n=== bench: %s ===\n", name);
}

inline bool readLine(String& out) {
  static String buf;
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') continue;
    if (c == '\n') {
      out = buf;
      buf = "";
      out.trim();
      return true;
    }
    buf += c;
  }
  return false;
}
}  // namespace bench
