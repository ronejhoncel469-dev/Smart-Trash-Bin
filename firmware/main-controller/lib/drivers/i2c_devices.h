// I2C peripherals on the main controller: PCF8574 LED expander, 20x4 LCD
// (HD44780 behind a PCF8574 backpack), INA226 power monitors.
// The caller owns Wire.begin() and must serialise bus access (one task).
#pragma once

#include <Arduino.h>
#include <Wire.h>

namespace sb {

// ---------------- PCF8574 ----------------------------------------------------
class Pcf8574 {
 public:
  bool begin(TwoWire& w, uint8_t addr, uint8_t initial = 0xFF);
  bool write(uint8_t value);
  bool setBit(uint8_t bit, bool high);
  uint8_t value() const { return shadow_; }
  bool present() const { return ok_; }

 private:
  TwoWire* w_ = nullptr;
  uint8_t addr_ = 0;
  uint8_t shadow_ = 0xFF;
  bool ok_ = false;
};

// LEDs on the PCF8574: 4 red "full" LEDs + common-anode RGB, all ACTIVE-LOW.
class LedPanel {
 public:
  explicit LedPanel(Pcf8574& pcf) : pcf_(pcf) {}
  void begin();                       // everything off (all bits HIGH)
  void full(uint8_t index, bool on);  // index 0..3
  void rgb(bool r, bool g, bool b);
  void allOff();

 private:
  void flush();
  Pcf8574& pcf_;
  uint8_t bits_ = 0xFF;
};

// ---------------- LCD 20x4 (HD44780 + PCF8574 backpack) -------------------------
class Lcd2004 {
 public:
  bool begin(TwoWire& w, uint8_t addr);
  void clear();
  void setCursor(uint8_t col, uint8_t row);
  void print(const char* s);
  // Writes a whole row, padded / truncated to 20 chars (no flicker).
  void printRow(uint8_t row, const char* s);
  void backlight(bool on);
  bool present() const { return ok_; }

 private:
  void command(uint8_t c);
  void data(uint8_t d);
  void send(uint8_t value, uint8_t mode);
  void write4(uint8_t nibbleHigh);
  void expanderWrite(uint8_t v);

  TwoWire* w_ = nullptr;
  uint8_t addr_ = 0;
  uint8_t bl_ = 0x08;
  bool ok_ = false;
};

// ---------------- INA226 ----------------------------------------------------------------
class Ina226 {
 public:
  // shuntOhms / maxCurrentA set the calibration register.
  bool begin(TwoWire& w, uint8_t addr, float shuntOhms, float maxCurrentA);
  float busVolts();
  float currentMa();
  bool present() const { return ok_; }

 private:
  bool writeReg(uint8_t reg, uint16_t v);
  bool readReg(uint8_t reg, uint16_t& v);
  TwoWire* w_ = nullptr;
  uint8_t addr_ = 0;
  float currentLsb_ = 0.f;
  bool ok_ = false;
};

}  // namespace sb
