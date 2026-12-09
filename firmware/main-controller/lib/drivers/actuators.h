// GPIO actuators: servos (LEDC, Arduino-ESP32 3.x API), the sorting
// mechanism sequencer, the solenoid lock (hard 5 s cap + servo interlock) and
// the buzzer pattern player. All non-blocking: call update() often.
#pragma once

#include <Arduino.h>

namespace sb {

class ServoPwm {
 public:
  void begin(uint8_t pin, uint16_t minUs, uint16_t maxUs);
  void write(uint16_t degrees);  // attaches on demand
  void detach();                 // stop pulses (servo relaxes, saves power)
  bool attached() const { return attached_; }

 private:
  uint8_t pin_ = 0;
  uint16_t minUs_ = 500, maxUs_ = 2500;
  bool attached_ = false;
};

struct MechanismConfig {
  uint16_t angle[4];
  uint16_t home;
  uint16_t flapLevel;
  uint16_t flapTilt;
  uint16_t settleMs;
  uint16_t holdMs;
};

// rotate -> tilt -> level -> home -> detach
class Mechanism {
 public:
  Mechanism(ServoPwm& main, ServoPwm& flap) : main_(main), flap_(flap) {}
  void setConfig(const MechanismConfig& c) { cfg_ = c; }
  void parkNow();                        // level + home, used at boot
  bool start(uint8_t compartment, uint32_t nowMs);  // 1..4
  // Returns true exactly once, when the sequence has finished.
  bool update(uint32_t nowMs);
  bool busy() const { return step_ != Step::IDLE; }

 private:
  enum class Step : uint8_t { IDLE, ROTATE, TILT, LEVEL, HOME, DONE };
  ServoPwm& main_;
  ServoPwm& flap_;
  MechanismConfig cfg_{};
  Step step_ = Step::IDLE;
  uint32_t stepAt_ = 0;
  uint8_t target_ = 0;
};

class Solenoid {
 public:
  using BusyFn = bool (*)();  // interlock: true while the servos move
  void begin(uint8_t pin, uint32_t hardCapMs, BusyFn servosBusy);
  bool open(uint32_t ms, uint32_t nowMs);  // false if refused (servos moving)
  void update(uint32_t nowMs);
  void forceOff();
  bool isOn() const { return on_; }

 private:
  uint8_t pin_ = 0;
  uint32_t cap_ = 5000;
  uint32_t offAt_ = 0;
  bool on_ = false;
  BusyFn busy_ = nullptr;
};

enum class BuzzPattern : uint8_t { TAP, OK, ERROR, ALERT, UNLOCK };

class Buzzer {
 public:
  void begin(uint8_t pin);
  void play(BuzzPattern p, uint32_t nowMs);
  void update(uint32_t nowMs);

 private:
  uint8_t pin_ = 0;
  const uint16_t* seq_ = nullptr;  // on/off durations, 0-terminated
  uint8_t idx_ = 0;
  uint32_t nextAt_ = 0;
  bool level_ = false;
};

}  // namespace sb
