#include "cloud_logic.h"

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace sb {
namespace cloud {

namespace {
std::string dump(const JsonDocument& d) {
  std::string s;
  serializeJson(d, s);
  return s;
}
double round2(float v) { return round(static_cast<double>(v) * 100.0) / 100.0; }

void addPair(std::vector<proto::CfgPair>& out, const char* key, const char* value) {
  proto::CfgPair p;
  proto::copyStr(p.key, sizeof(p.key), key);
  proto::copyStr(p.value, sizeof(p.value), value);
  out.push_back(p);
}

void addNum(std::vector<proto::CfgPair>& out, const char* key, JsonVariantConst v, bool integer) {
  if (v.isNull() || !(v.is<float>() || v.is<int>())) return;
  char buf[24];
  if (integer) snprintf(buf, sizeof(buf), "%ld", static_cast<long>(lround(v.as<double>())));
  else snprintf(buf, sizeof(buf), "%.2f", v.as<double>());
  addPair(out, key, buf);
}
}  // namespace

bool parseStatusReply(const char* json, StatusReply& out) {
  JsonDocument d;
  if (deserializeJson(d, json) != DeserializationError::Ok) return false;
  if (!d["config_version"].is<uint32_t>() || !d["cards_version"].is<uint32_t>()) return false;
  out.configVersion = d["config_version"];
  out.cardsVersion = d["cards_version"];
  out.time = d["time"] | 0u;
  return true;
}

std::string statusBody(const char* deviceId, const proto::StatMsg& s, int rssiDbm, const char* fw,
                       const char* model, uint32_t backlog) {
  JsonDocument d;
  d["device_id"] = deviceId;
  JsonArray fill = d["fill"].to<JsonArray>();
  for (int i = 0; i < 4; ++i) fill.add(s.fill[i]);
  d["batt_v"] = round2(s.battV);
  d["load_ma"] = lround(s.loadMa);
  d["solar_ma"] = lround(s.solarMa);
  d["rssi"] = rssiDbm;
  d["fw"] = fw;
  d["model"] = model;
  d["backlog"] = backlog;
  return dump(d);
}

std::string alertBody(const char* deviceId, const char* type, const char* detail) {
  JsonDocument d;
  d["device_id"] = deviceId;
  d["type"] = type;
  d["detail"] = detail;
  return dump(d);
}

bool parseConfig(const char* json, LocalConfig& local, std::vector<proto::CfgPair>& forMain) {
  JsonDocument d;
  if (deserializeJson(d, json) != DeserializationError::Ok || !d.is<JsonObject>()) return false;
  forMain.clear();
  local.version = d["version"] | 0u;
  if (d["apn"].is<const char*>()) local.apn = d["apn"].as<const char*>();
  local.collectMode = d["collect_mode"] | false;
  local.fomoThreshold = d["fomo_threshold"] | 0.5f;
  local.smsNumbers.clear();
  for (JsonVariantConst n : d["admin_sms"].as<JsonArrayConst>()) {
    if (n.is<const char*>() && strlen(n.as<const char*>()) > 0) local.smsNumbers.push_back(n.as<const char*>());
  }

  addNum(forMain, "min_conf", d["min_conf"], false);
  addNum(forMain, "metal_min_conf", d["metal_min_conf"], false);
  JsonArrayConst angles = d["servo_angles"].as<JsonArrayConst>();
  for (size_t i = 0; i < 4 && i < angles.size(); ++i) {
    char key[16];
    snprintf(key, sizeof(key), "servo_angle_%u", static_cast<unsigned>(i + 1));
    addNum(forMain, key, angles[i], true);
  }
  addNum(forMain, "servo_home", d["servo_home"], true);
  addNum(forMain, "flap_level", d["flap_level"], true);
  addNum(forMain, "flap_tilt", d["flap_tilt"], true);
  JsonArrayConst depths = d["empty_depths"].as<JsonArrayConst>();
  for (size_t i = 0; i < 4 && i < depths.size(); ++i) {
    char key[16];
    snprintf(key, sizeof(key), "empty_depth_%u", static_cast<unsigned>(i + 1));
    addNum(forMain, key, depths[i], false);
  }
  addNum(forMain, "full_pct", d["full_pct"], true);
  addNum(forMain, "clear_pct", d["clear_pct"], true);
  addNum(forMain, "low_batt_v", d["low_batt_v"], false);
  addNum(forMain, "crit_batt_v", d["crit_batt_v"], false);
  addNum(forMain, "session_s", d["session_s"], true);
  addNum(forMain, "unlock_ms", d["unlock_ms"], true);
  addNum(forMain, "backlight_s", d["backlight_s"], true);
  addNum(forMain, "items_per_point", d["items_per_point"], true);
  return true;
}

std::vector<std::string> buildCfgFrames(const std::vector<proto::CfgPair>& pairs, uint32_t& seqCounter) {
  std::vector<std::string> frames;
  std::vector<proto::CfgPair> chunk;
  char line[proto::kMaxLine + 1];
  auto flush = [&]() {
    if (chunk.empty()) return;
    const uint32_t seq = ++seqCounter;
    if (proto::encodeCfg(line, sizeof(line), seq, chunk.data(), chunk.size()) > 0) frames.push_back(line);
    chunk.clear();
  };
  for (const auto& p : pairs) {
    chunk.push_back(p);
    if (chunk.size() > proto::kMaxFields ||
        proto::encodeCfg(line, sizeof(line), seqCounter + 1, chunk.data(), chunk.size()) == 0) {
      chunk.pop_back();
      flush();
      chunk.push_back(p);
    }
  }
  flush();
  return frames;
}

bool parseCards(const char* json, uint32_t& version, std::vector<proto::CardMsg>& cards) {
  JsonDocument d;
  if (deserializeJson(d, json) != DeserializationError::Ok) return false;
  if (!d["version"].is<uint32_t>() || !d["cards"].is<JsonArrayConst>()) return false;
  version = d["version"];
  cards.clear();
  for (JsonObjectConst c : d["cards"].as<JsonArrayConst>()) {
    proto::CardMsg m;
    proto::copyStr(m.uid, sizeof(m.uid), c["uid"] | "");
    proto::copyStr(m.userRef, sizeof(m.userRef), c["user_ref"] | "-");
    proto::copyStr(m.name, sizeof(m.name), c["name"] | "-");
    proto::copyStr(m.role, sizeof(m.role), c["role"] | "student");
    m.points = c["points"] | 0u;
    m.progress = static_cast<uint8_t>(c["progress"] | 0u);
    if (m.uid[0] == '\0') continue;
    cards.push_back(m);
  }
  return true;
}

// ---- AlertGate -------------------------------------------------------------------------------
std::string AlertGate::keyOf(const char* type, const char* detail) {
  std::string k = type ? type : "";
  if (strcmp(k.c_str(), "BIN_FULL") == 0 && detail) {
    // "plastic 87%" -> "BIN_FULL:plastic"
    std::string d = detail;
    const size_t sp = d.find(' ');
    k += ":" + d.substr(0, sp);
  }
  return k;
}

std::string AlertGate::keyOfClear(const char* detail) {
  std::string d = detail ? detail : "";
  const size_t sp = d.find(' ');
  if (sp == std::string::npos) return d;
  return d.substr(0, sp) + ":" + d.substr(sp + 1);
}

bool AlertGate::smsWorthy(const char* type) {
  return type && (strcmp(type, "BIN_FULL") == 0 || strcmp(type, "LOW_BATT") == 0);
}

bool AlertGate::shouldSms(const char* type, const char* detail) {
  if (!smsWorthy(type)) return false;
  const std::string k = keyOf(type, detail);
  for (const auto& a : active_) {
    if (a == k) return false;
  }
  active_.push_back(k);
  return true;
}

void AlertGate::clear(const char* clearDetail) {
  const std::string k = keyOfClear(clearDetail);
  for (size_t i = 0; i < active_.size(); ++i) {
    if (active_[i] == k) {
      active_.erase(active_.begin() + static_cast<long>(i));
      return;
    }
  }
}

std::string smsText(const char* deviceId, const char* type, const char* detail) {
  char buf[160];
  if (strcmp(type, "BIN_FULL") == 0) {
    snprintf(buf, sizeof(buf), "SmartBin %s: compartment FULL (%s). Please empty it.", deviceId, detail);
  } else if (strcmp(type, "LOW_BATT") == 0) {
    snprintf(buf, sizeof(buf), "SmartBin %s: LOW BATTERY (%s). Check the solar panel/battery.", deviceId, detail);
  } else {
    snprintf(buf, sizeof(buf), "SmartBin %s: %s %s", deviceId, type, detail);
  }
  return buf;
}

// ---- vision -----------------------------------------------------------------------------------
Summary summarize(const Box* boxes, size_t n, float threshold, uint32_t mergePx) {
  Summary s;
  proto::copyStr(s.label, sizeof(s.label), "none");
  s.conf = 0.f;
  s.objects = 0;
  // cluster centres (greedy): each new centre farther than mergePx from all
  // existing clusters starts a new object
  constexpr size_t kMaxClusters = 16;
  long cx[kMaxClusters], cy[kMaxClusters];
  size_t clusters = 0;
  for (size_t i = 0; i < n; ++i) {
    if (boxes[i].value <= threshold) continue;
    const long x = static_cast<long>(boxes[i].x + boxes[i].w / 2);
    const long y = static_cast<long>(boxes[i].y + boxes[i].h / 2);
    bool merged = false;
    for (size_t c = 0; c < clusters; ++c) {
      const long dx = x - cx[c], dy = y - cy[c];
      if (dx * dx + dy * dy <= static_cast<long>(mergePx) * static_cast<long>(mergePx)) {
        merged = true;
        break;
      }
    }
    if (!merged && clusters < kMaxClusters) {
      cx[clusters] = x;
      cy[clusters] = y;
      ++clusters;
    }
    if (boxes[i].value > s.conf) {
      s.conf = boxes[i].value;
      proto::copyStr(s.label, sizeof(s.label), boxes[i].label ? boxes[i].label : "none");
    }
  }
  s.objects = static_cast<uint16_t>(clusters);
  return s;
}

bool majorityLow(const int* levels, size_t n) {
  size_t low = 0;
  for (size_t i = 0; i < n; ++i) low += (levels[i] == 0) ? 1 : 0;
  return low * 2 > n;
}

}  // namespace cloud
}  // namespace sb
