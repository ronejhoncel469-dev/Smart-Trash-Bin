// cloud task (core 0): owns the SIMCom A7670E. Uploads the SD log oldest-first
// (batches of <= 20, server acked_seq rule), STAT every 5 min, ALERTs at once
// (+ one SMS per BIN_FULL / LOW_BATT until cleared), network time -> TIME,
// and forwards config / card-list changes to the main board as CFG / CARD.
#include <HardwareSerial.h>
#include <esp_task_wdt.h>

#include <vector>

#include "a7670.h"
#include "app.h"
#include "cloud_logic.h"
#include "config.h"
#include "pins.h"

namespace vn {

QueueHandle_t alertQueue = nullptr;
TaskHandle_t cloudTaskHandle = nullptr;

namespace {

using sb::sync::Kind;

constexpr uint8_t kMaxHttpFailures = 3;   // then re-initialise the modem
constexpr size_t kMaxPendingAlerts = 16;  // alerts kept while offline
constexpr int kGet = 0;
constexpr int kPost = 1;
constexpr int kHttpOk = 200;
constexpr TickType_t kFrameQueueWait = pdMS_TO_TICKS(2000);
constexpr uint32_t kWaitSliceMs = 1000;
constexpr uint32_t kMinValidUnix = 1704067200u;  // 2024-01-01

HardwareSerial& g_modemUart = Serial2;

class ArduinoAtStream : public sb::at::AtStream {
 public:
  size_t write(const uint8_t* d, size_t n) override { return g_modemUart.write(d, n); }
  int read() override { return g_modemUart.read(); }
  uint32_t millis() override { return ::millis(); }
  void idle() override {
    esp_task_wdt_reset();
    vTaskDelay(1);
  }
};

ArduinoAtStream g_stream;
sb::at::AtClient g_at(g_stream);
sb::at::A7670 g_modem(g_at);

SemaphoreHandle_t g_statMutex = nullptr;
sb::proto::StatMsg g_stat;
bool g_haveStat = false;

char* g_resp = nullptr;  // kHttpRespMax, in PSRAM
bool g_online = false;
uint8_t g_httpFailures = 0;
uint32_t g_configVersion = 0;  // 0 = never fetched this boot -> fetch once
uint32_t g_cardsVersion = 0;
bool g_configFetched = false;
bool g_cardsFetched = false;
sb::cloud::LocalConfig g_local;
sb::cloud::AlertGate g_gate;
std::vector<sb::proto::AlertMsg> g_pendingAlerts;

String url(const char* path, bool withId) {
  String u = settings.baseUrl + path;
  if (withId) u += "?device_id=" + settings.deviceId;
  return u;
}

// One HTTPS request. Returns the HTTP status (or a module error >= 700, 0 on transport failure).
int request(int method, const char* path, const std::string* body) {
  const String u = url(path, method == kGet);
  const String header = "X-Device-Key: " + settings.deviceKey;
  setLight(Light::SYNCING);
  const sb::at::HttpResult r =
      g_modem.http(method, u.c_str(), header.c_str(), "application/json", body ? body->c_str() : nullptr,
                   body ? body->size() : 0, g_resp, cfg::kHttpRespMax, cfg::kHttpTimeoutMs);
  setLight(Light::ONLINE);
  if (!r.ok) {
    if (++g_httpFailures >= kMaxHttpFailures) {
      log_w("%u HTTP failures in a row: restarting the modem link", g_httpFailures);
      g_online = false;
    }
    return 0;
  }
  g_httpFailures = 0;
  if (r.status != kHttpOk) log_w("%s -> HTTP %d: %.80s", path, r.status, g_resp);
  return r.status;
}

void sendTimeToMain(uint32_t ts) {
  char line[48];
  const uint32_t seq = nextTxSeq();
  queueFrame(sb::proto::MsgType::TIME, seq, line, sb::proto::encodeTime(line, sizeof(line), seq, ts));
}

void syncTime() {
  uint32_t ts = 0;
  if (g_modem.networkTime(ts) && ts >= kMinValidUnix) {
    setUnixTime(ts);
    sendTimeToMain(ts);
    log_i("network time %lu", static_cast<unsigned long>(ts));
  }
}

// ---- event / lock / tap upload ---------------------------------------------------------------
// Returns true when something was sent and acknowledged (caller loops).
bool syncKind(Kind kind) {
  sb::sync::Plan p;
  if (!sdPlan(kind, cfg::kBatchMax, p) || p.batch.records.empty()) return false;
  const char* id = settings.deviceId.c_str();
  uint32_t acked = 0;
  bool gotAck = false;

  if (kind == Kind::TAP) {  // the tap route takes one record at a time
    const std::string body = sb::sync::tapBody(id, p.batch.records.front());
    const int st = request(kPost, "/api/ingest/tap", &body);
    if (st == kHttpOk) {
      acked = p.batch.minSeq;  // {ok:true}: this record is stored
      gotAck = true;
    }
  } else {
    const std::string body =
        kind == Kind::EVT ? sb::sync::eventsBody(id, p.batch) : sb::sync::lockBody(id, p.batch);
    const int st = request(kPost, kind == Kind::EVT ? "/api/ingest/events" : "/api/ingest/lock", &body);
    gotAck = st == kHttpOk && sb::sync::parseAckedSeq(g_resp, acked);
  }
  if (!gotAck) return false;
  sdApplyAck(kind, acked, p.newScanFrom);
  return acked >= p.batch.minSeq;
}

bool syncAll() {
  bool progress = false;
  for (Kind k : {Kind::EVT, Kind::LOCK, Kind::TAP}) {
    while (g_online && syncKind(k)) {
      progress = true;
      esp_task_wdt_reset();
    }
  }
  return progress;
}

// ---- config + cards download ---------------------------------------------------------------------
void fetchConfig() {
  if (request(kGet, "/api/device/config", nullptr) != kHttpOk) return;
  sb::cloud::LocalConfig local;
  std::vector<sb::proto::CfgPair> forMain;
  if (!sb::cloud::parseConfig(g_resp, local, forMain)) {
    log_w("config reply not understood");
    return;
  }
  uint32_t ctr = reserveTxSeq(static_cast<uint32_t>(forMain.size()) + 1);
  const std::vector<std::string> frames = sb::cloud::buildCfgFrames(forMain, ctr);
  for (const auto& f : frames) {
    if (!queueLine(f, kFrameQueueWait)) {
      log_w("CFG frame not queued; will retry");
      return;
    }
  }
  collectMode = local.collectMode;
  fomoThreshold = local.fomoThreshold;
  if (!local.apn.empty() && settings.apn != local.apn.c_str()) {
    settingsSet("apn", local.apn.c_str());  // used at the next modem start
  }
  g_local = local;
  g_configVersion = local.version;
  g_configFetched = true;
  log_i("config v%lu: %u CFG frames to main, collect=%d", static_cast<unsigned long>(local.version),
        static_cast<unsigned>(frames.size()), local.collectMode);
}

void fetchCards() {
  if (request(kGet, "/api/device/cards", nullptr) != kHttpOk) return;
  uint32_t version = 0;
  std::vector<sb::proto::CardMsg> cards;
  if (!sb::cloud::parseCards(g_resp, version, cards)) {
    log_w("cards reply not understood");
    return;
  }
  const uint32_t count = static_cast<uint32_t>(cards.size());
  uint32_t seq = reserveTxSeq(count + 2);
  char line[sb::proto::kMaxLine + 1];
  size_t n = sb::proto::encodeCardBegin(line, sizeof(line), ++seq, version, count);
  bool ok = queueFrame(sb::proto::MsgType::CARDBEGIN, seq, line, n, kFrameQueueWait);
  for (size_t i = 0; ok && i < cards.size(); ++i) {
    n = sb::proto::encodeCard(line, sizeof(line), ++seq, cards[i]);
    ok = queueFrame(sb::proto::MsgType::CARD, seq, line, n, kFrameQueueWait);
    esp_task_wdt_reset();
  }
  if (ok) {
    n = sb::proto::encodeCardEnd(line, sizeof(line), ++seq, version, count);
    ok = queueFrame(sb::proto::MsgType::CARDEND, seq, line, n, kFrameQueueWait);
  }
  if (!ok) {
    log_w("card list not fully queued; will retry");
    return;
  }
  g_cardsVersion = version;
  g_cardsFetched = true;
  log_i("cards v%lu: %lu cards sent to main", static_cast<unsigned long>(version),
        static_cast<unsigned long>(count));
}

// ---- status -----------------------------------------------------------------------------------------
void doStatus() {
  sb::proto::StatMsg s;
  latestStat(s);  // zeros until the main board reported once
  const std::string body = sb::cloud::statusBody(settings.deviceId.c_str(), s, g_modem.signalDbm(), FW_VERSION,
                                                 modelVersion(), sdBacklog());
  if (request(kPost, "/api/ingest/status", &body) != kHttpOk) return;
  sb::cloud::StatusReply r;
  if (!sb::cloud::parseStatusReply(g_resp, r)) return;
  if (unixTime() == 0 && r.time >= kMinValidUnix) {  // modem clock not set yet: use the server's
    setUnixTime(r.time);
    sendTimeToMain(r.time);
  }
  if (!g_configFetched || r.configVersion != g_configVersion) fetchConfig();
  if (!g_cardsFetched || r.cardsVersion != g_cardsVersion) fetchCards();
}

// ---- alerts + SMS ------------------------------------------------------------------------------------
bool postAlert(const sb::proto::AlertMsg& a) {
  const std::string body = sb::cloud::alertBody(settings.deviceId.c_str(), a.type, a.detail);
  return request(kPost, "/api/ingest/alert", &body) == kHttpOk;
}

void handleAlert(const sb::proto::AlertMsg& a) {
  if (strcmp(a.type, "CLEAR") == 0) {
    g_gate.clear(a.detail);
  } else if (g_gate.shouldSms(a.type, a.detail)) {
    const std::string text = sb::cloud::smsText(settings.deviceId.c_str(), a.type, a.detail);
    for (const auto& number : g_local.smsNumbers) {
      if (!g_modem.sendSms(number.c_str(), text.c_str(), cfg::kSmsTimeoutMs)) {
        log_w("SMS to %s failed", number.c_str());
      }
    }
  }
  if (!postAlert(a)) {
    if (g_pendingAlerts.size() >= kMaxPendingAlerts) g_pendingAlerts.erase(g_pendingAlerts.begin());
    g_pendingAlerts.push_back(a);  // uploaded later (SMS already handled)
  }
}

bool bringUp() {
  setLight(Light::NO_NETWORK);
  if (settings.deviceKey.length() == 0) {
    log_w("no device key in NVS: cloud disabled until 'set key' (README)");
    return false;
  }
  if (!g_modem.begin(settings.apn.c_str())) {
    log_w("modem not answering / SIM not ready");
    return false;
  }
  if (!g_modem.waitNetwork(cfg::kNetRegTimeoutMs)) {
    log_w("no network registration");
    return false;
  }
  log_i("modem online, %d dBm", g_modem.signalDbm());
  setLight(Light::ONLINE);
  g_httpFailures = 0;
  return true;
}

}  // namespace

void setLatestStat(const sb::proto::StatMsg& s) {
  if (g_statMutex == nullptr) return;
  xSemaphoreTake(g_statMutex, portMAX_DELAY);
  g_stat = s;
  g_haveStat = true;
  xSemaphoreGive(g_statMutex);
}

bool latestStat(sb::proto::StatMsg& out) {
  if (g_statMutex == nullptr) return false;
  xSemaphoreTake(g_statMutex, portMAX_DELAY);
  out = g_stat;
  const bool have = g_haveStat;
  xSemaphoreGive(g_statMutex);
  return have;
}

void cloudTask(void*) {
  esp_task_wdt_add(nullptr);
  g_statMutex = xSemaphoreCreateMutex();
  g_resp = static_cast<char*>(heap_caps_malloc(cfg::kHttpRespMax, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (g_resp == nullptr) g_resp = static_cast<char*>(malloc(cfg::kHttpRespMax));
  g_modemUart.begin(cfg::kModemBaud, SERIAL_8N1, PIN_MODEM_RX, PIN_MODEM_TX);
  g_local.fomoThreshold = cfg::kFomoThreshold;

  uint32_t nextBringUp = 0, lastStatus = 0, lastSync = 0, lastTime = 0, backoffUntil = 0, lastRegCheck = 0;
  bool forceStatus = true;
  bool notified = false;

  for (;;) {
    esp_task_wdt_reset();
    const uint32_t now = millis();

    if (!g_online && static_cast<int32_t>(now - nextBringUp) >= 0) {
      g_online = bringUp();
      if (g_online) {
        syncTime();
        lastTime = millis();
        forceStatus = true;
      } else {
        nextBringUp = millis() + cfg::kRetryBackoffMs;
      }
    }

    sb::proto::AlertMsg a;
    while (xQueueReceive(alertQueue, &a, 0) == pdTRUE) {
      if (g_online) {
        handleAlert(a);
      } else {
        if (strcmp(a.type, "CLEAR") == 0) g_gate.clear(a.detail);
        if (g_pendingAlerts.size() >= kMaxPendingAlerts) g_pendingAlerts.erase(g_pendingAlerts.begin());
        g_pendingAlerts.push_back(a);  // SMS is sent when it is handled online
      }
    }

    if (g_online) {
      // Alerts queued while offline get their SMS now (gate dedupes repeats).
      if (!g_pendingAlerts.empty()) {
        std::vector<sb::proto::AlertMsg> queued;
        queued.swap(g_pendingAlerts);
        for (const auto& q : queued) handleAlert(q);
      }
      if (g_online && (forceStatus || millis() - lastStatus >= cfg::kStatusPeriodMs)) {
        forceStatus = false;
        lastStatus = millis();
        doStatus();
      }
      if (g_online && static_cast<int32_t>(millis() - backoffUntil) >= 0 &&
          (notified || millis() - lastSync >= cfg::kSyncPeriodMs)) {
        lastSync = millis();
        syncAll();
        if (sdBacklog() > 0) backoffUntil = millis() + cfg::kRetryBackoffMs;  // server or link trouble
      }
      if (g_online && millis() - lastTime >= cfg::kTimeSyncPeriodMs) {
        lastTime = millis();
        syncTime();
      }
      if (g_online && millis() - lastRegCheck >= cfg::kSyncPeriodMs) {
        lastRegCheck = millis();
        if (!g_modem.registered()) {
          log_w("network lost");
          g_online = false;
        }
      }
      if (!g_online) nextBringUp = millis() + cfg::kRetryBackoffMs;
    }
    notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kWaitSliceMs)) > 0;
  }
}

}  // namespace vn
