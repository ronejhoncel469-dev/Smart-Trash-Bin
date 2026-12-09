// Vision node (ESP32-S3-CAM N16R8) pin map.
// RULE: every GPIO number lives ONLY in this file (see CLAUDE.md).
#pragma once

// Camera: CAMERA_MODEL_ESP32S3_EYE layout (confirmed)
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  15
#define SIOD_GPIO_NUM  4
#define SIOC_GPIO_NUM  5
#define Y2_GPIO_NUM 11
#define Y3_GPIO_NUM 9
#define Y4_GPIO_NUM 8
#define Y5_GPIO_NUM 10
#define Y6_GPIO_NUM 12
#define Y7_GPIO_NUM 18
#define Y8_GPIO_NUM 17
#define Y9_GPIO_NUM 16
#define VSYNC_GPIO_NUM 6
#define HREF_GPIO_NUM  7
#define PCLK_GPIO_NUM  13

// ---- UART1 <-> main ESP32 ------------------------------------------------------
#define PIN_LINK_RX     41  // CHECK ON BOARD: UART1 RX <- main GPIO17 (TX)
#define PIN_LINK_TX     42  // CHECK ON BOARD: UART1 TX -> main GPIO16 (RX)

// ---- Sensors / outputs ----------------------------------------------------------
#define PIN_IR_ITEM      1  // CHECK ON BOARD: IR item sensor (interrupt, active LOW)
#define PIN_INDUCTIVE    2  // CHECK ON BOARD: inductive sensor via PC817, INPUT_PULLUP, LOW = metal
#define PIN_CHAMBER_LED 14  // CHECK ON BOARD: chamber LED MOSFET gate, active HIGH

// ---- UART2 <-> SIMCOM A7670E (3.3 V UART, auto power-on, no PWRKEY) ------------------
#define PIN_MODEM_TX    21  // CHECK ON BOARD: UART2 TX -> A7670E RX
#define PIN_MODEM_RX    47  // CHECK ON BOARD: UART2 RX <- A7670E TX
#define PIN_MODEM_PWRKEY (-1)  // not wired (defaults, docs/DECISIONS.md)

// ---- Onboard microSD, SD_MMC 1-bit: SD_MMC.setPins(CLK, CMD, D0) --------------------
#define PIN_SD_CMD      38
#define PIN_SD_CLK      39
#define PIN_SD_D0       40

// ---- Onboard addressable RGB LED (assumed): boot / network status only --------------
#define PIN_STATUS_RGB  48  // CHECK ON BOARD

// Taken, never reuse: 4-13 and 15-18 camera, 19/20 USB, 35-37 octal PSRAM,
// 0/3/45/46 strapping, 43/44 USB-serial console.

// ---- Compile-time check: no GPIO assigned twice, none on a reserved pin ---------------
namespace pins_check {
constexpr int kAll[] = {XCLK_GPIO_NUM,  SIOD_GPIO_NUM, SIOC_GPIO_NUM,  Y2_GPIO_NUM,     Y3_GPIO_NUM,
                        Y4_GPIO_NUM,    Y5_GPIO_NUM,   Y6_GPIO_NUM,    Y7_GPIO_NUM,     Y8_GPIO_NUM,
                        Y9_GPIO_NUM,    VSYNC_GPIO_NUM, HREF_GPIO_NUM, PCLK_GPIO_NUM,   PIN_LINK_RX,
                        PIN_LINK_TX,    PIN_IR_ITEM,   PIN_INDUCTIVE,  PIN_CHAMBER_LED, PIN_MODEM_TX,
                        PIN_MODEM_RX,   PIN_SD_CMD,    PIN_SD_CLK,     PIN_SD_D0,       PIN_STATUS_RGB};
constexpr int kReserved[] = {0, 3, 19, 20, 35, 36, 37, 43, 44, 45, 46};

constexpr bool unique(const int* a, unsigned n) {
  for (unsigned i = 0; i < n; ++i)
    for (unsigned j = i + 1; j < n; ++j)
      if (a[i] >= 0 && a[i] == a[j]) return false;
  return true;
}
constexpr bool avoidsReserved(const int* a, unsigned n, const int* r, unsigned m) {
  for (unsigned i = 0; i < n; ++i)
    for (unsigned j = 0; j < m; ++j)
      if (a[i] == r[j]) return false;
  return true;
}
constexpr unsigned kN = sizeof(kAll) / sizeof(kAll[0]);
static_assert(unique(kAll, kN), "pins.h: a GPIO is assigned twice");
static_assert(avoidsReserved(kAll, kN, kReserved, sizeof(kReserved) / sizeof(kReserved[0])),
              "pins.h: a GPIO uses a reserved pin (USB, PSRAM, strapping, console)");
}  // namespace pins_check
