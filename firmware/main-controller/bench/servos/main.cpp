// Bench: both MG996R servos. Runs one full sort cycle per compartment, then
// accepts "m <deg>" / "f <deg>" to fine-tune angles for the cloud config.
#include "../bench_common.h"
#include "actuators.h"

sb::ServoPwm g_main, g_flap;
sb::Mechanism g_mech(g_main, g_flap);

void setup() {
  bench::begin("servos");
  g_main.begin(PIN_SERVO_MAIN, cfg::kServoMinUs, cfg::kServoMaxUs);
  g_flap.begin(PIN_SERVO_FLAP, cfg::kServoMinUs, cfg::kServoMaxUs);
  sb::MechanismConfig c{};
  for (int i = 0; i < 4; ++i) c.angle[i] = cfg::kServoAngle[i];
  c.home = cfg::kServoHomeDeg;
  c.flapLevel = cfg::kFlapLevelDeg;
  c.flapTilt = cfg::kFlapTiltDeg;
  c.settleMs = cfg::kServoSettleMs;
  c.holdMs = cfg::kFlapHoldMs;
  g_mech.setConfig(c);
  g_mech.parkNow();
  Serial.println("Sorting into compartments 1..4 (plastic, paper, metal, unknown)");
  for (uint8_t comp = 1; comp <= 4; ++comp) {
    const uint32_t t0 = millis();
    g_mech.start(comp, t0);
    while (g_mech.update(millis())) delay(5);
    Serial.printf("compartment %u: cycle %lu ms\n", comp, static_cast<unsigned long>(millis() - t0));
  }
  Serial.println("Commands: m <deg> (main servo), f <deg> (flap servo), d (detach)");
}

void loop() {
  String line;
  if (!bench::readLine(line)) return;
  if (line == "d") {
    g_main.detach();
    g_flap.detach();
    Serial.println("detached");
  } else if (line.length() > 2 && (line[0] == 'm' || line[0] == 'f')) {
    const int deg = line.substring(2).toInt();
    (line[0] == 'm' ? g_main : g_flap).write(static_cast<uint16_t>(constrain(deg, 0, 180)));
    Serial.printf("%s servo -> %d deg\n", line[0] == 'm' ? "main" : "flap", deg);
  }
}
