// HC-SR04 ultrasonic sensors and the RC522 RFID reader.
#pragma once

#include <Arduino.h>

namespace sb {

class Ultrasonic {
 public:
  void begin(uint8_t trig, uint8_t echo, uint32_t timeoutUs);
  // One ping; returns distance in cm, or -1 on timeout.
  float pingCm();

 private:
  uint8_t trig_ = 0, echo_ = 0;
  uint32_t timeoutUs_ = 30000;
};

class Rfid {
 public:
  // rstPin < 0 means RST is hard-wired (RC522 RST tied to 3V3).
  bool begin(int sck, int miso, int mosi, int ss, int rstPin);
  // Returns true and fills uidHex (uppercase, no separators) when a NEW card
  // is presented.
  bool poll(char* uidHex, size_t cap);
  // Re-initialises the reader if it stopped answering (call ~every minute).
  bool healthCheck();
  uint8_t version();

 private:
  bool ok_ = false;
};

}  // namespace sb
