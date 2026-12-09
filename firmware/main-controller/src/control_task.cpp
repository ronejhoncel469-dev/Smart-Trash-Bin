// control task (core 1): runs the Controller state machine and owns the RC522,
// both servos (via Mechanism) and the solenoid lock.
#include <esp_task_wdt.h>
#include <string.h>

#include <functional>

#include "actuators.h"
#include "app.h"
#include "config.h"
#include "pins.h"
#include "sensors_io.h"

namespace app {

namespace {

constexpr uint32_t kRfidPollMs = 100;
constexpr uint32_t kRfidHealthMs = 60000;
constexpr uint32_t kLoopWaitMs = 20;

sb::ServoPwm g_servoMain;
sb::ServoPwm g_servoFlap;
sb::Mechanism g_mech(g_servoMain, g_servoFlap);
sb::Solenoid g_solenoid;
sb::Rfid g_rfid;

bool servosBusy() { return g_mech.busy(); }

sb::MechanismConfig mechConfigFrom(const sb::BinConfig& c) {
  sb::MechanismConfig m{};
  for (int i = 0; i < 4; ++i) m.angle[i] = c.servoAngle[i];
  m.home = c.servoHome;
  m.flapLevel = c.flapLevel;
  m.flapTilt = c.flapTilt;
  m.settleMs = cfg::kServoSettleMs;
  m.holdMs = cfg::kFlapHoldMs;
  return m;
}

void uiUpdate(const std::function<void(UiModel&)>& fn) {
  xSemaphoreTake(uiMutex, portMAX_DELAY);
  fn(ui);
  ui.version++;
  xSemaphoreGive(uiMutex);
}

// ControllerIo implementation: turns state-machine decisions into effects.
class Io : public sb::ControllerIo {
 public:
  uint32_t unixTime() override { return app::unixTime(); }

  void lcd(const char* l0, const char* l1, const char* l2, const char* l3) override {
    const char* rows[4] = {l0, l1, l2, l3};
    uiUpdate([&](UiModel& m) {
      for (int i = 0; i < 4; ++i) {
        strncpy(m.lines[i], rows[i] ? rows[i] : "", 20);
        m.lines[i][20] = '\0';
      }
    });
  }
  void backlight(bool on, bool dim) override {
    uiUpdate([&](UiModel& m) {
      m.backlight = on;
      m.dim = dim;
    });
  }
  void rgb(sb::Rgb c) override {
    uiUpdate([&](UiModel& m) { m.rgb = c; });
  }
  void fullLed(uint8_t index, bool on) override {
    if (index < 4) uiUpdate([&](UiModel& m) { m.full[index] = on; });
  }
  void beep(sb::Beep b) override { app::beep(b); }

  void requestCapture() override {
    LinkOut o{};
    o.type = sb::proto::MsgType::CAP;
    postLink(o);
  }
  void startSort(uint8_t compartment) override {
    if (!g_mech.start(compartment, millis())) log_e("mechanism refused start(%u)", compartment);
  }
  void unlock(uint32_t ms) override {
    if (!g_solenoid.open(ms, millis())) log_w("solenoid refused: servos moving");
  }
  void sendEvt(const sb::proto::EvtMsg& m) override {
    LinkOut o{};
    o.type = sb::proto::MsgType::EVT;
    o.evt = m;
    postLink(o);
  }
  void sendLock(const sb::proto::LockMsg& m) override {
    LinkOut o{};
    o.type = sb::proto::MsgType::LOCK;
    o.lock = m;
    postLink(o);
  }
  void sendTap(const sb::proto::TapMsg& m) override {
    LinkOut o{};
    o.type = sb::proto::MsgType::TAP;
    o.tap = m;
    postLink(o);
  }
  void sendAlert(const char* type, const char* detail) override {
    LinkOut o{};
    o.type = sb::proto::MsgType::ALERT;
    sb::proto::copyStr(o.alert.type, sizeof(o.alert.type), type);
    sb::proto::copyStr(o.alert.detail, sizeof(o.alert.detail), detail);
    postLink(o);
  }
  void remeasure(int index) override { requestMeasure(static_cast<int8_t>(index)); }
};

Io g_io;

// Card lookups happen inside the controller; the link task may swap the list,
// so the whole controller call runs under the cards mutex.
struct CardsLock {
  CardsLock() { xSemaphoreTake(cardsMutex, portMAX_DELAY); }
  ~CardsLock() { xSemaphoreGive(cardsMutex); }
};

}  // namespace

void controlTask(void*) {
  esp_task_wdt_add(nullptr);

  sb::BinConfig local;
  xSemaphoreTake(cfgMutex, portMAX_DELAY);
  local = config;
  xSemaphoreGive(cfgMutex);

  g_servoMain.begin(PIN_SERVO_MAIN, cfg::kServoMinUs, cfg::kServoMaxUs);
  g_servoFlap.begin(PIN_SERVO_FLAP, cfg::kServoMinUs, cfg::kServoMaxUs);
  g_mech.setConfig(mechConfigFrom(local));
  g_mech.parkNow();
  g_solenoid.begin(PIN_SOLENOID, cfg::kSolenoidHardCapMs, servosBusy);
  if (!g_rfid.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_RC522_SS, RC522_RST_PIN)) {
    log_e("RC522 not detected (version 0x%02X)", g_rfid.version());
  }

  static sb::Controller controller(g_io, cards);
  controller.setConfig(local);
  {
    CardsLock lk;
    controller.begin(millis());
  }

  uint32_t lastPoll = 0, lastHealth = 0;
  for (;;) {
    CtlEvent ev;
    while (xQueueReceive(ctlQueue, &ev, pdMS_TO_TICKS(kLoopWaitMs)) == pdTRUE) {
      const uint32_t now = millis();
      CardsLock lk;
      switch (ev.type) {
        case CtlType::ITEM: controller.onItem(now); break;
        case CtlType::DET: controller.onDet(ev.det, now); break;
        case CtlType::FILL: controller.onFill(ev.index, ev.pct, now); break;
        case CtlType::BATT: controller.onBattery(ev.volts, now); break;
        case CtlType::CAMERA: controller.onCameraHealth(ev.flag, now); break;
        case CtlType::LINK_FAULT: controller.onLinkFault(ev.text, now); break;
        case CtlType::CARD: controller.onCard(ev.text, now); break;
        case CtlType::CONFIG: {
          xSemaphoreTake(cfgMutex, portMAX_DELAY);
          local = config;
          xSemaphoreGive(cfgMutex);
          controller.setConfig(local);
          if (!g_mech.busy()) g_mech.setConfig(mechConfigFrom(local));
          break;
        }
      }
    }

    const uint32_t now = millis();
    if (now - lastPoll >= kRfidPollMs && !g_mech.busy()) {
      lastPoll = now;
      char uid[sb::proto::kUidLen];
      if (g_rfid.poll(uid, sizeof(uid))) {
        log_i("card %s", uid);
        CardsLock lk;
        controller.onCard(uid, now);
      }
    }
    if (now - lastHealth >= kRfidHealthMs) {
      lastHealth = now;
      if (!g_rfid.healthCheck()) log_w("RC522 re-init failed");
    }

    if (g_mech.update(now)) {
      CardsLock lk;
      controller.onSortDone(now);
    }
    g_solenoid.update(now);
    {
      CardsLock lk;
      controller.tick(now);
    }
    esp_task_wdt_reset();
  }
}

}  // namespace app
