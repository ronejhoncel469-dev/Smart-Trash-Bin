#include "a7670.h"

#include <stdio.h>
#include <string.h>

#include "at_parse.h"

namespace sb {
namespace at {

namespace {
constexpr uint32_t kCmdMs = 2000;
constexpr uint32_t kHttpParaMs = 5000;
constexpr uint32_t kDownloadPromptMs = 5000;
constexpr uint32_t kHttpDataInputS = 10;  // <time> for AT+HTTPDATA (range 10-65535 s)
constexpr uint32_t kReadMs = 10000;
constexpr uint32_t kRegPollMs = 2000;
constexpr uint8_t kSslCtx = 0;
constexpr char kCtrlZ = 0x1A;
}  // namespace

bool A7670::begin(const char* apn, uint32_t bootTimeoutMs) {
  bool alive = false;
  // Module powers on by itself; it answers once its boot is done.
  for (uint32_t waited = 0; waited < bootTimeoutMs; waited += 1000) {
    if (at_.command("AT", 1000) == Result::OK) {
      alive = true;
      break;
    }
  }
  if (!alive) return false;
  at_.command("ATE0", kCmdMs);
  at_.command("AT+CMEE=2", kCmdMs);  // verbose +CME ERROR text
  char line[64];
  bool simReady = false;
  for (int i = 0; i < 10 && !simReady; ++i) {
    simReady = at_.command("AT+CPIN?", 5000, "+CPIN:", line, sizeof(line)) == Result::OK &&
               parseCpinReady(line);
  }
  if (!simReady) return false;
  char cmd[96];
  snprintf(cmd, sizeof(cmd), "AT+CGDCONT=1,\"IP\",\"%s\"", apn);
  if (at_.command(cmd, kCmdMs) != Result::OK) return false;
  at_.command("AT+CTZU=1", kCmdMs);  // update RTC + time zone from the network (NITZ)
  // SSL context 0: any TLS version, no certificate check (server auth is the
  // device key over TLS; see docs/DECISIONS.md), SNI on (needed by Vercel).
  sslReady_ = at_.command("AT+CSSLCFG=\"sslversion\",0,4", kCmdMs) == Result::OK &&
              at_.command("AT+CSSLCFG=\"authmode\",0,0", kCmdMs) == Result::OK &&
              at_.command("AT+CSSLCFG=\"enableSNI\",0,1", kCmdMs) == Result::OK;
  return true;
}

bool A7670::registered() {
  char line[64];
  int stat = 0;
  if (at_.command("AT+CEREG?", kCmdMs, "+CEREG:", line, sizeof(line)) == Result::OK &&
      parseReg(line, stat) && isRegistered(stat)) {
    return true;
  }
  return at_.command("AT+CREG?", kCmdMs, "+CREG:", line, sizeof(line)) == Result::OK &&
         parseReg(line, stat) && isRegistered(stat);
}

bool A7670::waitNetwork(uint32_t timeoutMs) {
  for (uint32_t waited = 0; waited <= timeoutMs; waited += kRegPollMs) {
    if (registered()) {
      char line[32];
      int att = 0;
      if (at_.command("AT+CGATT?", kCmdMs, "+CGATT:", line, sizeof(line)) == Result::OK &&
          parseCgatt(line, att) && att == 1) {
        return true;
      }
    }
    // let the caller's idle() hook run (feeds the WDT) while we wait
    at_.waitLine("\x01never", kRegPollMs);
  }
  return false;
}

int A7670::signalDbm() {
  char line[32];
  int rssi = 99, ber = 99;
  if (at_.command("AT+CSQ", kCmdMs, "+CSQ:", line, sizeof(line)) != Result::OK) return 0;
  if (!parseCsq(line, rssi, ber)) return 0;
  return csqToDbm(rssi);
}

HttpResult A7670::http(int method, const char* url, const char* header, const char* contentType,
                       const char* body, size_t bodyLen, char* resp, size_t respCap,
                       uint32_t actionTimeoutMs) {
  HttpResult r;
  char cmd[320];
  at_.command("AT+HTTPTERM", kCmdMs);  // clean slate; ERROR is fine if not initialised
  if (at_.command("AT+HTTPINIT", kCmdMs) != Result::OK) return r;

  bool ok = true;
  snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"URL\",\"%s\"", url);
  ok = ok && at_.command(cmd, kHttpParaMs) == Result::OK;
  if (ok && strncmp(url, "https://", 8) == 0 && sslReady_) {
    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"SSLCFG\",%u", kSslCtx);
    ok = at_.command(cmd, kHttpParaMs) == Result::OK;
  }
  if (ok && header && header[0]) {
    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"USERDATA\",\"%s\"", header);
    ok = at_.command(cmd, kHttpParaMs) == Result::OK;
  }
  if (ok && method == 1) {
    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"CONTENT\",\"%s\"",
             contentType ? contentType : "application/json");
    ok = at_.command(cmd, kHttpParaMs) == Result::OK;
    if (ok && body && bodyLen > 0) {
      snprintf(cmd, sizeof(cmd), "AT+HTTPDATA=%u,%u", static_cast<unsigned>(bodyLen),
               static_cast<unsigned>(kHttpDataInputS));
      at_.sendCmd(cmd);
      ok = at_.waitLine("DOWNLOAD", kDownloadPromptMs);
      if (ok) {
        at_.sendRaw(body, bodyLen);
        ok = at_.waitLine("OK", kHttpDataInputS * 1000);
      }
    }
  }
  if (!ok) {
    at_.command("AT+HTTPTERM", kCmdMs);
    return r;
  }

  snprintf(cmd, sizeof(cmd), "AT+HTTPACTION=%d", method);
  if (at_.command(cmd, kCmdMs) != Result::OK) {
    at_.command("AT+HTTPTERM", kCmdMs);
    return r;
  }
  char line[96];
  int m = 0;
  if (!at_.waitLine("+HTTPACTION:", actionTimeoutMs, line, sizeof(line)) ||
      !parseHttpAction(line, m, r.status, r.totalLen)) {
    at_.command("AT+HTTPTERM", kCmdMs);
    return r;
  }
  r.ok = r.status < 600;  // 7xx = module/network error code

  if (r.ok && r.totalLen > 0 && resp && respCap > 1) {
    const uint32_t want = r.totalLen < respCap - 1 ? r.totalLen : static_cast<uint32_t>(respCap - 1);
    snprintf(cmd, sizeof(cmd), "AT+HTTPREAD=0,%lu", static_cast<unsigned long>(want));
    at_.sendCmd(cmd);
    // Manual: "OK" then "+HTTPREAD: <len>", <data>, "+HTTPREAD: 0".
    // waitLine skips the OK, whichever order the firmware uses.
    uint32_t chunk = 0;
    if (at_.waitLine("+HTTPREAD:", kReadMs, line, sizeof(line)) && parseHttpReadChunk(line, chunk) &&
        chunk <= want && at_.readBytes(resp, chunk, kReadMs)) {
      resp[chunk] = '\0';
      r.bodyLen = chunk;
      at_.waitLine("+HTTPREAD: 0", kReadMs);
    } else {
      resp[0] = '\0';
    }
  } else if (resp && respCap) {
    resp[0] = '\0';
  }
  at_.command("AT+HTTPTERM", kCmdMs);
  return r;
}

bool A7670::sendSms(const char* number, const char* text, uint32_t timeoutMs) {
  if (at_.command("AT+CMGF=1", kCmdMs) != Result::OK) return false;
  at_.command("AT+CSCS=\"GSM\"", kCmdMs);
  char cmd[48];
  snprintf(cmd, sizeof(cmd), "AT+CMGS=\"%s\"", number);
  at_.sendCmd(cmd);
  if (!at_.waitPrompt('>', 5000)) return false;
  const size_t n = strnlen(text, 160);  // one SMS segment
  at_.sendRaw(text, n);
  at_.sendRaw(&kCtrlZ, 1);
  char line[32];
  if (!at_.waitLine("+CMGS:", timeoutMs, line, sizeof(line))) return false;
  int mr = 0;
  if (!parseCmgs(line, mr)) return false;
  at_.waitLine("OK", kCmdMs);
  return true;
}

bool A7670::networkTime(uint32_t& unixUtc) {
  char line[64];
  return at_.command("AT+CCLK?", kCmdMs, "+CCLK:", line, sizeof(line)) == Result::OK &&
         parseCclk(line, unixUtc);
}

}  // namespace at
}  // namespace sb
