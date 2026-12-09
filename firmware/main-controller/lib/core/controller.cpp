#include "controller.h"

#include <stdio.h>
#include <string.h>

namespace sb {

using fusion::Material;

const char* stateName(State s) {
  switch (s) {
    case State::BOOT: return "BOOT";
    case State::IDLE: return "IDLE";
    case State::SESSION: return "SESSION";
    case State::AWAIT_DET: return "AWAIT_DET";
    case State::SORTING: return "SORTING";
    case State::RESULT: return "RESULT";
    case State::ADMIN_UNLOCK: return "ADMIN_UNLOCK";
    case State::BIN_FULL: return "BIN_FULL";
    case State::LOW_POWER: return "LOW_POWER";
    case State::FAULT: return "FAULT";
  }
  return "?";
}

namespace {

Rgb colourOf(Material m) {
  switch (m) {
    case Material::PLASTIC: return Rgb::BLUE;
    case Material::PAPER: return Rgb::GREEN;
    case Material::METAL: return Rgb::YELLOW;
    case Material::UNKNOWN: return Rgb::RED;
  }
  return Rgb::RED;
}

bool expired(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

}  // namespace

void Controller::setConfig(const BinConfig& c) {
  cfg_ = c;
  for (auto& l : latch_) l.setThresholds(cfg_.fullPct, cfg_.clearPct);
}

void Controller::begin(uint32_t nowMs) {
  for (auto& l : latch_) l.setThresholds(cfg_.fullPct, cfg_.clearPct);
  enter(State::BOOT, nowMs);
  io_.rgb(Rgb::OFF);
  for (uint8_t i = 0; i < 4; ++i) io_.fullLed(i, false);
  io_.remeasure(-1);
  enter(State::IDLE, nowMs);
}

void Controller::enter(State s, uint32_t nowMs) {
  state_ = s;
  stateSince_ = nowMs;
  if (s == State::IDLE) {
    lastActivity_ = nowMs;  // keep the backlight on for a while after any activity
    io_.rgb(Rgb::OFF);
    showIdle();
  } else if (s == State::SESSION) {
    showSession();
  } else if (s == State::FAULT) {
    io_.lcd("   SMART WASTE BIN", "Camera not ready", "Please keep your", "item for now");
  } else if (s == State::LOW_POWER) {
    io_.lcd("   SMART WASTE BIN", "Battery critical", "Sorting paused", "Please try later");
  }
}

void Controller::wake(uint32_t nowMs) {
  lastActivity_ = nowMs;
  if (!backlightOn_) {
    backlightOn_ = true;
  }
  io_.backlight(true, lowPower_);
}

void Controller::showIdle() {
  char l3[21];
  if (critical_) {
    snprintf(l3, sizeof(l3), "Battery critical");
  } else if (cameraFaulty_) {
    snprintf(l3, sizeof(l3), "Camera fault");
  } else {
    snprintf(l3, sizeof(l3), "P%02u Pa%02u M%02u U%02u", fill_[0] > 99 ? 99 : fill_[0],
             fill_[1] > 99 ? 99 : fill_[1], fill_[2] > 99 ? 99 : fill_[2],
             fill_[3] > 99 ? 99 : fill_[3]);
  }
  io_.lcd("   SMART WASTE BIN", "Tap card (optional)", "then drop ONE item", l3);
}

void Controller::showSession() {
  const CardEntry* e = cards_.find(sessionUid_);
  char l0[21], l1[21], l2[21];
  if (e != nullptr && e->role == Role::STUDENT) {
    snprintf(l0, sizeof(l0), "Hi %.16s", e->name);
    snprintf(l1, sizeof(l1), "Points: %lu (P%lu)", static_cast<unsigned long>(e->points),
             static_cast<unsigned long>(e->points));
    snprintf(l2, sizeof(l2), "Progress: %u/%u", static_cast<unsigned>(e->progress),
             static_cast<unsigned>(cfg_.itemsPerPoint));
  } else {
    snprintf(l0, sizeof(l0), "Unregistered card");
    snprintf(l1, sizeof(l1), "Items not counted");
    snprintf(l2, sizeof(l2), "Ask admin to link");
  }
  io_.lcd(l0, l1, l2, "Drop ONE item now");
}

void Controller::showMessage(const char* l0, const char* l1, const char* l2, const char* l3,
                             uint32_t nowMs, uint32_t forMs) {
  io_.lcd(l0, l1, l2, l3);
  transientUntil_ = nowMs + forMs;
}

void Controller::endSession() {
  sessionUntil_ = 0;
  sessionUid_[0] = '\0';
  sessionRole_ = Role::NONE;
}

bool Controller::acceptingItems() const { return !critical_ && !cameraFaulty_; }

void Controller::logLock(const char* uid, const char* action) {
  proto::LockMsg m;
  m.ts = io_.unixTime();
  proto::copyStr(m.uid, sizeof(m.uid), uid);
  proto::copyStr(m.action, sizeof(m.action), action);
  io_.sendLock(m);
}

void Controller::onCard(const char* rawUid, uint32_t nowMs) {
  char uid[proto::kUidLen];
  CardCache::normalizeUid(rawUid, uid, sizeof(uid));
  if (uid[0] == '\0') return;
  // Same card held on the reader: ignore repeats inside the window.
  if (strcmp(uid, lastCardUid_) == 0 && !expired(nowMs, lastCardAt_ + cfg::kCardRepeatMs)) return;
  proto::copyStr(lastCardUid_, sizeof(lastCardUid_), uid);
  lastCardAt_ = nowMs;
  wake(nowMs);

  // Never while the mechanism is busy (solenoid must not fire while servos move).
  if (state_ == State::AWAIT_DET || state_ == State::SORTING || state_ == State::ADMIN_UNLOCK) {
    return;
  }

  const CardEntry* e = cards_.find(uid);
  if (e != nullptr && e->role == Role::ADMIN) {
    endSession();
    transientUntil_ = 0;
    io_.beep(Beep::UNLOCK);
    io_.unlock(cfg_.unlockMs);
    unlockUntil_ = nowMs + cfg_.unlockMs;
    logLock(uid, "UNLOCK");
    for (auto& l : latch_) l.onAdminUnlock();
    char l1[21];
    snprintf(l1, sizeof(l1), "Admin: %.13s", e->name);
    enter(State::ADMIN_UNLOCK, nowMs);
    io_.lcd("   SMART WASTE BIN", l1, "Door unlocked", "Empty bins, close");
    return;
  }

  // Non-admin card: a second tap of the card that owns the running session is
  // an unlock request (admin-only action) -> DENIED (docs/DECISIONS.md, "DENIED lock events").
  if (sessionUntil_ != 0 && strcmp(uid, sessionUid_) == 0) {
    logLock(uid, "DENIED");
    io_.beep(Beep::ERROR);
    showMessage("   SMART WASTE BIN", "Unlock denied", "Admins only", "", nowMs,
                cfg::kMessageShowMs);
    if (state_ == State::SESSION) state_ = State::RESULT;  // shows message, then back
    return;
  }

  // Start (or switch to) a session for this card.
  proto::copyStr(sessionUid_, sizeof(sessionUid_), uid);
  sessionRole_ = e ? e->role : Role::NONE;
  sessionUntil_ = nowMs + cfg_.sessionMs;
  transientUntil_ = 0;
  if (e == nullptr) {
    proto::TapMsg t;
    t.ts = io_.unixTime();
    proto::copyStr(t.uid, sizeof(t.uid), uid);
    io_.sendTap(t);
  }
  io_.beep(Beep::TAP);
  if (state_ == State::FAULT || state_ == State::LOW_POWER) {
    enter(state_, nowMs);  // keep showing why items are refused
    return;
  }
  enter(State::SESSION, nowMs);
}

void Controller::onItem(uint32_t nowMs) {
  wake(nowMs);
  if (state_ == State::AWAIT_DET || state_ == State::SORTING || state_ == State::ADMIN_UNLOCK) {
    return;
  }
  if (!acceptingItems()) {
    io_.beep(Beep::ERROR);
    if (critical_) {
      enter(State::LOW_POWER, nowMs);
    } else {
      enter(State::FAULT, nowMs);
    }
    return;
  }
  transientUntil_ = 0;
  detTimedOut_ = false;
  det_ = proto::DetMsg();
  io_.requestCapture();
  detDeadline_ = nowMs + cfg::kDetTimeoutMs;
  enter(State::AWAIT_DET, nowMs);
  io_.lcd("   SMART WASTE BIN", "Checking item...", "", "");
}

void Controller::onDet(const proto::DetMsg& det, uint32_t nowMs) {
  if (state_ != State::AWAIT_DET) return;  // late DET after the 3 s timeout
  det_ = det;
  detTimedOut_ = false;

  fusion::FusionInput in;
  in.fomo = fusion::fomoFromLabel(det_.cls);
  in.conf = det_.conf;
  in.objects = det_.objects;
  in.inductiveMetal = det_.inductive;
  fusion::FusionConfig fc;
  fc.minConf = cfg_.minConf;
  fc.metalMinConf = cfg_.metalMinConf;
  lastResult_ = fusion::fuse(in, fc);

  if (lastResult_.decision == fusion::Decision::REJECT_MULTIPLE) {
    io_.beep(Beep::ERROR);
    io_.rgb(Rgb::RED);
    finishEvent(0, nowMs);  // logged, not sorted, never counted
    state_ = State::RESULT;
    showMessage("   SMART WASTE BIN", "One item at a time", "Please take items", "back, drop one",
                nowMs, cfg::kResultShowMs);
    return;
  }

  const uint8_t comp = fusion::compartmentOf(lastResult_.finalClass);
  if (latch_[comp - 1].isFull()) {
    char l1[21];
    snprintf(l1, sizeof(l1), "%s bin full,", fusion::materialTitle(lastResult_.finalClass));
    io_.beep(Beep::ALERT);
    io_.rgb(Rgb::RED);
    char detail[24];
    snprintf(detail, sizeof(detail), "%s %u%%", fusion::materialName(lastResult_.finalClass),
             static_cast<unsigned>(fill_[comp - 1]));
    io_.sendAlert("BIN_FULL", detail);
    finishEvent(0, nowMs);
    enter(State::BIN_FULL, nowMs);
    showMessage("   SMART WASTE BIN", l1, "please keep your", "item. Thank you!", nowMs,
                cfg::kResultShowMs);
    return;
  }

  pendingCompartment_ = comp;
  enter(State::SORTING, nowMs);
  io_.lcd("   SMART WASTE BIN", "Sorting...", fusion::materialTitle(lastResult_.finalClass), "");
  io_.startSort(comp);
}

void Controller::onSortDone(uint32_t nowMs) {
  if (state_ != State::SORTING) return;
  const Material m = lastResult_.finalClass;
  io_.rgb(colourOf(m));
  io_.beep(Beep::OK);

  const bool student = sessionUntil_ != 0 && sessionRole_ == Role::STUDENT;
  if (fusion::countsForPoints(m, student)) {
    cards_.addCountedItem(sessionUid_, cfg_.itemsPerPoint);
  }
  finishEvent(pendingCompartment_, nowMs);
  io_.remeasure(pendingCompartment_ - 1);

  char l0[21], l1[21], l2[21];
  snprintf(l0, sizeof(l0), "Sorted: %s", fusion::materialTitle(m));
  const CardEntry* e = student ? cards_.find(sessionUid_) : nullptr;
  if (e != nullptr) {
    snprintf(l1, sizeof(l1), "Points: %lu", static_cast<unsigned long>(e->points));
    snprintf(l2, sizeof(l2), "Progress: %u/%u", static_cast<unsigned>(e->progress),
             static_cast<unsigned>(cfg_.itemsPerPoint));
  } else {
    snprintf(l1, sizeof(l1), "Thank you!");
    snprintf(l2, sizeof(l2), "%s", m == Material::UNKNOWN ? "Not recyclable here" : "");
  }
  if (sessionUntil_ != 0) sessionUntil_ = nowMs + cfg_.sessionMs;  // keep the session alive
  enter(State::RESULT, nowMs);
  showMessage(l0, l1, l2, "", nowMs, cfg::kResultShowMs);
}

void Controller::finishEvent(uint8_t compartment, uint32_t /*nowMs*/) {
  proto::EvtMsg ev;
  ev.ts = io_.unixTime();
  proto::copyStr(ev.uid, sizeof(ev.uid), sessionUntil_ != 0 ? sessionUid_ : "-");
  proto::copyStr(ev.fomoClass, sizeof(ev.fomoClass),
                 detTimedOut_ ? "none" : fusion::fomoLabel(fusion::fomoFromLabel(det_.cls)));
  ev.conf = det_.conf;
  ev.objects = det_.objects;
  ev.inductive = det_.inductive;
  proto::copyStr(ev.finalClass, sizeof(ev.finalClass), fusion::materialName(lastResult_.finalClass));
  ev.compartment = compartment;
  io_.sendEvt(ev);
}

void Controller::afterTransient(uint32_t nowMs) {
  transientUntil_ = 0;
  io_.rgb(Rgb::OFF);
  if (critical_) {
    enter(State::LOW_POWER, nowMs);
  } else if (cameraFaulty_) {
    enter(State::FAULT, nowMs);
  } else if (sessionUntil_ != 0) {
    enter(State::SESSION, nowMs);
  } else {
    enter(State::IDLE, nowMs);
  }
}

void Controller::tick(uint32_t nowMs) {
  switch (state_) {
    case State::AWAIT_DET:
      if (expired(nowMs, detDeadline_)) {
        // No DET within 3 s: treat the item as Unknown (docs/PROTOCOL.md).
        proto::DetMsg none;
        proto::copyStr(none.cls, sizeof(none.cls), "none");
        onDet(none, nowMs);
        detTimedOut_ = true;
      }
      break;
    case State::SORTING:
      if (expired(nowMs, stateSince_ + cfg::kSortTimeoutMs)) {
        io_.sendAlert("FAULT", "sort timeout");
        onSortDone(nowMs);
      }
      break;
    case State::ADMIN_UNLOCK:
      if (expired(nowMs, unlockUntil_)) {
        io_.remeasure(-1);  // admin may have emptied bins
        afterTransient(nowMs);
      }
      break;
    case State::RESULT:
    case State::BIN_FULL:
      if (transientUntil_ == 0 || expired(nowMs, transientUntil_)) afterTransient(nowMs);
      break;
    case State::SESSION:
      if (sessionUntil_ != 0 && expired(nowMs, sessionUntil_)) {
        endSession();
        enter(State::IDLE, nowMs);
      }
      break;
    case State::FAULT:
    case State::LOW_POWER:
      if (sessionUntil_ != 0 && expired(nowMs, sessionUntil_)) endSession();
      break;
    default:
      break;
  }
  if (state_ == State::IDLE && backlightOn_ && expired(nowMs, lastActivity_ + cfg_.backlightMs)) {
    backlightOn_ = false;
    io_.backlight(false, false);
  }
}

void Controller::onFill(uint8_t index, uint8_t pct, uint32_t nowMs) {
  if (index >= 4) return;
  fill_[index] = pct;
  if (latch_[index].update(pct)) {
    const Material m = fusion::materialOfCompartment(index + 1);
    char detail[32];
    if (latch_[index].isFull()) {
      io_.fullLed(index, true);
      snprintf(detail, sizeof(detail), "%s %u%%", fusion::materialName(m), static_cast<unsigned>(pct));
      io_.sendAlert("BIN_FULL", detail);
    } else {
      io_.fullLed(index, false);
      snprintf(detail, sizeof(detail), "BIN_FULL %s", fusion::materialName(m));
      io_.sendAlert("CLEAR", detail);
    }
  }
  if (state_ == State::IDLE) showIdle();
  (void)nowMs;
}

void Controller::onBattery(float volts, uint32_t nowMs) {
  char detail[24];
  snprintf(detail, sizeof(detail), "%.2fV", static_cast<double>(volts));
  if (!lowPower_ && volts < cfg_.lowBattV) {
    lowPower_ = true;
    io_.sendAlert("LOW_BATT", detail);
    io_.backlight(backlightOn_, true);  // dim
  } else if (lowPower_ && volts > cfg_.lowBattV + cfg::kBattHysteresisV) {
    lowPower_ = false;
    io_.sendAlert("CLEAR", "LOW_BATT");
    io_.backlight(backlightOn_, false);
  }
  if (!critical_ && volts < cfg_.critBattV) {
    critical_ = true;
    if (state_ == State::IDLE || state_ == State::SESSION) enter(State::LOW_POWER, nowMs);
  } else if (critical_ && volts > cfg_.critBattV + cfg::kBattHysteresisV) {
    critical_ = false;
    if (state_ == State::LOW_POWER) {
      if (cameraFaulty_) enter(State::FAULT, nowMs);
      else enter(sessionUntil_ ? State::SESSION : State::IDLE, nowMs);
    }
  }
}

void Controller::onCameraHealth(bool faulty, uint32_t nowMs) {
  if (faulty && !cameraFaulty_) {
    cameraFaulty_ = true;
    io_.sendAlert("FAULT", "camera not responding");
    if (state_ == State::IDLE || state_ == State::SESSION) enter(State::FAULT, nowMs);
  } else if (!faulty && cameraFaulty_) {
    cameraFaulty_ = false;
    io_.sendAlert("CLEAR", "FAULT camera");
    if (state_ == State::FAULT) {
      if (critical_) enter(State::LOW_POWER, nowMs);
      else enter(sessionUntil_ ? State::SESSION : State::IDLE, nowMs);
    }
  }
}

void Controller::onLinkFault(const char* what, uint32_t /*nowMs*/) {
  io_.sendAlert("FAULT", what);
}

}  // namespace sb
