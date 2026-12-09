// Cloud-side helpers for the vision node: API reply parsing, cloud config ->
// CFG frames for the main board, card list -> CARD frames, SMS alert gate,
// and the FOMO / inductive decision helpers. Pure C++ + ArduinoJson.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "sb_messages.h"

namespace sb {
namespace cloud {

// ---- /api/ingest/status reply ---------------------------------------------------------
struct StatusReply {
  uint32_t configVersion = 0;
  uint32_t cardsVersion = 0;
  uint32_t time = 0;  // server unix time (fallback when the modem clock is unset)
};
bool parseStatusReply(const char* json, StatusReply& out);

std::string statusBody(const char* deviceId, const proto::StatMsg& s, int rssiDbm, const char* fw,
                       const char* model, uint32_t backlog);
std::string alertBody(const char* deviceId, const char* type, const char* detail);

// ---- /api/device/config ---------------------------------------------------------------------
struct LocalConfig {  // settings the S3 itself uses
  std::string apn;
  std::vector<std::string> smsNumbers;
  bool collectMode = false;
  float fomoThreshold = 0.5f;
  uint32_t version = 0;
};

// Parses the config reply. Fills `local` and the key=value pairs for the main
// board (keys from docs/PROTOCOL.md "CFG keys").
bool parseConfig(const char* json, LocalConfig& local, std::vector<proto::CfgPair>& forMain);

// Packs CFG pairs into as few frames as fit the 200-byte line limit.
std::vector<std::string> buildCfgFrames(const std::vector<proto::CfgPair>& pairs,
                                        uint32_t& seqCounter);

// ---- /api/device/cards ------------------------------------------------------------------------
bool parseCards(const char* json, uint32_t& version, std::vector<proto::CardMsg>& cards);

// ---- SMS gate: one SMS per alert until it is cleared ----------------------------------------
class AlertGate {
 public:
  // Key for an alert: "BIN_FULL:plastic", "LOW_BATT", "FAULT:camera ...".
  static std::string keyOf(const char* type, const char* detail);
  // CLEAR detail "BIN_FULL plastic" -> key "BIN_FULL:plastic"; "LOW_BATT" -> "LOW_BATT"
  static std::string keyOfClear(const char* detail);
  static bool smsWorthy(const char* type);  // BIN_FULL, LOW_BATT

  // Returns true if an SMS should be sent now (first time since cleared).
  bool shouldSms(const char* type, const char* detail);
  void clear(const char* clearDetail);
  size_t active() const { return active_.size(); }

 private:
  std::vector<std::string> active_;
};

std::string smsText(const char* deviceId, const char* type, const char* detail);

// ---- vision helpers ---------------------------------------------------------------------------
struct Box {
  const char* label;
  float value;
  uint32_t x, y, w, h;  // FOMO box in model-input pixels
};
struct Summary {
  char label[proto::kClassLen];  // best class, "none" if nothing above threshold
  float conf;
  uint16_t objects;              // boxes above threshold
};
// Boxes above `threshold` whose centres are closer than `mergePx` are counted
// as ONE object (FOMO can split a large item into neighbouring cells).
Summary summarize(const Box* boxes, size_t n, float threshold, uint32_t mergePx = 0);

// LOW = metal through the PC817; majority over the samples.
bool majorityLow(const int* levels, size_t n);

}  // namespace cloud
}  // namespace sb
