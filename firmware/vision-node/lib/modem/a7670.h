// SIMCom A7670E driver on top of AtClient: network attach, HTTPS via the
// module's own HTTP(S) stack, SMS (text mode) and network time.
// Command syntax per "A76XX Series AT Command Manual V1.12" (sections 16 HTTP,
// 19 SSL, SMS, CCLK). Pure C++: host-tested with a scripted fake modem.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "at_client.h"

namespace sb {
namespace at {

struct HttpResult {
  bool ok = false;        // transport worked and a status code came back
  int status = 0;         // HTTP status, or module errcode (>= 700)
  uint32_t bodyLen = 0;   // bytes copied into the caller's buffer
  uint32_t totalLen = 0;  // bytes the server sent
};

class A7670 {
 public:
  explicit A7670(AtClient& at) : at_(at) {}

  // Waits for the module to answer AT (auto power-on), echo off, SIM ready,
  // sets the APN, configures SSL context 0. Does not wait for registration.
  bool begin(const char* apn, uint32_t bootTimeoutMs = 20000);
  // Polls CEREG/CREG until registered, then checks GPRS attach.
  bool waitNetwork(uint32_t timeoutMs);
  bool registered();
  int signalDbm();  // 0 when unknown

  // method: 0 = GET, 1 = POST. `header` is one custom header line, e.g.
  // "X-Device-Key: abc" (sent with HTTPPARA "USERDATA"). Body may be null for GET.
  HttpResult http(int method, const char* url, const char* header, const char* contentType,
                  const char* body, size_t bodyLen, char* resp, size_t respCap,
                  uint32_t actionTimeoutMs);

  bool sendSms(const char* number, const char* text, uint32_t timeoutMs);
  bool networkTime(uint32_t& unixUtc);

 private:
  AtClient& at_;
  bool sslReady_ = false;
};

}  // namespace at
}  // namespace sb
