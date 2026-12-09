// Bench: SIMCom A7670E through the same driver the firmware uses.
// Commands (USB serial):
//   at <cmd>            raw AT command, e.g. "at AT+CSQ"
//   net                 attach (APN from config/NVS default) and show signal
//   time                network time (AT+CCLK?)
//   sms <number> <text> send an SMS (text mode)
//   get <https url>     HTTPS GET, prints status + first 300 bytes
//   post <https url>    HTTPS POST {"ping":1}
#include <esp_task_wdt.h>

#include "../bench_common.h"
#include "a7670.h"

class Stream2 : public sb::at::AtStream {
 public:
  size_t write(const uint8_t* d, size_t n) override { return Serial2.write(d, n); }
  int read() override { return Serial2.read(); }
  uint32_t millis() override { return ::millis(); }
  void idle() override { delay(1); }
};

Stream2 g_stream;
sb::at::AtClient g_at(g_stream);
sb::at::A7670 g_modem(g_at);
char g_resp[2048];

void urc(const char* line, void*) { Serial.printf("URC: %s\n", line); }

void setup() {
  bench::begin("modem");
  Serial2.begin(cfg::kModemBaud, SERIAL_8N1, PIN_MODEM_RX, PIN_MODEM_TX);
  g_at.onUrc(urc, nullptr);
  Serial.printf("begin(apn=%s): %s\n", cfg::kDefaultApn, g_modem.begin(cfg::kDefaultApn) ? "ok" : "FAILED");
  Serial.println("commands: at <cmd> | net | time | sms <number> <text> | get <url> | post <url>");
}

void loop() {
  g_at.poll();
  String line;
  if (!bench::readLine(line) || line.length() == 0) return;
  if (line.startsWith("at ")) {
    char out[200] = {};
    const auto r = g_at.command(line.substring(3).c_str(), 10000, "+", out, sizeof(out));
    Serial.printf("%s %s %s\n", r == sb::at::Result::OK ? "OK" : r == sb::at::Result::ERROR ? "ERROR" : "TIMEOUT", out,
                  g_at.lastError());
  } else if (line == "net") {
    const uint32_t t0 = millis();
    const bool ok = g_modem.waitNetwork(cfg::kNetRegTimeoutMs);
    Serial.printf("network %s after %lu ms, signal %d dBm\n", ok ? "REGISTERED" : "NOT registered",
                  static_cast<unsigned long>(millis() - t0), g_modem.signalDbm());
  } else if (line == "time") {
    uint32_t ts = 0;
    Serial.printf("CCLK %s: %lu\n", g_modem.networkTime(ts) ? "ok" : "not set", static_cast<unsigned long>(ts));
  } else if (line.startsWith("sms ")) {
    const int sp = line.indexOf(' ', 4);
    if (sp < 0) return;
    const uint32_t t0 = millis();
    const bool ok = g_modem.sendSms(line.substring(4, sp).c_str(), line.substring(sp + 1).c_str(), cfg::kSmsTimeoutMs);
    Serial.printf("SMS %s in %lu ms\n", ok ? "sent" : "FAILED", static_cast<unsigned long>(millis() - t0));
  } else if (line.startsWith("get ") || line.startsWith("post ")) {
    const bool post = line.startsWith("post ");
    const String url = line.substring(post ? 5 : 4);
    const char* body = "{\"ping\":1}";
    const uint32_t t0 = millis();
    const auto r = g_modem.http(post ? 1 : 0, url.c_str(), nullptr, "application/json", post ? body : nullptr,
                                post ? strlen(body) : 0, g_resp, sizeof(g_resp), cfg::kHttpTimeoutMs);
    Serial.printf("ok=%d status=%d len=%lu/%lu in %lu ms\n%.300s\n", r.ok, r.status,
                  static_cast<unsigned long>(r.bodyLen), static_cast<unsigned long>(r.totalLen),
                  static_cast<unsigned long>(millis() - t0), g_resp);
  }
}
