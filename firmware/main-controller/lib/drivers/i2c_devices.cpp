#include "i2c_devices.h"

#include "pins.h"

namespace sb {

// ---------------- PCF8574 ----------------------------------------------------
bool Pcf8574::begin(TwoWire& w, uint8_t addr, uint8_t initial) {
  w_ = &w;
  addr_ = addr;
  ok_ = write(initial);
  return ok_;
}

bool Pcf8574::write(uint8_t value) {
  shadow_ = value;
  if (w_ == nullptr) return false;
  w_->beginTransmission(addr_);
  w_->write(value);
  return w_->endTransmission() == 0;
}

bool Pcf8574::setBit(uint8_t bit, bool high) {
  uint8_t v = shadow_;
  if (high) v |= (1u << bit);
  else v &= static_cast<uint8_t>(~(1u << bit));
  return write(v);
}

// ---------------- LedPanel (active-low) ----------------------------------------------
void LedPanel::begin() { allOff(); }

void LedPanel::allOff() {
  bits_ = 0xFF;
  flush();
}

void LedPanel::full(uint8_t index, bool on) {
  if (index >= 4) return;
  const uint8_t bit = kPcfFullBits[index];
  if (on) bits_ &= static_cast<uint8_t>(~(1u << bit));  // LOW = LED on
  else bits_ |= (1u << bit);
  flush();
}

void LedPanel::rgb(bool r, bool g, bool b) {
  // common-anode: cathode pulled LOW turns the colour on
  auto set = [&](uint8_t bit, bool on) {
    if (on) bits_ &= static_cast<uint8_t>(~(1u << bit));
    else bits_ |= (1u << bit);
  };
  set(PCF_BIT_RGB_R, r);
  set(PCF_BIT_RGB_G, g);
  set(PCF_BIT_RGB_B, b);
  flush();
}

void LedPanel::flush() { pcf_.write(bits_); }

// ---------------- LCD -------------------------------------------------------------------
namespace {
constexpr uint8_t kRs = 0x01;
constexpr uint8_t kEn = 0x04;
constexpr uint8_t kBl = 0x08;
constexpr uint8_t kRowOffsets[4] = {0x00, 0x40, 0x14, 0x54};
}  // namespace

void Lcd2004::expanderWrite(uint8_t v) {
  w_->beginTransmission(addr_);
  w_->write(v | bl_);
  ok_ = (w_->endTransmission() == 0);
}

void Lcd2004::write4(uint8_t v) {
  expanderWrite(v);
  expanderWrite(v | kEn);
  delayMicroseconds(1);
  expanderWrite(v & ~kEn);
  delayMicroseconds(50);
}

void Lcd2004::send(uint8_t value, uint8_t mode) {
  write4((value & 0xF0) | mode);
  write4(static_cast<uint8_t>((value << 4) & 0xF0) | mode);
}

void Lcd2004::command(uint8_t c) { send(c, 0); }
void Lcd2004::data(uint8_t d) { send(d, kRs); }

bool Lcd2004::begin(TwoWire& w, uint8_t addr) {
  w_ = &w;
  addr_ = addr;
  bl_ = kBl;
  delay(50);
  expanderWrite(0);
  if (!ok_) return false;
  delay(100);
  // HD44780 4-bit init sequence (datasheet fig. 24)
  write4(0x30);
  delayMicroseconds(4500);
  write4(0x30);
  delayMicroseconds(4500);
  write4(0x30);
  delayMicroseconds(150);
  write4(0x20);
  command(0x28);  // 4-bit, 2-line (20x4 uses the 2-line mode), 5x8
  command(0x0C);  // display on, cursor off
  clear();
  command(0x06);  // entry mode: increment, no shift
  return ok_;
}

void Lcd2004::clear() {
  command(0x01);
  delay(2);
}

void Lcd2004::setCursor(uint8_t col, uint8_t row) {
  if (row > 3) row = 3;
  command(0x80 | (col + kRowOffsets[row]));
}

void Lcd2004::print(const char* s) {
  for (; s && *s; ++s) data(static_cast<uint8_t>(*s));
}

void Lcd2004::printRow(uint8_t row, const char* s) {
  setCursor(0, row);
  uint8_t n = 0;
  for (; s && s[n] && n < 20; ++n) data(static_cast<uint8_t>(s[n]));
  for (; n < 20; ++n) data(' ');
}

void Lcd2004::backlight(bool on) {
  bl_ = on ? kBl : 0;
  expanderWrite(0);
}

// ---------------- INA226 ----------------------------------------------------------------
namespace {
constexpr uint8_t kRegConfig = 0x00;
constexpr uint8_t kRegBus = 0x02;
constexpr uint8_t kRegCurrent = 0x04;
constexpr uint8_t kRegCal = 0x05;
// AVG=16, VBUSCT=1.1 ms, VSHCT=1.1 ms, continuous shunt+bus (datasheet table 7)
constexpr uint16_t kConfig = 0x4527;
constexpr float kBusLsbV = 0.00125f;
}  // namespace

bool Ina226::writeReg(uint8_t reg, uint16_t v) {
  w_->beginTransmission(addr_);
  w_->write(reg);
  w_->write(static_cast<uint8_t>(v >> 8));
  w_->write(static_cast<uint8_t>(v & 0xFF));
  return w_->endTransmission() == 0;
}

bool Ina226::readReg(uint8_t reg, uint16_t& v) {
  w_->beginTransmission(addr_);
  w_->write(reg);
  if (w_->endTransmission(false) != 0) return false;
  if (w_->requestFrom(static_cast<int>(addr_), 2) != 2) return false;
  v = static_cast<uint16_t>(w_->read() << 8);
  v |= static_cast<uint16_t>(w_->read());
  return true;
}

bool Ina226::begin(TwoWire& w, uint8_t addr, float shuntOhms, float maxCurrentA) {
  w_ = &w;
  addr_ = addr;
  currentLsb_ = maxCurrentA / 32768.f;
  const uint16_t cal = static_cast<uint16_t>(0.00512f / (currentLsb_ * shuntOhms));
  ok_ = writeReg(kRegConfig, kConfig) && writeReg(kRegCal, cal);
  return ok_;
}

float Ina226::busVolts() {
  uint16_t raw;
  if (!readReg(kRegBus, raw)) return -1.f;
  return raw * kBusLsbV;
}

float Ina226::currentMa() {
  uint16_t raw;
  if (!readReg(kRegCurrent, raw)) return 0.f;
  return static_cast<int16_t>(raw) * currentLsb_ * 1000.f;
}

}  // namespace sb
