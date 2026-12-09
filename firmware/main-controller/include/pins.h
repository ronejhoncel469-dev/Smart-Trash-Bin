// Main controller (ESP32 DevKit V1, 38-pin) pin map.
// RULE: every GPIO number lives ONLY in this file (see CLAUDE.md).
#pragma once

#include <stdint.h>

// ---- SPI: RC522 only (RC522 powered at 3.3 V) -------------------------------
#define PIN_SPI_SCK      18  // VSPI SCK  -> RC522 SCK
#define PIN_SPI_MISO     19  // VSPI MISO <- RC522 MISO
#define PIN_SPI_MOSI     23  // VSPI MOSI -> RC522 MOSI
#define PIN_RC522_SS      5  // RC522 SDA/CS (strapping pin, has pull-up: fine for CS)
#define RC522_RST_PIN   (-1) // RC522 RST tied to 3V3 on the board: unused

// ---- I2C bus: PCF8574 0x20, INA226 0x40 (load) / 0x41 (solar), LCD 0x27 ------
#define PIN_I2C_SDA      21
#define PIN_I2C_SCL      22

// ---- UART1 <-> ESP32-S3-CAM --------------------------------------------------
#define PIN_LINK_RX      16  // UART1 RX <- S3 GPIO42 (TX)
#define PIN_LINK_TX      17  // UART1 TX -> S3 GPIO41 (RX)

// ---- Servos (LEDC PWM, 50 Hz) -----------------------------------------------
#define PIN_SERVO_MAIN   32  // MG996R #1: rotate tray to compartment
#define PIN_SERVO_FLAP   33  // MG996R #2: tilt flap to drop the item

// ---- HC-SR04 x4 (order: plastic, paper, metal, unknown) -----------------------
#define PIN_US_TRIG_1     4  // plastic
#define PIN_US_TRIG_2    13  // paper
#define PIN_US_TRIG_3    14  // metal
#define PIN_US_TRIG_4    27  // unknown
#define PIN_US_ECHO_1    34  // input-only, via 5V->3V3 divider
#define PIN_US_ECHO_2    35  // input-only, via divider
#define PIN_US_ECHO_3    36  // input-only (SVP), via divider
#define PIN_US_ECHO_4    39  // input-only (SVN), via divider

// ---- Outputs ----------------------------------------------------------------
#define PIN_SOLENOID      2  // MOSFET gate, active HIGH, max 5 s (onboard LED shares it)
#define PIN_BUZZER       12  // transistor base; MUST stay LOW at boot (strapping: flash voltage)

// ---- Spare: 15, 25, 26 -------------------------------------------------------

// ---- PCF8574 (0x20) bit map: all LEDs ACTIVE-LOW -----------------------------
#define PCF_BIT_FULL_1    0  // red "full" LED plastic
#define PCF_BIT_FULL_2    1  // red "full" LED paper
#define PCF_BIT_FULL_3    2  // red "full" LED metal
#define PCF_BIT_FULL_4    3  // red "full" LED unknown
#define PCF_BIT_RGB_R     4  // common-anode RGB, red   (active-low)
#define PCF_BIT_RGB_G     5  // common-anode RGB, green (active-low)
#define PCF_BIT_RGB_B     6  // common-anode RGB, blue  (active-low)
#define PCF_BIT_SPARE     7

// ---- I2C addresses -------------------------------------------------------------
#define I2C_ADDR_PCF8574     0x20
#define I2C_ADDR_INA_LOAD    0x40
#define I2C_ADDR_INA_SOLAR   0x41
#define I2C_ADDR_LCD         0x27

// ---- Compile-time check: no GPIO assigned twice ----------------------------------
namespace pins_check {
constexpr int kAll[] = {PIN_SPI_SCK,   PIN_SPI_MISO,  PIN_SPI_MOSI,  PIN_RC522_SS,
                        PIN_I2C_SDA,   PIN_I2C_SCL,   PIN_LINK_RX,   PIN_LINK_TX,
                        PIN_SERVO_MAIN, PIN_SERVO_FLAP, PIN_US_TRIG_1, PIN_US_TRIG_2,
                        PIN_US_TRIG_3, PIN_US_TRIG_4, PIN_US_ECHO_1, PIN_US_ECHO_2,
                        PIN_US_ECHO_3, PIN_US_ECHO_4, PIN_SOLENOID,  PIN_BUZZER};
constexpr bool unique(const int* a, unsigned n) {
  for (unsigned i = 0; i < n; ++i)
    for (unsigned j = i + 1; j < n; ++j)
      if (a[i] >= 0 && a[i] == a[j]) return false;
  return true;
}
static_assert(unique(kAll, sizeof(kAll) / sizeof(kAll[0])), "pins.h: a GPIO is assigned twice");
constexpr int kPcf[] = {PCF_BIT_FULL_1, PCF_BIT_FULL_2, PCF_BIT_FULL_3, PCF_BIT_FULL_4,
                        PCF_BIT_RGB_R,  PCF_BIT_RGB_G,  PCF_BIT_RGB_B,  PCF_BIT_SPARE};
static_assert(unique(kPcf, 8), "pins.h: a PCF8574 bit is assigned twice");
}  // namespace pins_check

// Convenience tables (index 0..3 = plastic, paper, metal, unknown)
static const uint8_t kUsTrigPins[4] = {PIN_US_TRIG_1, PIN_US_TRIG_2, PIN_US_TRIG_3, PIN_US_TRIG_4};
static const uint8_t kUsEchoPins[4] = {PIN_US_ECHO_1, PIN_US_ECHO_2, PIN_US_ECHO_3, PIN_US_ECHO_4};
static const uint8_t kPcfFullBits[4] = {PCF_BIT_FULL_1, PCF_BIT_FULL_2, PCF_BIT_FULL_3, PCF_BIT_FULL_4};
