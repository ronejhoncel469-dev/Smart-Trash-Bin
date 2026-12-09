// Bench: active buzzer patterns (TAP, OK, ERROR, ALERT, UNLOCK), one per 2 s.
#include "../bench_common.h"
#include "actuators.h"

sb::Buzzer g_buzzer;
constexpr uint32_t kGapMs = 2000;

void setup() {
  bench::begin("buzzer");
  g_buzzer.begin(PIN_BUZZER);
}

void loop() {
  static uint8_t i = 0;
  static uint32_t next = 0;
  const sb::BuzzPattern pats[] = {sb::BuzzPattern::TAP, sb::BuzzPattern::OK, sb::BuzzPattern::ERROR,
                                  sb::BuzzPattern::ALERT, sb::BuzzPattern::UNLOCK};
  const char* const names[] = {"TAP", "OK", "ERROR", "ALERT", "UNLOCK"};
  if (millis() >= next) {
    next = millis() + kGapMs;
    Serial.printf("pattern %s\n", names[i]);
    g_buzzer.play(pats[i], millis());
    i = (i + 1) % 5;
  }
  g_buzzer.update(millis());
  delay(2);
}
