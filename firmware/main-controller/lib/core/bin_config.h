// Runtime configuration of the main controller. Defaults come from config.h;
// the cloud overrides them through CFG key=value messages (persisted in NVS).
// Pure C++ (host-tested).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"

namespace sb {

struct BinConfig {
  float minConf = cfg::kMinConf;
  float metalMinConf = cfg::kMetalMinConf;
  uint16_t servoAngle[4] = {cfg::kServoAngle[0], cfg::kServoAngle[1], cfg::kServoAngle[2],
                            cfg::kServoAngle[3]};
  uint16_t servoHome = cfg::kServoHomeDeg;
  uint16_t flapLevel = cfg::kFlapLevelDeg;
  uint16_t flapTilt = cfg::kFlapTiltDeg;
  float emptyDepthCm[4] = {cfg::kEmptyDepthCm[0], cfg::kEmptyDepthCm[1], cfg::kEmptyDepthCm[2],
                           cfg::kEmptyDepthCm[3]};
  uint8_t fullPct = cfg::kFullPct;
  uint8_t clearPct = cfg::kClearPct;
  float lowBattV = cfg::kLowBattV;
  float critBattV = cfg::kCritBattV;
  uint32_t sessionMs = cfg::kSessionMs;
  uint32_t unlockMs = cfg::kUnlockMs;
  uint32_t backlightMs = cfg::kBacklightMs;
  uint8_t itemsPerPoint = cfg::kItemsPerPoint;

  // Applies one key=value pair (keys listed in docs/PROTOCOL.md "CFG keys").
  // Values are range-checked; returns false for unknown keys / bad values.
  bool apply(const char* key, const char* value);

  // Serialises all keys as "key=value\n" lines (for NVS / debugging).
  size_t serialize(char* out, size_t cap) const;
  // Parses the output of serialize(); unknown lines are ignored.
  size_t deserialize(const char* text);
};

}  // namespace sb
