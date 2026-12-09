// Main controller compile-time DEFAULTS. Every value here can be overridden
// from the cloud (devices.config -> CFG messages -> NVS), see docs/PROTOCOL.md.
// RULE: no magic numbers in logic; tunables live here.
#pragma once

#include <stdint.h>

#define FW_VERSION "main-1.0.0"

namespace cfg {

// ---- fusion ------------------------------------------------------------------
constexpr float kMinConf = 0.70f;        // plastic/paper acceptance
constexpr float kMetalMinConf = 0.60f;   // FOMO metal agreement

// ---- sorting mechanism ---------------------------------------------------------
constexpr uint16_t kServoAngle[4] = {0, 60, 120, 180};  // main servo per compartment
constexpr uint16_t kServoHomeDeg = 0;     // main servo idle position
constexpr uint16_t kFlapLevelDeg = 90;    // flap servo level (tray flat)
constexpr uint16_t kFlapTiltDeg = 70;     // tilt amount from level
constexpr uint16_t kServoMinUs = 500;     // MG996R pulse range
constexpr uint16_t kServoMaxUs = 2500;
constexpr uint16_t kServoSettleMs = 600;  // wait after each move
constexpr uint16_t kFlapHoldMs = 800;     // how long the flap stays tilted

// ---- fill level ---------------------------------------------------------------
constexpr float kEmptyDepthCm[4] = {40.f, 40.f, 40.f, 40.f};  // sensor -> empty floor
constexpr uint8_t kFullPct = 85;
constexpr uint8_t kClearPct = 20;
constexpr uint8_t kUsSamples = 5;            // median of 5
constexpr uint16_t kUsGapMs = 60;            // between pings (avoid cross-talk)
constexpr uint32_t kUsTimeoutUs = 30000;     // ~5 m max range
constexpr uint32_t kFillPeriodMs = 30000;    // every 30 s

// ---- power (INA226, 0.01 ohm shunt) -----------------------------------------------
constexpr float kShuntOhms = 0.01f;
constexpr float kInaMaxCurrentA = 8.0f;      // sets the current LSB
constexpr uint32_t kPowerPeriodMs = 60000;   // every 60 s
constexpr float kLowBattV = 12.3f;           // LOW_POWER + LOW_BATT alert
constexpr float kCritBattV = 11.6f;          // stop accepting items below this
constexpr float kBattHysteresisV = 0.2f;     // clear LOW_POWER above low + hyst

// ---- sessions / UI ------------------------------------------------------------
constexpr uint32_t kSessionMs = 60000;       // student session
constexpr uint32_t kResultShowMs = 3000;     // result screen
constexpr uint32_t kBacklightMs = 30000;     // LCD backlight timeout when idle
constexpr uint32_t kUnlockMs = 5000;         // solenoid on-time (hard-capped in driver)
constexpr uint32_t kSolenoidHardCapMs = 5000;
constexpr uint32_t kCardRepeatMs = 2000;     // ignore the same card within this window
constexpr uint32_t kMessageShowMs = 2500;    // transient messages (denied, refused)
constexpr uint32_t kSortTimeoutMs = 15000;   // mechanism must finish within this
constexpr uint8_t kItemsPerPoint = 5;

// ---- link (UART1 to S3) ---------------------------------------------------------
constexpr uint32_t kLinkBaud = 115200;
constexpr uint32_t kAckTimeoutMs = 500;
constexpr uint32_t kPingPeriodMs = 5000;
constexpr uint8_t kMissedPongLimit = 3;
constexpr uint32_t kDetTimeoutMs = 3000;     // DET must arrive within 3 s of CAP
constexpr uint32_t kStatPeriodMs = 300000;   // STAT every 5 min (S3 uploads it)
constexpr uint32_t kQueueRetryMs = 10000;    // retry queued EVT/LOCK/TAP after a FAULT
constexpr uint16_t kQueueMax = 200;          // LittleFS outbox capacity (records)

// ---- watchdog -------------------------------------------------------------------
constexpr uint32_t kWdtTimeoutS = 10;

}  // namespace cfg
