#include "at_parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace sb {
namespace at {

bool startsWith(const char* s, const char* prefix) {
  return s != nullptr && prefix != nullptr && strncmp(s, prefix, strlen(prefix)) == 0;
}

LineKind classify(const char* line) {
  if (line == nullptr || line[0] == '\0') return LineKind::EMPTY;
  if (strcmp(line, "OK") == 0) return LineKind::OK;
  if (strcmp(line, "ERROR") == 0) return LineKind::ERROR;
  if (startsWith(line, "+CME ERROR")) return LineKind::CME_ERROR;
  if (startsWith(line, "+CMS ERROR")) return LineKind::CMS_ERROR;
  if (strcmp(line, "DOWNLOAD") == 0) return LineKind::DOWNLOAD;
  if (line[0] == '+' || line[0] == '*') return LineKind::URC;
  return LineKind::TEXT;
}

namespace {
// Returns pointer after "<prefix>" and optional spaces, or nullptr.
const char* after(const char* line, const char* prefix) {
  if (!startsWith(line, prefix)) return nullptr;
  const char* p = line + strlen(prefix);
  while (*p == ' ') ++p;
  return p;
}
}  // namespace

bool parseCsq(const char* line, int& rssi, int& ber) {
  const char* p = after(line, "+CSQ:");
  return p != nullptr && sscanf(p, "%d,%d", &rssi, &ber) == 2;
}

int csqToDbm(int rssi) {
  if (rssi < 0 || rssi > 31) return 0;
  return -113 + 2 * rssi;
}

bool parseReg(const char* line, int& stat) {
  const char* p = after(line, "+CREG:");
  if (!p) p = after(line, "+CEREG:");
  if (!p) p = after(line, "+CGREG:");
  if (!p) return false;
  int a = 0, b = 0;
  const int n = sscanf(p, "%d,%d", &a, &b);
  if (n == 2) {
    stat = b;  // read form: <n>,<stat>[,...]
    return true;
  }
  if (n == 1) {
    stat = a;  // URC form: <stat>
    return true;
  }
  return false;
}

bool isRegistered(int stat) { return stat == 1 || stat == 5; }

bool parseCpinReady(const char* line) {
  const char* p = after(line, "+CPIN:");
  return p != nullptr && strncmp(p, "READY", 5) == 0;
}

bool parseCgatt(const char* line, int& state) {
  const char* p = after(line, "+CGATT:");
  return p != nullptr && sscanf(p, "%d", &state) == 1;
}

bool parseHttpAction(const char* line, int& method, int& status, uint32_t& dataLen) {
  const char* p = after(line, "+HTTPACTION:");
  unsigned long len = 0;
  if (p == nullptr || sscanf(p, "%d,%d,%lu", &method, &status, &len) != 3) return false;
  dataLen = static_cast<uint32_t>(len);
  return true;
}

bool parseHttpReadChunk(const char* line, uint32_t& len) {
  const char* p = after(line, "+HTTPREAD:");
  if (p == nullptr || startsWith(p, "LEN")) return false;
  char* end = nullptr;
  const unsigned long v = strtoul(p, &end, 10);
  if (end == p) return false;
  len = static_cast<uint32_t>(v);
  return true;
}

int32_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int32_t>(doe) - 719468;
}

bool parseCclk(const char* line, uint32_t& unixUtc) {
  const char* p = after(line, "+CCLK:");
  if (p == nullptr) return false;
  if (*p == '"') ++p;
  int yy, mo, dd, hh, mi, ss, tz = 0;
  char sign = '+';
  const int n = sscanf(p, "%d/%d/%d,%d:%d:%d%c%d", &yy, &mo, &dd, &hh, &mi, &ss, &sign, &tz);
  if (n < 6) return false;
  if (mo < 1 || mo > 12 || dd < 1 || dd > 31 || hh > 23 || mi > 59 || ss > 60) return false;
  const int year = 2000 + yy;
  if (year < 2024) return false;  // module clock not yet set from the network
  int64_t t = static_cast<int64_t>(daysFromCivil(year, static_cast<unsigned>(mo), static_cast<unsigned>(dd))) * 86400 +
              hh * 3600 + mi * 60 + ss;
  if (n == 8) {
    const int offset = tz * 15 * 60;  // quarters of an hour
    t += (sign == '-') ? offset : -offset;  // local -> UTC
  }
  if (t < 0) return false;
  unixUtc = static_cast<uint32_t>(t);
  return true;
}

bool parseCmgs(const char* line, int& mr) {
  const char* p = after(line, "+CMGS:");
  return p != nullptr && sscanf(p, "%d", &mr) == 1;
}

}  // namespace at
}  // namespace sb
