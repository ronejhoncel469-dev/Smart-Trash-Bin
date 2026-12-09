// Vision node compile-time DEFAULTS. Base URL, device id/key and APN are
// stored in NVS (Preferences) and fall back to these; cloud config overrides
// thresholds at runtime. RULE: no magic numbers in logic.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define FW_VERSION "vision-1.0.0"

namespace cfg {

// ---- cloud (NVS overrides; never put a real key here) -------------------------------
constexpr const char* kDefaultBaseUrl = "https://smart-bin.vercel.app";  // set real URL in NVS
constexpr const char* kDefaultDeviceId = "BIN-001";
constexpr const char* kDefaultDeviceKey = "";      // provisioned over USB serial (see README)
constexpr const char* kDefaultApn = "internet";    // Smart/TNT (docs/DECISIONS.md)

// ---- camera / model ----------------------------------------------------------------
constexpr uint32_t kRawWidth = 320;          // QVGA JPEG capture, then crop+resize to the model input
constexpr uint32_t kRawHeight = 240;
constexpr int kJpegQuality = 12;
constexpr uint32_t kXclkHz = 20000000;
constexpr float kFomoThreshold = 0.5f;       // keep centroids with value > 0.5
constexpr uint32_t kFomoMergePx = 16;        // centres closer than this = one object (FOMO cell = 8 px)
constexpr uint32_t kLedWarmupMs = 300;       // chamber LED on before capture
constexpr uint8_t kInductiveSamples = 5;     // majority vote
constexpr uint32_t kInductiveGapMs = 5;
constexpr uint32_t kIrDebounceMs = 100;
constexpr uint32_t kItemCooldownMs = 1500;   // ignore IR re-triggers right after an item

// ---- UART link to main --------------------------------------------------------------
constexpr uint32_t kLinkBaud = 115200;
constexpr uint32_t kAckTimeoutMs = 500;

// ---- modem / cloud ---------------------------------------------------------------------
constexpr uint32_t kModemBaud = 115200;
constexpr uint32_t kNetRegTimeoutMs = 90000;
constexpr uint32_t kHttpTimeoutMs = 60000;   // +HTTPACTION URC wait
constexpr uint32_t kSmsTimeoutMs = 60000;
constexpr uint32_t kStatusPeriodMs = 300000; // STAT upload every 5 min
constexpr uint32_t kSyncPeriodMs = 15000;    // check for unsent events
constexpr uint32_t kRetryBackoffMs = 30000;  // after a failed upload
constexpr uint32_t kTimeSyncPeriodMs = 3600000;
constexpr uint8_t kBatchMax = 20;            // events per upload
constexpr size_t kHttpRespMax = 8192;        // cards list can be large

// ---- SD ---------------------------------------------------------------------------------
constexpr const char* kEventsPath = "/events.jsonl";
constexpr const char* kSyncIdxPath = "/sync.idx";
constexpr const char* kCollectDir = "/collect";
constexpr size_t kLogLineMax = 400;          // longer lines in the log are skipped as corrupt

// ---- tasks -----------------------------------------------------------------------------
constexpr uint32_t kWatchdogMs = 30000;      // long AT waits call idle() which feeds the WDT

}  // namespace cfg
