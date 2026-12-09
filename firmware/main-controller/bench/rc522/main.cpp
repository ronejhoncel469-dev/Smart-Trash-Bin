// Bench: RC522 reader. Prints the firmware version and every new card UID
// (copy UIDs into the admin page or seed.sql).
#include "../bench_common.h"
#include "sensors_io.h"

sb::Rfid g_rfid;
uint32_t g_lastCheck = 0;
constexpr uint32_t kHealthEveryMs = 60000;

void setup() {
  bench::begin("rc522");
  const bool ok = g_rfid.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_RC522_SS, RC522_RST_PIN);
  Serial.printf("RC522 %s, version 0x%02X (0x91/0x92 = genuine, 0x00/0xFF = no answer)\n", ok ? "OK" : "NOT FOUND",
                g_rfid.version());
  Serial.println("Tap cards...");
}

void loop() {
  char uid[24];
  if (g_rfid.poll(uid, sizeof(uid))) Serial.printf("card %s\n", uid);
  if (millis() - g_lastCheck > kHealthEveryMs) {
    g_lastCheck = millis();
    Serial.printf("health check: %s\n", g_rfid.healthCheck() ? "ok" : "re-initialised");
  }
  delay(50);
}
