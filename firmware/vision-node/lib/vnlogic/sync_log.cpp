#include "sync_log.h"

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace sb {
namespace sync {

const char* kindName(Kind k) {
  switch (k) {
    case Kind::EVT: return "evt";
    case Kind::LOCK: return "lock";
    case Kind::TAP: return "tap";
  }
  return "evt";
}

bool kindFromName(const char* s, Kind& out) {
  if (s == nullptr) return false;
  if (strcmp(s, "evt") == 0) out = Kind::EVT;
  else if (strcmp(s, "lock") == 0) out = Kind::LOCK;
  else if (strcmp(s, "tap") == 0) out = Kind::TAP;
  else return false;
  return true;
}

// ---- SyncIndex ------------------------------------------------------------------------
std::string SyncIndex::format() const {
  char buf[200];
  snprintf(buf, sizeof(buf), "evt=%lu\nlock=%lu\ntap=%lu\napp_evt=%lu\napp_lock=%lu\napp_tap=%lu\noff=%lu\n",
           static_cast<unsigned long>(acked[0]), static_cast<unsigned long>(acked[1]),
           static_cast<unsigned long>(acked[2]), static_cast<unsigned long>(appended[0]),
           static_cast<unsigned long>(appended[1]), static_cast<unsigned long>(appended[2]),
           static_cast<unsigned long>(scanFrom));
  return buf;
}

bool SyncIndex::parse(const char* text) {
  if (text == nullptr) return false;
  SyncIndex fresh;
  int seen = 0;
  const char* p = text;
  while (*p) {
    const char* eol = strchr(p, '\n');
    const size_t len = eol ? static_cast<size_t>(eol - p) : strlen(p);
    char line[48];
    if (len < sizeof(line)) {
      memcpy(line, p, len);
      line[len] = '\0';
      char* eq = strchr(line, '=');
      if (eq) {
        *eq = '\0';
        const uint32_t v = static_cast<uint32_t>(strtoul(eq + 1, nullptr, 10));
        Kind k;
        if (kindFromName(line, k)) {
          fresh.acked[static_cast<size_t>(k)] = v;
          ++seen;
        } else if (strncmp(line, "app_", 4) == 0 && kindFromName(line + 4, k)) {
          fresh.appended[static_cast<size_t>(k)] = v;
        } else if (strcmp(line, "off") == 0) {
          fresh.scanFrom = v;
        }
      }
    }
    if (!eol) break;
    p = eol + 1;
  }
  if (seen == 0) return false;
  *this = fresh;
  return true;
}

void SyncIndex::applyAck(Kind k, uint32_t ackedSeq) {
  uint32_t& a = acked[static_cast<size_t>(k)];
  if (ackedSeq > a) a = ackedSeq;
}

// ---- record lines ---------------------------------------------------------------------------
namespace {
double round2(float v) { return round(static_cast<double>(v) * 100.0) / 100.0; }

std::string dump(const JsonDocument& d) {
  std::string s;
  serializeJson(d, s);
  return s;
}
}  // namespace

std::string evtLine(uint32_t seq, const proto::EvtMsg& m) {
  JsonDocument d;
  d["k"] = "evt";
  d["seq"] = seq;
  d["ts"] = m.ts;
  d["uid"] = m.uid[0] ? m.uid : "-";
  d["fomo_class"] = m.fomoClass[0] ? m.fomoClass : "none";
  d["conf"] = round2(m.conf);
  d["objects"] = m.objects;
  d["inductive"] = m.inductive;
  d["final_class"] = m.finalClass;
  d["compartment"] = m.compartment;
  return dump(d);
}

std::string lockLine(uint32_t seq, const proto::LockMsg& m) {
  JsonDocument d;
  d["k"] = "lock";
  d["seq"] = seq;
  d["ts"] = m.ts;
  d["uid"] = m.uid[0] ? m.uid : "-";
  d["action"] = m.action;
  return dump(d);
}

std::string tapLine(uint32_t seq, const proto::TapMsg& m) {
  JsonDocument d;
  d["k"] = "tap";
  d["seq"] = seq;
  d["ts"] = m.ts;
  d["uid"] = m.uid;
  return dump(d);
}

// ---- StringSource -------------------------------------------------------------------------------
bool StringSource::seek(uint32_t offset) {
  if (offset > s_.size()) return false;
  pos_ = offset;
  return true;
}

bool StringSource::next(std::string& line, uint32_t& offset) {
  if (pos_ >= s_.size()) return false;
  const size_t eol = s_.find('\n', pos_);
  offset = static_cast<uint32_t>(pos_);
  if (eol == std::string::npos) {
    line = s_.substr(pos_);
    pos_ = s_.size();
  } else {
    line = s_.substr(pos_, eol - pos_);
    pos_ = eol + 1;
  }
  return true;
}

// ---- planning -----------------------------------------------------------------------------------
Plan plan(LineSource& src, const SyncIndex& idx, Kind kind, size_t maxRecords) {
  Plan p;
  p.batch.kind = kind;
  p.newScanFrom = src.size();
  bool foundUnacked = false;
  uint32_t start = idx.scanFrom;
  if (!src.seek(start)) src.seek(0);

  std::string line;
  uint32_t off = 0;
  while (src.next(line, off)) {
    JsonDocument d;
    if (deserializeJson(d, line) != DeserializationError::Ok) continue;  // torn / corrupt line
    Kind k;
    if (!kindFromName(d["k"] | "", k)) continue;
    const uint32_t seq = d["seq"] | 0u;
    if (seq <= idx.acked[static_cast<size_t>(k)]) continue;
    if (!foundUnacked) {
      foundUnacked = true;
      p.newScanFrom = off;
    }
    p.pending[static_cast<size_t>(k)]++;
    if (k != kind || p.batch.records.size() >= maxRecords) continue;
    // A seq can appear twice only after a crash between append and index save;
    // the server dedupes, but keep the batch clean.
    if (!p.batch.records.empty() && seq <= p.batch.maxSeq) continue;
    d.remove("k");
    std::string rec;
    serializeJson(d, rec);
    if (p.batch.records.empty()) p.batch.minSeq = seq;
    p.batch.maxSeq = seq;
    p.batch.records.push_back(rec);
  }
  return p;
}

namespace {
std::string join(const std::vector<std::string>& recs) {
  std::string s = "[";
  for (size_t i = 0; i < recs.size(); ++i) {
    if (i) s += ",";
    s += recs[i];
  }
  s += "]";
  return s;
}

std::string quoted(const char* v) {
  JsonDocument d;
  d.set(v);
  return dump(d);
}
}  // namespace

std::string eventsBody(const char* deviceId, const Batch& b) {
  return std::string("{\"device_id\":") + quoted(deviceId) + ",\"events\":" + join(b.records) + "}";
}

std::string lockBody(const char* deviceId, const Batch& b) {
  return std::string("{\"device_id\":") + quoted(deviceId) + ",\"events\":" + join(b.records) + "}";
}

std::string tapBody(const char* deviceId, const std::string& record) {
  JsonDocument d;
  if (deserializeJson(d, record) != DeserializationError::Ok) return "{}";
  d["device_id"] = deviceId;
  return dump(d);
}

bool parseAckedSeq(const char* json, uint32_t& acked) {
  JsonDocument d;
  if (deserializeJson(d, json) != DeserializationError::Ok) return false;
  if (!d["acked_seq"].is<uint32_t>()) return false;
  acked = d["acked_seq"].as<uint32_t>();
  return true;
}

}  // namespace sync
}  // namespace sb
