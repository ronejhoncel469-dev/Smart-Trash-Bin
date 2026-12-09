#include "bin_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace sb {

namespace {

bool toFloat(const char* s, float lo, float hi, float& out) {
  if (s == nullptr || *s == '\0') return false;
  char* end = nullptr;
  const double v = strtod(s, &end);
  if (end == nullptr || *end != '\0' || v < lo || v > hi) return false;
  out = static_cast<float>(v);
  return true;
}

bool toU32(const char* s, uint32_t lo, uint32_t hi, uint32_t& out) {
  if (s == nullptr || *s == '\0' || *s == '-') return false;
  char* end = nullptr;
  const unsigned long v = strtoul(s, &end, 10);
  if (end == nullptr || *end != '\0' || v < lo || v > hi) return false;
  out = static_cast<uint32_t>(v);
  return true;
}

template <typename T>
bool setU(const char* s, uint32_t lo, uint32_t hi, T& field) {
  uint32_t v;
  if (!toU32(s, lo, hi, v)) return false;
  field = static_cast<T>(v);
  return true;
}

// "servo_angle_3" -> 2 ; returns -1 if not prefix+[1..4]
int indexed(const char* key, const char* prefix) {
  const size_t n = strlen(prefix);
  if (strncmp(key, prefix, n) != 0) return -1;
  const char c = key[n];
  if (c < '1' || c > '4' || key[n + 1] != '\0') return -1;
  return c - '1';
}

}  // namespace

bool BinConfig::apply(const char* key, const char* value) {
  if (key == nullptr || value == nullptr) return false;
  int i;
  if (strcmp(key, "min_conf") == 0) return toFloat(value, 0.f, 1.f, minConf);
  if (strcmp(key, "metal_min_conf") == 0) return toFloat(value, 0.f, 1.f, metalMinConf);
  if ((i = indexed(key, "servo_angle_")) >= 0) return setU(value, 0, 180, servoAngle[i]);
  if (strcmp(key, "servo_home") == 0) return setU(value, 0, 180, servoHome);
  if (strcmp(key, "flap_level") == 0) return setU(value, 0, 180, flapLevel);
  if (strcmp(key, "flap_tilt") == 0) return setU(value, 10, 90, flapTilt);
  if ((i = indexed(key, "empty_depth_")) >= 0) return toFloat(value, 5.f, 300.f, emptyDepthCm[i]);
  if (strcmp(key, "full_pct") == 0) return setU(value, 50, 100, fullPct);
  if (strcmp(key, "clear_pct") == 0) return setU(value, 0, 49, clearPct);
  if (strcmp(key, "low_batt_v") == 0) return toFloat(value, 9.f, 15.f, lowBattV);
  if (strcmp(key, "crit_batt_v") == 0) return toFloat(value, 9.f, 15.f, critBattV);
  if (strcmp(key, "session_s") == 0) {
    uint32_t s;
    if (!toU32(value, 10, 600, s)) return false;
    sessionMs = s * 1000;
    return true;
  }
  if (strcmp(key, "unlock_ms") == 0) {
    // Hard cap: the solenoid may never be on longer than kSolenoidHardCapMs.
    return toU32(value, 500, cfg::kSolenoidHardCapMs, unlockMs);
  }
  if (strcmp(key, "backlight_s") == 0) {
    uint32_t s;
    if (!toU32(value, 5, 3600, s)) return false;
    backlightMs = s * 1000;
    return true;
  }
  if (strcmp(key, "items_per_point") == 0) return setU(value, 1, 100, itemsPerPoint);
  return false;
}

size_t BinConfig::serialize(char* out, size_t cap) const {
  size_t n = 0;
  auto add = [&](const char* fmt, auto... args) {
    if (n >= cap) return;
    const int w = snprintf(out + n, cap - n, fmt, args...);
    if (w > 0) n += static_cast<size_t>(w);
    if (n >= cap) n = cap - 1;
  };
  add("min_conf=%.2f\n", static_cast<double>(minConf));
  add("metal_min_conf=%.2f\n", static_cast<double>(metalMinConf));
  for (int i = 0; i < 4; ++i) add("servo_angle_%d=%u\n", i + 1, static_cast<unsigned>(servoAngle[i]));
  add("servo_home=%u\n", static_cast<unsigned>(servoHome));
  add("flap_level=%u\n", static_cast<unsigned>(flapLevel));
  add("flap_tilt=%u\n", static_cast<unsigned>(flapTilt));
  for (int i = 0; i < 4; ++i) add("empty_depth_%d=%.1f\n", i + 1, static_cast<double>(emptyDepthCm[i]));
  add("full_pct=%u\n", static_cast<unsigned>(fullPct));
  add("clear_pct=%u\n", static_cast<unsigned>(clearPct));
  add("low_batt_v=%.2f\n", static_cast<double>(lowBattV));
  add("crit_batt_v=%.2f\n", static_cast<double>(critBattV));
  add("session_s=%lu\n", static_cast<unsigned long>(sessionMs / 1000));
  add("unlock_ms=%lu\n", static_cast<unsigned long>(unlockMs));
  add("backlight_s=%lu\n", static_cast<unsigned long>(backlightMs / 1000));
  add("items_per_point=%u\n", static_cast<unsigned>(itemsPerPoint));
  return n;
}

size_t BinConfig::deserialize(const char* text) {
  size_t applied = 0;
  char line[96];
  while (text && *text) {
    size_t len = 0;
    while (text[len] && text[len] != '\n') ++len;
    if (len < sizeof(line)) {
      memcpy(line, text, len);
      line[len] = '\0';
      char* eq = strchr(line, '=');
      if (eq) {
        *eq = '\0';
        if (apply(line, eq + 1)) ++applied;
      }
    }
    text += len;
    if (*text == '\n') ++text;
  }
  return applied;
}

}  // namespace sb
