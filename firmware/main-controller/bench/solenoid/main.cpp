// Bench: 12 V solenoid lock through the MOSFET. Type "o" to open for kUnlockMs.
// The driver's hard cap must cut it off even if asked for longer ("o 9000").
#include "../bench_common.h"
#include "actuators.h"

sb::Solenoid g_lock;
bool servosBusy() { return false; }

void setup() {
  bench::begin("solenoid");
  g_lock.begin(PIN_SOLENOID, cfg::kSolenoidHardCapMs, servosBusy);
  Serial.println("Commands: o (open), o <ms> (test the hard cap)");
}

void loop() {
  static bool wasOn = false;
  static uint32_t onAt = 0;
  String line;
  if (bench::readLine(line) && line.startsWith("o")) {
    const uint32_t ms = line.length() > 2 ? static_cast<uint32_t>(line.substring(2).toInt()) : cfg::kUnlockMs;
    onAt = millis();
    Serial.printf("open for %lu ms requested: %s\n", static_cast<unsigned long>(ms),
                  g_lock.open(ms, onAt) ? "ON" : "refused");
  }
  g_lock.update(millis());
  if (wasOn && !g_lock.isOn()) {
    Serial.printf("solenoid OFF after %lu ms\n", static_cast<unsigned long>(millis() - onAt));
  }
  wasOn = g_lock.isOn();
  delay(5);
}
