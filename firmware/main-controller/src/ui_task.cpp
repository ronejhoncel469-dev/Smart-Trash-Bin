// ui task (core 1): renders the UI model to the 20x4 LCD, drives the PCF8574
// LEDs (active-low) and plays buzzer patterns.
#include <Wire.h>
#include <esp_task_wdt.h>
#include <string.h>

#include "actuators.h"
#include "app.h"
#include "config.h"
#include "i2c_devices.h"
#include "pins.h"

namespace app {

namespace {

constexpr uint32_t kFrameMs = 50;
constexpr uint32_t kDimBacklightMs = 10000;  // "dim" = backlight off sooner (backpack has no PWM)

sb::Pcf8574 g_pcf;
sb::LedPanel g_leds(g_pcf);
sb::Lcd2004 g_lcd;
sb::Buzzer g_buzzer;

void applyRgb(sb::Rgb c) {
  bool r = false, g = false, b = false;
  switch (c) {
    case sb::Rgb::OFF: break;
    case sb::Rgb::BLUE: b = true; break;
    case sb::Rgb::GREEN: g = true; break;
    case sb::Rgb::YELLOW: r = g = true; break;
    case sb::Rgb::RED: r = true; break;
    case sb::Rgb::WHITE: r = g = b = true; break;
    case sb::Rgb::CYAN: g = b = true; break;
    case sb::Rgb::MAGENTA: r = b = true; break;
  }
  g_leds.rgb(r, g, b);
}

sb::BuzzPattern toPattern(uint8_t b) {
  switch (static_cast<sb::Beep>(b)) {
    case sb::Beep::TAP: return sb::BuzzPattern::TAP;
    case sb::Beep::OK: return sb::BuzzPattern::OK;
    case sb::Beep::ERROR: return sb::BuzzPattern::ERROR;
    case sb::Beep::ALERT: return sb::BuzzPattern::ALERT;
    case sb::Beep::UNLOCK: return sb::BuzzPattern::UNLOCK;
  }
  return sb::BuzzPattern::TAP;
}

}  // namespace

void uiTask(void*) {
  esp_task_wdt_add(nullptr);
  g_buzzer.begin(PIN_BUZZER);
  xSemaphoreTake(i2cMutex, portMAX_DELAY);
  if (!g_pcf.begin(Wire, I2C_ADDR_PCF8574, 0xFF)) log_e("PCF8574 (0x20) missing");
  g_leds.begin();
  if (!g_lcd.begin(Wire, I2C_ADDR_LCD)) log_e("LCD (0x27) missing");
  g_lcd.printRow(0, "   SMART WASTE BIN");
  g_lcd.printRow(1, "Starting...");
  xSemaphoreGive(i2cMutex);

  uint32_t shownVersion = 0;
  UiModel shown = {};
  bool blOn = true;
  uint32_t dimSince = 0;

  for (;;) {
    const uint32_t now = millis();
    uint8_t b;
    while (xQueueReceive(buzzQueue, &b, 0) == pdTRUE) g_buzzer.play(toPattern(b), now);
    g_buzzer.update(now);

    UiModel m;
    xSemaphoreTake(uiMutex, portMAX_DELAY);
    m = ui;
    xSemaphoreGive(uiMutex);

    if (m.version != shownVersion) {
      shownVersion = m.version;
      xSemaphoreTake(i2cMutex, portMAX_DELAY);
      for (int r = 0; r < 4; ++r) {
        if (strcmp(m.lines[r], shown.lines[r]) != 0) g_lcd.printRow(r, m.lines[r]);
      }
      for (uint8_t i = 0; i < 4; ++i) {
        if (m.full[i] != shown.full[i]) g_leds.full(i, m.full[i]);
      }
      if (m.rgb != shown.rgb) applyRgb(m.rgb);
      const bool wantBl = m.backlight;
      if (wantBl != blOn) {
        g_lcd.backlight(wantBl);
        blOn = wantBl;
        if (wantBl) dimSince = now;
      }
      xSemaphoreGive(i2cMutex);
      if (m.dim && !shown.dim) dimSince = now;
      shown = m;
    }
    // Low power: the backpack cannot dim, so switch the backlight off early.
    if (shown.dim && blOn && now - dimSince >= kDimBacklightMs) {
      xSemaphoreTake(i2cMutex, portMAX_DELAY);
      g_lcd.backlight(false);
      xSemaphoreGive(i2cMutex);
      blOn = false;
    }
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(kFrameMs));
  }
}

}  // namespace app
