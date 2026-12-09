// Host tests for the A7670E AT layer: response parsers and full command flows
// (HTTPS POST/GET, SMS, network time) against a scripted fake modem.
#include <string.h>
#include <unity.h>

#include <deque>
#include <string>
#include <vector>

#include "a7670.h"
#include "at_client.h"
#include "at_parse.h"

using namespace sb::at;

void setUp() {}
void tearDown() {}

// ---- scripted fake modem -----------------------------------------------------------------
// Each step: when the bytes written so far contain `expect`, the fake replies
// with `reply`. Steps run strictly in order.
struct Step {
  std::string expect;
  std::string reply;
};

class FakeModem : public AtStream {
 public:
  std::vector<Step> steps;
  size_t next = 0;
  std::string tx;          // everything written, for assertions
  std::string pendingTx;   // not yet matched
  std::deque<char> rx;
  uint32_t now = 0;

  size_t write(const uint8_t* d, size_t n) override {
    tx.append(reinterpret_cast<const char*>(d), n);
    pendingTx.append(reinterpret_cast<const char*>(d), n);
    while (next < steps.size()) {
      const size_t at = pendingTx.find(steps[next].expect);
      if (at == std::string::npos) break;
      pendingTx.erase(0, at + steps[next].expect.size());
      for (char c : steps[next].reply) rx.push_back(c);
      ++next;
    }
    return n;
  }
  int read() override {
    if (rx.empty()) return -1;
    const char c = rx.front();
    rx.pop_front();
    return static_cast<unsigned char>(c);
  }
  uint32_t millis() override { return now; }
  void idle() override { now += 10; }  // time passes while waiting
  bool done() const { return next == steps.size(); }
};

static std::string ok(const std::string& s = "") { return s + "\r\nOK\r\n"; }

// ---- parsers ------------------------------------------------------------------------------------
void test_classify() {
  TEST_ASSERT_EQUAL(LineKind::OK, classify("OK"));
  TEST_ASSERT_EQUAL(LineKind::ERROR, classify("ERROR"));
  TEST_ASSERT_EQUAL(LineKind::CME_ERROR, classify("+CME ERROR: SIM not inserted"));
  TEST_ASSERT_EQUAL(LineKind::CMS_ERROR, classify("+CMS ERROR: 500"));
  TEST_ASSERT_EQUAL(LineKind::DOWNLOAD, classify("DOWNLOAD"));
  TEST_ASSERT_EQUAL(LineKind::URC, classify("+HTTPACTION: 1,200,15"));
  TEST_ASSERT_EQUAL(LineKind::URC, classify("*ATREADY: 1"));
  TEST_ASSERT_EQUAL(LineKind::TEXT, classify("RDY"));
  TEST_ASSERT_EQUAL(LineKind::EMPTY, classify(""));
}

void test_parse_csq() {
  int rssi, ber;
  TEST_ASSERT_TRUE(parseCsq("+CSQ: 20,99", rssi, ber));
  TEST_ASSERT_EQUAL(20, rssi);
  TEST_ASSERT_EQUAL(-73, csqToDbm(rssi));
  TEST_ASSERT_EQUAL(0, csqToDbm(99));
  TEST_ASSERT_FALSE(parseCsq("+CREG: 0,1", rssi, ber));
}

void test_parse_registration() {
  int st;
  TEST_ASSERT_TRUE(parseReg("+CEREG: 0,1", st));
  TEST_ASSERT_TRUE(isRegistered(st));
  TEST_ASSERT_TRUE(parseReg("+CREG: 0,5", st));
  TEST_ASSERT_TRUE(isRegistered(st));
  TEST_ASSERT_TRUE(parseReg("+CEREG: 2", st));  // URC form, searching
  TEST_ASSERT_FALSE(isRegistered(st));
  TEST_ASSERT_TRUE(parseReg("+CEREG: 2,1,\"1A2B\",\"01C2D3E4\",7", st));
  TEST_ASSERT_EQUAL(1, st);
  TEST_ASSERT_TRUE(parseCpinReady("+CPIN: READY"));
  TEST_ASSERT_FALSE(parseCpinReady("+CPIN: SIM PIN"));
}

void test_parse_http() {
  int m, status;
  uint32_t len;
  TEST_ASSERT_TRUE(parseHttpAction("+HTTPACTION: 1,200,15", m, status, len));
  TEST_ASSERT_EQUAL(1, m);
  TEST_ASSERT_EQUAL(200, status);
  TEST_ASSERT_EQUAL_UINT32(15, len);
  TEST_ASSERT_TRUE(parseHttpAction("+HTTPACTION: 0,713,0", m, status, len));  // DNS fail
  TEST_ASSERT_EQUAL(713, status);
  uint32_t chunk;
  TEST_ASSERT_TRUE(parseHttpReadChunk("+HTTPREAD: 500", chunk));
  TEST_ASSERT_EQUAL_UINT32(500, chunk);
  TEST_ASSERT_FALSE(parseHttpReadChunk("+HTTPREAD: LEN,22505", chunk));
}

void test_parse_cclk_with_quarter_hour_timezone() {
  uint32_t t;
  // 2024-12-10 08:30:00 at GMT+8 (+32 quarters) == 2024-12-10 00:30:00 UTC == 1733790600
  TEST_ASSERT_TRUE(parseCclk("+CCLK: \"24/12/10,08:30:00+32\"", t));
  TEST_ASSERT_EQUAL_UINT32(1733790600u, t);
  TEST_ASSERT_TRUE(parseCclk("+CCLK: \"24/12/10,00:30:00+00\"", t));
  TEST_ASSERT_EQUAL_UINT32(1733790600u, t);
  TEST_ASSERT_TRUE(parseCclk("+CCLK: \"24/12/09,20:30:00-16\"", t));  // GMT-4
  TEST_ASSERT_EQUAL_UINT32(1733790600u, t);
  // factory clock before the network sets it is rejected
  TEST_ASSERT_FALSE(parseCclk("+CCLK: \"04/01/01,00:00:12+00\"", t));
  TEST_ASSERT_FALSE(parseCclk("+CCLK: garbage", t));
}

void test_days_from_civil() {
  TEST_ASSERT_EQUAL_INT32(0, daysFromCivil(1970, 1, 1));
  TEST_ASSERT_EQUAL_INT32(19723, daysFromCivil(2024, 1, 1));
  TEST_ASSERT_EQUAL_INT32(19782, daysFromCivil(2024, 2, 29));
}

void test_parse_cmgs() {
  int mr;
  TEST_ASSERT_TRUE(parseCmgs("+CMGS: 12", mr));
  TEST_ASSERT_EQUAL(12, mr);
}

// ---- AtClient -----------------------------------------------------------------------------------
void test_command_ok_capture_and_urc() {
  FakeModem fm;
  fm.steps = {{"AT+CSQ\r", "\r\n+CPIN: READY\r\n+CSQ: 18,99\r\n\r\nOK\r\n"}};
  AtClient at(fm);
  static std::vector<std::string> urcs;
  urcs.clear();
  at.onUrc([](const char* l, void*) { urcs.push_back(l); }, nullptr);
  char line[64];
  TEST_ASSERT_EQUAL(Result::OK, at.command("AT+CSQ", 1000, "+CSQ:", line, sizeof(line)));
  TEST_ASSERT_EQUAL_STRING("+CSQ: 18,99", line);
  TEST_ASSERT_EQUAL(1, urcs.size());
  TEST_ASSERT_EQUAL_STRING("+CPIN: READY", urcs[0].c_str());
}

void test_command_error_and_timeout() {
  FakeModem fm;
  fm.steps = {{"AT+CPIN?\r", "\r\n+CME ERROR: SIM not inserted\r\n"}};
  AtClient at(fm);
  TEST_ASSERT_EQUAL(Result::ERROR, at.command("AT+CPIN?", 1000));
  TEST_ASSERT_EQUAL_STRING("+CME ERROR: SIM not inserted", at.lastError());
  TEST_ASSERT_EQUAL(Result::TIMEOUT, at.command("AT+NOREPLY", 500));
  TEST_ASSERT_GREATER_OR_EQUAL(500, fm.now);
}

void test_command_ignores_echo() {
  FakeModem fm;
  fm.steps = {{"ATE0\r", "ATE0\r\r\nOK\r\n"}};
  AtClient at(fm);
  TEST_ASSERT_EQUAL(Result::OK, at.command("ATE0", 1000));
}

// ---- A7670 flows --------------------------------------------------------------------------------
void test_begin_sets_apn_and_ssl() {
  FakeModem fm;
  fm.steps = {
      {"AT\r", ok()},
      {"ATE0\r", ok()},
      {"AT+CMEE=2\r", ok()},
      {"AT+CPIN?\r", ok("\r\n+CPIN: READY")},
      {"AT+CGDCONT=1,\"IP\",\"internet\"\r", ok()},
      {"AT+CTZU=1\r", ok()},
      {"AT+CSSLCFG=\"sslversion\",0,4\r", ok()},
      {"AT+CSSLCFG=\"authmode\",0,0\r", ok()},
      {"AT+CSSLCFG=\"enableSNI\",0,1\r", ok()},
  };
  AtClient at(fm);
  A7670 modem(at);
  TEST_ASSERT_TRUE(modem.begin("internet"));
  TEST_ASSERT_TRUE(fm.done());
}

void test_wait_network() {
  FakeModem fm;
  fm.steps = {
      {"AT+CEREG?\r", ok("\r\n+CEREG: 0,2")},
      {"AT+CREG?\r", ok("\r\n+CREG: 0,2")},
      {"AT+CEREG?\r", ok("\r\n+CEREG: 0,1")},
      {"AT+CGATT?\r", ok("\r\n+CGATT: 1")},
  };
  AtClient at(fm);
  A7670 modem(at);
  TEST_ASSERT_TRUE(modem.waitNetwork(60000));
  TEST_ASSERT_TRUE(fm.done());
}

static std::vector<Step> postScript(const std::string& body, const std::string& respBody,
                                    bool okBeforeRead) {
  const std::string len = std::to_string(respBody.size());
  std::string readReply = okBeforeRead
                              ? "\r\nOK\r\n\r\n+HTTPREAD: " + len + "\r\n" + respBody + "\r\n+HTTPREAD: 0\r\n"
                              : "\r\n+HTTPREAD: " + len + "\r\n" + respBody + "\r\n+HTTPREAD: 0\r\n\r\nOK\r\n";
  return {
      {"AT+HTTPTERM\r", "\r\nERROR\r\n"},
      {"AT+HTTPINIT\r", ok()},
      {"AT+HTTPPARA=\"URL\",\"https://bin.example.com/api/ingest/events\"\r", ok()},
      {"AT+HTTPPARA=\"SSLCFG\",0\r", ok()},
      {"AT+HTTPPARA=\"USERDATA\",\"X-Device-Key: k123\"\r", ok()},
      {"AT+HTTPPARA=\"CONTENT\",\"application/json\"\r", ok()},
      {"AT+HTTPDATA=" + std::to_string(body.size()) + ",10\r", "\r\nDOWNLOAD\r\n"},
      {body, ok()},
      {"AT+HTTPACTION=1\r", ok() + "\r\n+HTTPACTION: 1,200," + len + "\r\n"},
      {"AT+HTTPREAD=0," + len + "\r", readReply},
      {"AT+HTTPTERM\r", ok()},
  };
}

static void sslSetup(FakeModem& fm, A7670& modem) {
  fm.steps = {{"AT\r", ok()},
              {"ATE0\r", ok()},
              {"AT+CMEE=2\r", ok()},
              {"AT+CPIN?\r", ok("\r\n+CPIN: READY")},
              {"AT+CGDCONT", ok()},
              {"AT+CTZU=1\r", ok()},
              {"sslversion", ok()},
              {"authmode", ok()},
              {"enableSNI", ok()}};
  TEST_ASSERT_TRUE(modem.begin("internet"));
  fm.steps.clear();
  fm.next = 0;
  fm.pendingTx.clear();
}

void test_https_post_full_flow_both_read_orders() {
  for (int order = 0; order < 2; ++order) {
    FakeModem fm;
    AtClient at(fm);
    A7670 modem(at);
    sslSetup(fm, modem);
    const std::string body = "{\"device_id\":\"BIN-001\",\"events\":[]}";
    const std::string resp = "{\"acked_seq\":42}";
    fm.steps = postScript(body, resp, order == 0);
    char buf[128];
    HttpResult r = modem.http(1, "https://bin.example.com/api/ingest/events", "X-Device-Key: k123",
                              "application/json", body.c_str(), body.size(), buf, sizeof(buf), 60000);
    TEST_ASSERT_TRUE(r.ok);
    TEST_ASSERT_EQUAL(200, r.status);
    TEST_ASSERT_EQUAL_UINT32(resp.size(), r.bodyLen);
    TEST_ASSERT_EQUAL_STRING(resp.c_str(), buf);
    TEST_ASSERT_TRUE(fm.done());
  }
}

void test_http_get_truncates_to_buffer() {
  FakeModem fm;
  AtClient at(fm);
  A7670 modem(at);
  sslSetup(fm, modem);
  fm.steps = {
      {"AT+HTTPTERM\r", ok()},
      {"AT+HTTPINIT\r", ok()},
      {"\"URL\"", ok()},
      {"\"SSLCFG\"", ok()},
      {"\"USERDATA\"", ok()},
      {"AT+HTTPACTION=0\r", ok() + "\r\n+HTTPACTION: 0,200,30\r\n"},
      {"AT+HTTPREAD=0,9\r", "\r\nOK\r\n\r\n+HTTPREAD: 9\r\n0123456789\r\n+HTTPREAD: 0\r\n"},
      {"AT+HTTPTERM\r", ok()},
  };
  char buf[10];
  HttpResult r = modem.http(0, "https://x/api/device/cards", "X-Device-Key: k", nullptr, nullptr, 0, buf,
                            sizeof(buf), 60000);
  TEST_ASSERT_TRUE(r.ok);
  TEST_ASSERT_EQUAL_UINT32(30, r.totalLen);
  TEST_ASSERT_EQUAL_UINT32(9, r.bodyLen);
  TEST_ASSERT_EQUAL_STRING("012345678", buf);
}

void test_http_module_error_code() {
  FakeModem fm;
  AtClient at(fm);
  A7670 modem(at);
  fm.steps = {
      {"AT+HTTPTERM\r", ok()},
      {"AT+HTTPINIT\r", ok()},
      {"\"URL\"", ok()},
      {"AT+HTTPACTION=0\r", ok() + "\r\n+HTTPACTION: 0,713,0\r\n"},
      {"AT+HTTPTERM\r", ok()},
  };
  char buf[16];
  HttpResult r = modem.http(0, "http://x/", nullptr, nullptr, nullptr, 0, buf, sizeof(buf), 60000);
  TEST_ASSERT_FALSE(r.ok);
  TEST_ASSERT_EQUAL(713, r.status);
}

void test_http_action_timeout() {
  FakeModem fm;
  AtClient at(fm);
  A7670 modem(at);
  fm.steps = {
      {"AT+HTTPTERM\r", ok()},
      {"AT+HTTPINIT\r", ok()},
      {"\"URL\"", ok()},
      {"AT+HTTPACTION=0\r", ok()},  // URC never comes
      {"AT+HTTPTERM\r", ok()},
  };
  HttpResult r = modem.http(0, "http://x/", nullptr, nullptr, nullptr, 0, nullptr, 0, 3000);
  TEST_ASSERT_FALSE(r.ok);
  TEST_ASSERT_TRUE(fm.done());
}

void test_sms_text_mode() {
  FakeModem fm;
  fm.steps = {
      {"AT+CMGF=1\r", ok()},
      {"AT+CSCS=\"GSM\"\r", ok()},
      {"AT+CMGS=\"+639171234567\"\r", "\r\n> "},
      {"Bin full\x1A", "\r\n+CMGS: 7\r\n\r\nOK\r\n"},
  };
  AtClient at(fm);
  A7670 modem(at);
  TEST_ASSERT_TRUE(modem.sendSms("+639171234567", "Bin full", 60000));
  TEST_ASSERT_TRUE(fm.done());
}

void test_sms_failure() {
  FakeModem fm;
  fm.steps = {
      {"AT+CMGF=1\r", ok()},
      {"AT+CSCS=\"GSM\"\r", ok()},
      {"AT+CMGS=", "\r\n> "},
      {"\x1A", "\r\n+CMS ERROR: 304\r\n"},
  };
  AtClient at(fm);
  A7670 modem(at);
  TEST_ASSERT_FALSE(modem.sendSms("+639171234567", "x", 60000));
}

void test_network_time() {
  FakeModem fm;
  fm.steps = {{"AT+CCLK?\r", ok("\r\n+CCLK: \"24/12/10,08:30:00+32\"")}};
  AtClient at(fm);
  A7670 modem(at);
  uint32_t t = 0;
  TEST_ASSERT_TRUE(modem.networkTime(t));
  TEST_ASSERT_EQUAL_UINT32(1733790600u, t);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_classify);
  RUN_TEST(test_parse_csq);
  RUN_TEST(test_parse_registration);
  RUN_TEST(test_parse_http);
  RUN_TEST(test_parse_cclk_with_quarter_hour_timezone);
  RUN_TEST(test_days_from_civil);
  RUN_TEST(test_parse_cmgs);
  RUN_TEST(test_command_ok_capture_and_urc);
  RUN_TEST(test_command_error_and_timeout);
  RUN_TEST(test_command_ignores_echo);
  RUN_TEST(test_begin_sets_apn_and_ssl);
  RUN_TEST(test_wait_network);
  RUN_TEST(test_https_post_full_flow_both_read_orders);
  RUN_TEST(test_http_get_truncates_to_buffer);
  RUN_TEST(test_http_module_error_code);
  RUN_TEST(test_http_action_timeout);
  RUN_TEST(test_sms_text_mode);
  RUN_TEST(test_sms_failure);
  RUN_TEST(test_network_time);
  return UNITY_END();
}
