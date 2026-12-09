// Bench: PCF8574 LED panel (active-low). Lights each "full" LED, then R, G, B.
#include "../bench_common.h"
#include "i2c_devices.h"

sb::Pcf8574 g_pcf;
sb::LedPanel g_leds(g_pcf);
constexpr uint32_t kStepMs = 700;

void setup() {
  bench::begin("pcf8574");
  bench::i2cBegin();
  if (!g_pcf.begin(Wire, I2C_ADDR_PCF8574)) Serial.printf("PCF8574 not found at 0x%02X\n", I2C_ADDR_PCF8574);
  g_leds.begin();
}

void loop() {
  for (uint8_t i = 0; i < 4; ++i) {
    Serial.printf("full LED %u\n", i + 1);
    g_leds.allOff();
    g_leds.full(i, true);
    delay(kStepMs);
  }
  const bool rgb[3][3] = {{true, false, false}, {false, true, false}, {false, false, true}};
  const char* const names[3] = {"red", "green", "blue"};
  for (int i = 0; i < 3; ++i) {
    Serial.printf("RGB %s\n", names[i]);
    g_leds.allOff();
    g_leds.rgb(rgb[i][0], rgb[i][1], rgb[i][2]);
    delay(kStepMs);
  }
  g_leds.allOff();
}
