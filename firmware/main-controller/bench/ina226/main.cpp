// Bench: both INA226 (load 0x40, solar 0x41, 0.01 ohm shunts). Compare with a
// multimeter and fill the power table in TEST_RESULTS.md.
#include "../bench_common.h"
#include "i2c_devices.h"

sb::Ina226 g_load, g_solar;

void setup() {
  bench::begin("ina226");
  bench::i2cBegin();
  Serial.printf("load  INA 0x%02X: %s\n", I2C_ADDR_INA_LOAD,
                g_load.begin(Wire, I2C_ADDR_INA_LOAD, cfg::kShuntOhms, cfg::kInaMaxCurrentA) ? "ok" : "NOT FOUND");
  Serial.printf("solar INA 0x%02X: %s\n", I2C_ADDR_INA_SOLAR,
                g_solar.begin(Wire, I2C_ADDR_INA_SOLAR, cfg::kShuntOhms, cfg::kInaMaxCurrentA) ? "ok" : "NOT FOUND");
}

void loop() {
  const float v = g_load.busVolts();
  const float il = g_load.currentMa();
  const float vs = g_solar.busVolts();
  const float is = g_solar.currentMa();
  Serial.printf("battery %.2f V  load %.0f mA (%.1f W)  |  solar %.2f V %.0f mA (%.1f W)\n", v, il, v * il / 1000.f, vs,
                is, vs * is / 1000.f);
  delay(1000);
}
