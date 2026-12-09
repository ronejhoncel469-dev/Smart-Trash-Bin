// Shared helpers for the main-controller bench sketches (docs/BENCH_TESTS.md).
// Each sketch tests ONE module so a wiring fault is easy to find.
#pragma once

#include <Arduino.h>
#include <Wire.h>

#include "config.h"
#include "pins.h"

namespace bench {
constexpr uint32_t kBaud = 115200;
constexpr uint32_t kI2cHz = 100000;

inline void begin(const char* name) {
  Serial.begin(kBaud);
  delay(500);
  Serial.printf("\n=== bench: %s ===\n", name);
}

inline void i2cBegin() { Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, kI2cHz); }

// Reads one line from USB serial (non-blocking). Returns true when a line is ready.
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
