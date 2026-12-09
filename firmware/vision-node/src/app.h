// Vision node application glue: shared state, queues and the functions each
// task exposes. Three FreeRTOS tasks (see docs/DECISIONS.md, "S3 task split"):
//   vision (core 1)  camera + classifier + IR + inductive + chamber LED
//   link   (core 1)  UART1 to the main board, ACK/resend, SD append before ACK
//   cloud  (core 0)  A7670E: sync, status, alerts, SMS, time, config/cards
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <string>

#include "sb_messages.h"
#include "sync_log.h"

namespace vn {

// ---- settings in NVS (Preferences "sbvision"), defaults from config.h -----------------
struct Settings {
  String baseUrl;
  String deviceId;
  String deviceKey;  // never printed in full
  String apn;
};
extern Settings settings;
void settingsLoad();
bool settingsSet(const char* key, const char* value);  // url | id | key | apn
void serialConsolePoll();                                // USB provisioning console

// ---- runtime values pushed from the cloud config ---------------------------------------
extern std::atomic<bool> collectMode;
extern std::atomic<float> fomoThreshold;

// ---- time ----------------------------------------------------------------------------------
void setUnixTime(uint32_t ts);
uint32_t unixTime();  // 0 while unknown

// ---- status light (onboard RGB on PIN_STATUS_RGB) -------------------------------------------
enum class Light : uint8_t { BOOT, NO_NETWORK, ONLINE, SYNCING, ERROR };
void setLight(Light l);

// ---- link task: frames to the main board -----------------------------------------------------
struct TxFrame {
  sb::proto::MsgType type;
  uint32_t seq;
  uint16_t len;
  char line[sb::proto::kMaxLine + 1];
};
extern QueueHandle_t txQueue;   // TxFrame, sent (and ACK-tracked) by the link task
extern QueueHandle_t capQueue;  // uint32_t CAP seq, link -> vision
uint32_t nextTxSeq();
// Reserves n consecutive seqs; returns the value BEFORE the first one
// (frames use base+1 .. base+n), for multi-frame batches (CFG, CARD list).
uint32_t reserveTxSeq(uint32_t n);
// Queues an already-encoded frame line (type and seq are parsed from it).
bool queueLine(const std::string& line, TickType_t wait);
bool queueFrame(sb::proto::MsgType type, uint32_t seq, const char* line, size_t len,
                TickType_t wait = pdMS_TO_TICKS(100));
void linkTask(void*);

// ---- vision task -------------------------------------------------------------------------------
bool cameraBegin();
void visionTask(void*);
extern std::atomic<bool> cameraOk;
const char* modelVersion();  // "ei-<project>-v<deploy>" or "stub"

// ---- SD log (shared by link and cloud, guarded by a mutex) -------------------------------------
bool sdBegin();
bool sdReady();
// Appends one record line (JSON) if `seq` is new for `kind`. Returns true when
// the record is safely on the card (or was already there): only then ACK it.
bool sdAppend(sb::sync::Kind kind, uint32_t seq, const std::string& line);
// Plans the next upload batch for `kind` (under the SD mutex).
bool sdPlan(sb::sync::Kind kind, size_t maxRecords, sb::sync::Plan& out);
void sdApplyAck(sb::sync::Kind kind, uint32_t acked, uint32_t newScanFrom);
uint32_t sdBacklog();  // unacked records, all kinds (from the last plan)
bool sdSaveJpeg(const uint8_t* data, size_t len, uint32_t ts);

// ---- cloud task ---------------------------------------------------------------------------------
extern QueueHandle_t alertQueue;  // sb::proto::AlertMsg, link -> cloud
extern TaskHandle_t cloudTaskHandle;
void setLatestStat(const sb::proto::StatMsg& s);
bool latestStat(sb::proto::StatMsg& out);
void cloudTask(void*);

}  // namespace vn
