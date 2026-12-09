// Bench: confirms every non-camera S3 pin from pins.h (all marked CHECK ON BOARD).
//  - chamber LED (14) blinks, status RGB (48) cycles colours
//  - IR (1) and inductive (2) levels are printed on change
//  - UART1 (41/42): jumper 41<->42 for a loopback test, or connect the main board
//  - UART2 (21/47): sends "AT" to the A7670E and prints the reply
// If a pin is not broken out on your board, pick a free one, change pins.h, re-run.
#include "../bench_common.h"

constexpr uint32_t kBlinkMs = 500;

void setup() {
  bench::begin("pins");
  pinMode(PIN_CHAMBER_LED, OUTPUT);
  pinMode(PIN_IR_ITEM, INPUT_PULLUP);
  pinMode(PIN_INDUCTIVE, INPUT_PULLUP);
  Serial1.begin(cfg::kLinkBaud, SERIAL_8N1, PIN_LINK_RX, PIN_LINK_TX);
  Serial2.begin(cfg::kModemBaud, SERIAL_8N1, PIN_MODEM_RX, PIN_MODEM_TX);
  Serial.println("Wave an item at the IR sensor, hold metal at the inductive sensor.");
}

void loop() {
  static uint32_t next = 0;
  static uint8_t step = 0;
  static int lastIr = -1, lastInd = -1;

  const int ir = digitalRead(PIN_IR_ITEM);
  const int ind = digitalRead(PIN_INDUCTIVE);
  if (ir != lastIr) Serial.printf("IR (GPIO%d) = %s\n", PIN_IR_ITEM, ir == LOW ? "LOW (item)" : "HIGH (clear)");
  if (ind != lastInd) Serial.printf("inductive (GPIO%d) = %s\n", PIN_INDUCTIVE, ind == LOW ? "LOW (metal)" : "HIGH");
  lastIr = ir;
  lastInd = ind;

  if (millis() >= next) {
    next = millis() + kBlinkMs;
    step++;
    digitalWrite(PIN_CHAMBER_LED, step & 1);
    rgbLedWrite(PIN_STATUS_RGB, (step % 3 == 0) ? 32 : 0, (step % 3 == 1) ? 32 : 0, (step % 3 == 2) ? 32 : 0);
    if (step % 4 == 0) {
      Serial1.print("loop-test\n");
      Serial2.print("AT\r");
    }
  }
  while (Serial1.available()) Serial.printf("UART1 rx: %c\n", Serial1.read());
  while (Serial2.available()) Serial.write(Serial2.read());
  delay(5);
}
