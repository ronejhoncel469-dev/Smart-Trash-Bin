// Main-controller state machine. Pure C++: all hardware and link effects go
// through ControllerIo, and time is passed in, so every path is host-tested.
//
//   BOOT -> IDLE -> SESSION -> AWAIT_DET -> SORTING -> RESULT -> IDLE/SESSION
//   plus ADMIN_UNLOCK, BIN_FULL, LOW_POWER, FAULT (see docs/DECISIONS.md)
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bin_config.h"
#include "card_cache.h"
#include "sb_fusion.h"
#include "sb_messages.h"

namespace sb {

enum class State : uint8_t {
  BOOT,
  IDLE,
  SESSION,
  AWAIT_DET,
  SORTING,
  RESULT,
  ADMIN_UNLOCK,
  BIN_FULL,
  LOW_POWER,
  FAULT
};
const char* stateName(State s);

enum class Rgb : uint8_t { OFF, BLUE, GREEN, YELLOW, RED, WHITE, CYAN, MAGENTA };
enum class Beep : uint8_t { TAP, OK, ERROR, ALERT, UNLOCK };

// Everything the controller can make happen. Implemented by the firmware
// (drivers + link task) and by a recording fake in the host tests.
class ControllerIo {
 public:
  virtual ~ControllerIo() = default;
  virtual uint32_t unixTime() = 0;  // 0 if network time not yet known
  virtual void lcd(const char* l0, const char* l1, const char* l2, const char* l3) = 0;
  virtual void backlight(bool on, bool dim) = 0;
  virtual void rgb(Rgb c) = 0;
  virtual void fullLed(uint8_t index, bool on) = 0;
  virtual void beep(Beep b) = 0;
  virtual void requestCapture() = 0;                 // send CAP
  virtual void startSort(uint8_t compartment) = 0;   // async; call onSortDone()
  virtual void unlock(uint32_t ms) = 0;              // solenoid (driver hard-caps)
  virtual void sendEvt(const proto::EvtMsg& m) = 0;
  virtual void sendLock(const proto::LockMsg& m) = 0;
  virtual void sendTap(const proto::TapMsg& m) = 0;
  virtual void sendAlert(const char* type, const char* detail) = 0;
  virtual void remeasure(int index) = 0;             // -1 = all compartments
};

class Controller {
 public:
  Controller(ControllerIo& io, CardCache& cards) : io_(io), cards_(cards) {}

  void setConfig(const BinConfig& c);
  const BinConfig& config() const { return cfg_; }

  void begin(uint32_t nowMs);
  void tick(uint32_t nowMs);

  // ---- inputs -------------------------------------------------------------------
  void onCard(const char* uid, uint32_t nowMs);
  void onItem(uint32_t nowMs);
  void onDet(const proto::DetMsg& det, uint32_t nowMs);
  void onSortDone(uint32_t nowMs);
  void onFill(uint8_t index, uint8_t pct, uint32_t nowMs);
  void onBattery(float volts, uint32_t nowMs);
  void onCameraHealth(bool faulty, uint32_t nowMs);
  void onLinkFault(const char* what, uint32_t nowMs);

  // ---- observers (UI task + tests) ---------------------------------------------
  State state() const { return state_; }
  bool sessionActive() const { return sessionUntil_ != 0; }
  const char* sessionUid() const { return sessionUid_; }
  bool lowPower() const { return lowPower_; }
  bool critical() const { return critical_; }
  bool cameraFaulty() const { return cameraFaulty_; }
  bool compartmentFull(uint8_t i) const { return i < 4 && latch_[i].isFull(); }
  uint8_t fill(uint8_t i) const { return i < 4 ? fill_[i] : 0; }
  const fusion::FusionResult& lastResult() const { return lastResult_; }

 private:
  void enter(State s, uint32_t nowMs);
  void showIdle();
  void showSession();
  void showMessage(const char* l0, const char* l1, const char* l2, const char* l3,
                   uint32_t nowMs, uint32_t forMs);
  void endSession();
  void finishEvent(uint8_t compartment, uint32_t nowMs);
  void afterTransient(uint32_t nowMs);
  bool acceptingItems() const;
  void logLock(const char* uid, const char* action);
  void wake(uint32_t nowMs);

  ControllerIo& io_;
  CardCache& cards_;
  BinConfig cfg_;
  fusion::FillLatch latch_[4];
  uint8_t fill_[4] = {};

  State state_ = State::BOOT;
  uint32_t stateSince_ = 0;
  uint32_t transientUntil_ = 0;   // RESULT / BIN_FULL / messages
  uint32_t detDeadline_ = 0;
  uint32_t unlockUntil_ = 0;
  uint32_t lastActivity_ = 0;
  bool backlightOn_ = true;

  // session
  uint32_t sessionUntil_ = 0;     // 0 = no session
  char sessionUid_[proto::kUidLen] = {};
  Role sessionRole_ = Role::NONE;
  char lastCardUid_[proto::kUidLen] = {};
  uint32_t lastCardAt_ = 0;

  // current item
  proto::DetMsg det_;
  bool detTimedOut_ = false;
  fusion::FusionResult lastResult_;
  uint8_t pendingCompartment_ = 0;

  // health
  bool lowPower_ = false;
  bool critical_ = false;
  bool cameraFaulty_ = false;
};

}  // namespace sb
