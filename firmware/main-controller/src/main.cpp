// Smart Waste Segregation System: main controller (ESP32 DevKit V1).
// See CLAUDE.md for the architecture and docs/PROTOCOL.md for the UART link.
#include <Arduino.h>
#include <Wire.h>
#include <esp_task_wdt.h>

#include "app.h"
#include "config.h"
#include "pins.h"

namespace app {

QueueHandle_t ctlQueue = nullptr;
QueueHandle_t linkQueue = nullptr;
QueueHandle_t sensorQueue = nullptr;
QueueHandle_t buzzQueue = nullptr;
SemaphoreHandle_t i2cMutex = nullptr;
SemaphoreHandle_t cfgMutex = nullptr;
SemaphoreHandle_t cardsMutex = nullptr;
SemaphoreHandle_t uiMutex = nullptr;

sb::BinConfig config;
sb::CardCache cards;
UiModel ui = {};

namespace {
volatile uint32_t g_unixBase = 0;  // unix time at millis() == 0
}

void setUnixTime(uint32_t unixTs) { g_unixBase = unixTs - millis() / 1000; }
uint32_t unixTime() { return g_unixBase == 0 ? 0 : g_unixBase + millis() / 1000; }

void postCtl(const CtlEvent& e) { xQueueSend(ctlQueue, &e, pdMS_TO_TICKS(50)); }
void postLink(const LinkOut& m) {
  if (xQueueSend(linkQueue, &m, pdMS_TO_TICKS(100)) != pdTRUE) {
    log_w("link queue full, dropped %s", sb::proto::typeName(m.type));
  }
}
void requestMeasure(int8_t index) { xQueueSend(sensorQueue, &index, 0); }
void beep(sb::Beep b) {
  const uint8_t v = static_cast<uint8_t>(b);
  xQueueSend(buzzQueue, &v, 0);
}

void watchdogBegin() {
  // Arduino-ESP32 3.x (IDF 5): the task WDT may already be running; reconfigure it.
  esp_task_wdt_config_t wdt = {};
  wdt.timeout_ms = cfg::kWdtTimeoutS * 1000;
  wdt.idle_core_mask = 0;
  wdt.trigger_panic = true;  // reset the board if a task hangs
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
}

}  // namespace app

static void safePinStates() {
  // First thing after reset: every actuator OFF. GPIO12 (buzzer) is a strapping
  // pin and must also be held LOW by the board's pull-down during reset.
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_SOLENOID, OUTPUT);
  digitalWrite(PIN_SOLENOID, LOW);
  pinMode(PIN_SERVO_MAIN, OUTPUT);
  digitalWrite(PIN_SERVO_MAIN, LOW);
  pinMode(PIN_SERVO_FLAP, OUTPUT);
  digitalWrite(PIN_SERVO_FLAP, LOW);
  for (uint8_t i = 0; i < 4; ++i) {
    pinMode(kUsTrigPins[i], OUTPUT);
    digitalWrite(kUsTrigPins[i], LOW);
  }
}

void setup() {
  safePinStates();
  Serial.begin(115200);
  log_i("Smart bin main controller %s", FW_VERSION);
  // Brown-out detection stays enabled (Arduino-ESP32 default sdkconfig).

  app::ctlQueue = xQueueCreate(16, sizeof(app::CtlEvent));
  app::linkQueue = xQueueCreate(16, sizeof(app::LinkOut));
  app::sensorQueue = xQueueCreate(8, sizeof(int8_t));
  app::buzzQueue = xQueueCreate(8, sizeof(uint8_t));
  app::i2cMutex = xSemaphoreCreateMutex();
  app::cfgMutex = xSemaphoreCreateMutex();
  app::cardsMutex = xSemaphoreCreateMutex();
  app::uiMutex = xSemaphoreCreateMutex();

  app::ui.backlight = true;
  app::storageBegin();
  app::loadConfig(app::config);
  if (app::loadCards(app::cards)) {
    log_i("card cache v%lu, %u cards", static_cast<unsigned long>(app::cards.version()),
          static_cast<unsigned>(app::cards.size()));
  }

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
  app::watchdogBegin();

  // Pinned tasks: network/link on core 0, everything user-facing on core 1.
  xTaskCreatePinnedToCore(app::linkTask, "link", 8192, nullptr, 3, nullptr, 0);
  xTaskCreatePinnedToCore(app::uiTask, "ui", 4096, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(app::sensorsTask, "sensors", 4096, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(app::controlTask, "control", 8192, nullptr, 4, nullptr, 1);
}

void loop() {
  // All work happens in the pinned tasks.
  vTaskDelay(pdMS_TO_TICKS(1000));
}
