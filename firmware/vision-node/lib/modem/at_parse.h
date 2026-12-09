// Parsers for SIMCom A76XX (A7670E) AT responses. Pure C++, host-tested.
// Formats checked against "A76XX Series AT Command Manual V1.12".
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sb {
namespace at {

enum class LineKind : uint8_t { OK, ERROR, CME_ERROR, CMS_ERROR, DOWNLOAD, URC, TEXT, EMPTY };
LineKind classify(const char* line);

bool startsWith(const char* s, const char* prefix);

// "+CSQ: <rssi>,<ber>"  rssi 0..31, 99 = unknown
bool parseCsq(const char* line, int& rssi, int& ber);
// rssi -> dBm (-113 + 2*rssi); returns 0 when unknown (99)
int csqToDbm(int rssi);

// "+CREG: <n>,<stat>" / "+CEREG: <n>,<stat>" / "+CGREG: ..."; also the URC form "+CREG: <stat>"
bool parseReg(const char* line, int& stat);
bool isRegistered(int stat);  // 1 = home, 5 = roaming

// "+CPIN: READY"
bool parseCpinReady(const char* line);

// "+CGATT: <state>"
bool parseCgatt(const char* line, int& state);

// "+HTTPACTION: <method>,<statuscode|errcode>,<datalen>"  (errcode >= 700 = module error)
bool parseHttpAction(const char* line, int& method, int& status, uint32_t& dataLen);

// "+HTTPREAD: <data_len>" (not the "+HTTPREAD: LEN,<len>" query form)
bool parseHttpReadChunk(const char* line, uint32_t& len);

// "+CCLK: \"yy/MM/dd,hh:mm:ss±zz\""  zz = quarter hours. Converts to UTC unix seconds.
bool parseCclk(const char* line, uint32_t& unixUtc);

// "+CMGS: <mr>"
bool parseCmgs(const char* line, int& mr);

// days since 1970-01-01 for a civil date (proleptic Gregorian)
int32_t daysFromCivil(int y, unsigned m, unsigned d);

}  // namespace at
}  // namespace sb
