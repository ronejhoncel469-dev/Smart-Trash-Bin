// Bench: I2C bus scan. Expected: 0x20 PCF8574, 0x27 LCD, 0x40 + 0x41 INA226.
#include "../bench_common.h"

void setup() {
  bench::begin("i2c_scan");
  bench::i2cBegin();
}

void loop() {
  int found = 0;
  for (uint8_t a = 1; a < 127; ++a) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      const char* what = a == I2C_ADDR_PCF8574     ? "PCF8574 LEDs"
                         : a == I2C_ADDR_LCD       ? "LCD backpack"
                         : a == I2C_ADDR_INA_LOAD  ? "INA226 load/battery"
                         : a == I2C_ADDR_INA_SOLAR ? "INA226 solar"
                                                   : "unknown";
      Serial.printf("0x%02X  %s\n", a, what);
      ++found;
    }
  }
  Serial.printf("%d device(s)\n\n", found);
  delay(3000);
}
