#include "sensors_io.h"

#include <MFRC522.h>
#include <SPI.h>

#include "sb_fusion.h"

namespace sb {

// ---------------- Ultrasonic ------------------------------------------------------------
void Ultrasonic::begin(uint8_t trig, uint8_t echo, uint32_t timeoutUs) {
  trig_ = trig;
  echo_ = echo;
  timeoutUs_ = timeoutUs;
  pinMode(trig_, OUTPUT);
  digitalWrite(trig_, LOW);
  pinMode(echo_, INPUT);  // GPIO34-39 are input-only, no internal pull-ups
}

float Ultrasonic::pingCm() {
  digitalWrite(trig_, LOW);
  delayMicroseconds(2);
  digitalWrite(trig_, HIGH);
  delayMicroseconds(10);
  digitalWrite(trig_, LOW);
  const unsigned long us = pulseIn(echo_, HIGH, timeoutUs_);
  if (us == 0) return -1.f;
  return fusion::echoUsToCm(static_cast<uint32_t>(us));
}

// ---------------- RC522 -------------------------------------------------------------------------
namespace {
MFRC522* g_mfrc = nullptr;
}

bool Rfid::begin(int sck, int miso, int mosi, int ss, int rstPin) {
  SPI.begin(sck, miso, mosi, ss);
  const uint8_t rst = rstPin < 0 ? MFRC522::UNUSED_PIN : static_cast<uint8_t>(rstPin);
  static MFRC522 mfrc(static_cast<uint8_t>(ss), rst);
  g_mfrc = &mfrc;
  g_mfrc->PCD_Init();
  delay(5);
  const uint8_t v = version();
  ok_ = (v != 0x00 && v != 0xFF);
  return ok_;
}

uint8_t Rfid::version() {
  if (g_mfrc == nullptr) return 0;
  return g_mfrc->PCD_ReadRegister(MFRC522::VersionReg);
}

bool Rfid::healthCheck() {
  const uint8_t v = version();
  if (v == 0x00 || v == 0xFF) {
    g_mfrc->PCD_Init();
    delay(5);
    const uint8_t v2 = version();
    ok_ = (v2 != 0x00 && v2 != 0xFF);
  } else {
    ok_ = true;
  }
  return ok_;
}

bool Rfid::poll(char* uidHex, size_t cap) {
  if (g_mfrc == nullptr) return false;
  if (!g_mfrc->PICC_IsNewCardPresent() || !g_mfrc->PICC_ReadCardSerial()) return false;
  static const char hex[] = "0123456789ABCDEF";
  size_t n = 0;
  for (uint8_t i = 0; i < g_mfrc->uid.size && n + 2 < cap; ++i) {
    uidHex[n++] = hex[g_mfrc->uid.uidByte[i] >> 4];
    uidHex[n++] = hex[g_mfrc->uid.uidByte[i] & 0x0F];
  }
  uidHex[n] = '\0';
  g_mfrc->PICC_HaltA();
  g_mfrc->PCD_StopCrypto1();
  return n > 0;
}

}  // namespace sb
