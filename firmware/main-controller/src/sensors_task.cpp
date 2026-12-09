// sensors task (core 1): HC-SR04 fill levels (one sensor at a time, median of
// 5) and INA226 power monitors. Builds the STAT message every 5 minutes.
#include <Wire.h>
#include <esp_task_wdt.h>

#include "app.h"
#include "config.h"
#include "i2c_devices.h"
#include "pins.h"
#include "sb_fusion.h"
#include "sensors_io.h"

namespace app {

namespace {

constexpr uint32_t kSettleAfterDropMs = 500;  // let the item come to rest
constexpr uint32_t kWaitMs = 250;

sb::Ultrasonic g_us[4];
sb::Ina226 g_inaLoad;
sb::Ina226 g_inaSolar;

uint8_t g_fill[4] = {};
float g_battV = 0.f, g_loadMa = 0.f, g_solarMa = 0.f;

void measure(uint8_t i) {
  float samples[cfg::kUsSamples];
  for (uint8_t s = 0; s < cfg::kUsSamples; ++s) {
    samples[s] = g_us[i].pingCm();
    vTaskDelay(pdMS_TO_TICKS(cfg::kUsGapMs));
  }
  const float cm = sb::fusion::medianOf(samples, cfg::kUsSamples);
  float depth;
  xSemaphoreTake(cfgMutex, portMAX_DELAY);
  depth = config.emptyDepthCm[i];
  xSemaphoreGive(cfgMutex);
  if (cm < 0.f) {
    log_w("ultrasonic %u: no echo", i + 1);
    return;  // keep the previous value
  }
  g_fill[i] = sb::fusion::fillPercent(depth, cm);
  CtlEvent e{};
  e.type = CtlType::FILL;
  e.index = i;
  e.pct = g_fill[i];
  postCtl(e);
}

void measureAll() {
  for (uint8_t i = 0; i < 4; ++i) {
    measure(i);
    esp_task_wdt_reset();
  }
}

void readPower() {
  xSemaphoreTake(i2cMutex, portMAX_DELAY);
  // INA226 0x40 sits on the battery->load path: its bus voltage is the battery voltage.
  const float v = g_inaLoad.busVolts();
  g_loadMa = g_inaLoad.currentMa();
  g_solarMa = g_inaSolar.currentMa();
  xSemaphoreGive(i2cMutex);
  if (v < 0.f) {
    log_w("INA226 load not responding");
    return;
  }
  g_battV = v;
  CtlEvent e{};
  e.type = CtlType::BATT;
  e.volts = v;
  postCtl(e);
}

void sendStat() {
  LinkOut o{};
  o.type = sb::proto::MsgType::STAT;
  for (int i = 0; i < 4; ++i) o.stat.fill[i] = g_fill[i];
  o.stat.battV = g_battV;
  o.stat.loadMa = g_loadMa;
  o.stat.solarMa = g_solarMa;
  postLink(o);
}

}  // namespace

void sensorsTask(void*) {
  esp_task_wdt_add(nullptr);
  for (uint8_t i = 0; i < 4; ++i) g_us[i].begin(kUsTrigPins[i], kUsEchoPins[i], cfg::kUsTimeoutUs);
  xSemaphoreTake(i2cMutex, portMAX_DELAY);
  if (!g_inaLoad.begin(Wire, I2C_ADDR_INA_LOAD, cfg::kShuntOhms, cfg::kInaMaxCurrentA)) {
    log_e("INA226 load (0x40) missing");
  }
  if (!g_inaSolar.begin(Wire, I2C_ADDR_INA_SOLAR, cfg::kShuntOhms, cfg::kInaMaxCurrentA)) {
    log_e("INA226 solar (0x41) missing");
  }
  xSemaphoreGive(i2cMutex);

  measureAll();
  readPower();
  sendStat();
  uint32_t lastFill = millis(), lastPower = millis(), lastStat = millis();

  for (;;) {
    int8_t req;
    if (xQueueReceive(sensorQueue, &req, pdMS_TO_TICKS(kWaitMs)) == pdTRUE) {
      vTaskDelay(pdMS_TO_TICKS(kSettleAfterDropMs));
      if (req < 0 || req > 3) measureAll();
      else measure(static_cast<uint8_t>(req));
    }
    const uint32_t now = millis();
    if (now - lastFill >= cfg::kFillPeriodMs) {
      lastFill = now;
      measureAll();
    }
    if (now - lastPower >= cfg::kPowerPeriodMs) {
      lastPower = now;
      readPower();
    }
    if (now - lastStat >= cfg::kStatPeriodMs) {
      lastStat = now;
      sendStat();
    }
    esp_task_wdt_reset();
  }
}

}  // namespace app
