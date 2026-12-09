// Bench: 20x4 I2C LCD (PCF8574 backpack). Fills all 4 rows, then blinks the backlight.
#include "../bench_common.h"
#include "i2c_devices.h"

sb::Lcd2004 g_lcd;

void setup() {
  bench::begin("lcd");
  bench::i2cBegin();
  if (!g_lcd.begin(Wire, I2C_ADDR_LCD)) {
    Serial.printf("LCD not found at 0x%02X: run bench_i2c_scan (0x27 or 0x3F)\n", I2C_ADDR_LCD);
    return;
  }
  g_lcd.printRow(0, "Smart Bin bench");
  g_lcd.printRow(1, "Row 2: 0123456789AB");
  g_lcd.printRow(2, "Row 3: abcdefghijkl");
  g_lcd.printRow(3, "Row 4: contrast ok?");
  Serial.println("LCD written. Adjust the contrast pot if the rows are blank.");
}

void loop() {
  static bool on = true;
  delay(2000);
  on = !on;
  g_lcd.backlight(on);
  Serial.printf("backlight %s\n", on ? "on" : "off");
}
