#include "actuators.h"

namespace sb {

namespace {
constexpr uint32_t kServoHz = 50;
constexpr uint8_t kServoBits = 14;
constexpr uint32_t kServoPeriodUs = 1000000UL / kServoHz;

bool due(uint32_t now, uint32_t at) { return static_cast<int32_t>(now - at) >= 0; }
}  // namespace

// ---------------- ServoPwm --------------------------------------------------------------
void ServoPwm::begin(uint8_t pin, uint16_t minUs, uint16_t maxUs) {
  pin_ = pin;
  minUs_ = minUs;
  maxUs_ = maxUs;
  pinMode(pin_, OUTPUT);
  digitalWrite(pin_, LOW);
}

void ServoPwm::write(uint16_t degrees) {
  if (degrees > 180) degrees = 180;
  if (!attached_) {
    // Arduino-ESP32 3.x LEDC API: pin-based, channel picked automatically.
    attached_ = ledcAttach(pin_, kServoHz, kServoBits);
    if (!attached_) return;
  }
  const uint32_t us = minUs_ + (static_cast<uint32_t>(maxUs_ - minUs_) * degrees) / 180;
  const uint32_t duty = (us * ((1UL << kServoBits) - 1)) / kServoPeriodUs;
  ledcWrite(pin_, duty);
}

void ServoPwm::detach() {
  if (!attached_) return;
  ledcDetach(pin_);
  attached_ = false;
  pinMode(pin_, OUTPUT);
  digitalWrite(pin_, LOW);
}

// ---------------- Mechanism -------------------------------------------------------------
void Mechanism::parkNow() {
  flap_.write(cfg_.flapLevel);
  main_.write(cfg_.home);
  delay(cfg_.settleMs);
  flap_.detach();
  main_.detach();
}

bool Mechanism::start(uint8_t compartment, uint32_t nowMs) {
  if (busy() || compartment < 1 || compartment > 4) return false;
  target_ = compartment;
  flap_.write(cfg_.flapLevel);  // hold the tray level while rotating
  main_.write(cfg_.angle[compartment - 1]);
  step_ = Step::ROTATE;
  stepAt_ = nowMs + cfg_.settleMs;
  return true;
}

bool Mechanism::update(uint32_t nowMs) {
  if (step_ == Step::IDLE || !due(nowMs, stepAt_)) return false;
  switch (step_) {
    case Step::ROTATE: {
      const int tilt = static_cast<int>(cfg_.flapLevel) + static_cast<int>(cfg_.flapTilt);
      flap_.write(static_cast<uint16_t>(tilt > 180 ? 180 : tilt));
      step_ = Step::TILT;
      stepAt_ = nowMs + cfg_.holdMs;
      return false;
    }
    case Step::TILT:
      flap_.write(cfg_.flapLevel);
      step_ = Step::LEVEL;
      stepAt_ = nowMs + cfg_.settleMs;
      return false;
    case Step::LEVEL:
      main_.write(cfg_.home);
      step_ = Step::HOME;
      stepAt_ = nowMs + cfg_.settleMs;
      return false;
    case Step::HOME:
      main_.detach();
      flap_.detach();
      step_ = Step::IDLE;
      return true;
    default:
      step_ = Step::IDLE;
      return false;
  }
}

// ---------------- Solenoid ------------------------------------------------------------------
void Solenoid::begin(uint8_t pin, uint32_t hardCapMs, BusyFn servosBusy) {
  pin_ = pin;
  cap_ = hardCapMs;
  busy_ = servosBusy;
  pinMode(pin_, OUTPUT);
  digitalWrite(pin_, LOW);
  on_ = false;
}

bool Solenoid::open(uint32_t ms, uint32_t nowMs) {
  if (busy_ && busy_()) return false;  // never while the servos move
  if (ms > cap_) ms = cap_;            // hard cap, regardless of config
  digitalWrite(pin_, HIGH);
  on_ = true;
  offAt_ = nowMs + ms;
  return true;
}

void Solenoid::update(uint32_t nowMs) {
  if (on_ && (due(nowMs, offAt_) || (busy_ && busy_()))) forceOff();
}

void Solenoid::forceOff() {
  digitalWrite(pin_, LOW);
  on_ = false;
}

// ---------------- Buzzer ------------------------------------------------------------------------
namespace {
// alternating ON/OFF durations in ms, 0-terminated
const uint16_t kTap[] = {60, 0};
const uint16_t kOk[] = {80, 60, 80, 0};
const uint16_t kError[] = {400, 0};
const uint16_t kAlert[] = {150, 100, 150, 100, 150, 0};
const uint16_t kUnlock[] = {60, 40, 60, 40, 200, 0};
}  // namespace

void Buzzer::begin(uint8_t pin) {
  pin_ = pin;
  pinMode(pin_, OUTPUT);
  digitalWrite(pin_, LOW);  // GPIO12 is a strapping pin: keep LOW
}

void Buzzer::play(BuzzPattern p, uint32_t nowMs) {
  switch (p) {
    case BuzzPattern::TAP: seq_ = kTap; break;
    case BuzzPattern::OK: seq_ = kOk; break;
    case BuzzPattern::ERROR: seq_ = kError; break;
    case BuzzPattern::ALERT: seq_ = kAlert; break;
    case BuzzPattern::UNLOCK: seq_ = kUnlock; break;
  }
  idx_ = 0;
  level_ = true;
  digitalWrite(pin_, HIGH);
  nextAt_ = nowMs + seq_[0];
}

void Buzzer::update(uint32_t nowMs) {
  if (seq_ == nullptr || !due(nowMs, nextAt_)) return;
  ++idx_;
  if (seq_[idx_] == 0) {
    digitalWrite(pin_, LOW);
    seq_ = nullptr;
    level_ = false;
    return;
  }
  level_ = !level_;
  digitalWrite(pin_, level_ ? HIGH : LOW);
  nextAt_ = nowMs + seq_[idx_];
}

}  // namespace sb
