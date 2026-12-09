// link task (core 1): UART1 to the main ESP32. Parses frames, ACKs, answers
// PING, writes EVT / LOCK / TAP to the SD log BEFORE acknowledging them, and
// sends everything the other tasks queue (HELLO, ITEM, DET, CFG, CARD*, TIME)
// with ACK tracking + one resend. See docs/PROTOCOL.md.
#include <HardwareSerial.h>
#include <esp_task_wdt.h>

#include "app.h"
#include "cloud_logic.h"
#include "config.h"
#include "pins.h"
#include "sb_link.h"

namespace vn {

QueueHandle_t txQueue = nullptr;
QueueHandle_t capQueue = nullptr;

namespace {

using sb::proto::MsgType;
constexpr size_t kTypeCount = static_cast<size_t>(MsgType::UNKNOWN) + 1;
constexpr size_t kTrackSlots = 8;
constexpr uint32_t kLoopDelayMs = 5;

HardwareSerial& g_uart = Serial1;
sb::proto::FrameReader g_reader;
sb::proto::AckTracker<kTrackSlots> g_tracker(cfg::kAckTimeoutMs, 1);
std::atomic<uint32_t> g_txSeq{0};
uint32_t g_lastRx[kTypeCount];
bool g_haveRx[kTypeCount];
TxFrame g_waiting;  // a frame that found the tracker full
bool g_haveWaiting = false;

void sendRaw(const char* line, size_t len) { g_uart.write(reinterpret_cast<const uint8_t*>(line), len); }
void resendCb(const char* line, size_t len, void*) { sendRaw(line, len); }
void failCb(const sb::proto::AckTracker<kTrackSlots>::Entry& e, void*) {
  log_w("main did not ACK %s #%lu", sb::proto::typeName(e.type), static_cast<unsigned long>(e.seq));
}

void sendAck(const sb::proto::Frame& f) {
  char line[48];
  sb::proto::AckMsg a;
  a.ackedSeq = f.seq;
  a.ackedType = f.type;
  sendRaw(line, sb::proto::encodeAck(line, sizeof(line), a));
}

void sendErr(const char* code) {
  char line[64];
  const uint32_t seq = nextTxSeq();
  const size_t n = sb::proto::encodeErr(line, sizeof(line), seq, code);
  sendRaw(line, n);
  g_tracker.add(MsgType::ERR, seq, line, n, millis());
}

// Persists a main-board record; ACK only once it is on the card.
void storeRecord(const sb::proto::Frame& f) {
  std::string line;
  sb::sync::Kind kind;
  if (f.type == MsgType::EVT) {
    sb::proto::EvtMsg m;
    if (!sb::proto::decodeEvt(f, m)) return;
    kind = sb::sync::Kind::EVT;
    line = sb::sync::evtLine(f.seq, m);
  } else if (f.type == MsgType::LOCK) {
    sb::proto::LockMsg m;
    if (!sb::proto::decodeLock(f, m)) return;
    kind = sb::sync::Kind::LOCK;
    line = sb::sync::lockLine(f.seq, m);
  } else {
    sb::proto::TapMsg m;
    if (!sb::proto::decodeTap(f, m)) return;
    kind = sb::sync::Kind::TAP;
    line = sb::sync::tapLine(f.seq, m);
  }
  if (sdAppend(kind, f.seq, line)) {
    sendAck(f);
    if (cloudTaskHandle != nullptr) xTaskNotifyGive(cloudTaskHandle);  // upload soon
  } else {
    // Not ACKed: the main board keeps it in its LittleFS outbox and retries.
    static uint32_t lastErr = 0;
    if (millis() - lastErr > cfg::kRetryBackoffMs) {
      lastErr = millis();
      sendErr("SD_WRITE");
      sb::proto::AlertMsg a;
      sb::proto::copyStr(a.type, sizeof(a.type), "FAULT");
      sb::proto::copyStr(a.detail, sizeof(a.detail), "microSD write failed");
      xQueueSend(alertQueue, &a, 0);
    }
  }
}

void onFrame(const sb::proto::Frame& f, void*) {
  const size_t ti = static_cast<size_t>(f.type);
  const bool persistent = f.type == MsgType::EVT || f.type == MsgType::LOCK || f.type == MsgType::TAP;
  if (persistent) {
    storeRecord(f);  // ACKs itself; the SD index filters duplicates across reboots
    return;
  }
  if (sb::proto::needsAck(f.type)) {
    sendAck(f);
    if (g_haveRx[ti] && g_lastRx[ti] == f.seq) return;  // our ACK was lost: already handled
    g_haveRx[ti] = true;
    g_lastRx[ti] = f.seq;
  }
  switch (f.type) {
    case MsgType::PING: {
      char line[32];
      sendRaw(line, sb::proto::encodePong(line, sizeof(line), f.seq));
      return;
    }
    case MsgType::ACK: {
      sb::proto::AckMsg a;
      if (sb::proto::decodeAck(f, a)) g_tracker.onAck(a.ackedSeq, a.ackedType);
      return;
    }
    case MsgType::CAP: {
      const uint32_t seq = f.seq;
      if (xQueueSend(capQueue, &seq, 0) != pdTRUE) log_w("CAP while busy, ignored");
      return;
    }
    case MsgType::STAT: {
      sb::proto::StatMsg s;
      if (sb::proto::decodeStat(f, s)) setLatestStat(s);
      return;
    }
    case MsgType::ALERT: {
      sb::proto::AlertMsg a;
      if (sb::proto::decodeAlert(f, a) && xQueueSend(alertQueue, &a, 0) != pdTRUE) {
        log_w("alert queue full, %s dropped", a.type);
      }
      return;
    }
    case MsgType::ERR: {
      char code[32];
      if (sb::proto::decodeErr(f, code, sizeof(code))) log_w("main error: %s", code);
      return;
    }
    default:
      return;
  }
}

bool trySend(const TxFrame& t) {
  if (sb::proto::needsAck(t.type)) {
    if (g_tracker.full()) return false;
    g_tracker.add(t.type, t.seq, t.line, t.len, millis());
  }
  sendRaw(t.line, t.len);
  return true;
}

void sendHello() {
  sb::proto::HelloMsg h;
  sb::proto::copyStr(h.fw, sizeof(h.fw), FW_VERSION);
  sb::proto::copyStr(h.model, sizeof(h.model), modelVersion());
  TxFrame t{};
  t.type = MsgType::HELLO;
  t.seq = nextTxSeq();
  t.len = static_cast<uint16_t>(sb::proto::encodeHello(t.line, sizeof(t.line), t.seq, h));
  trySend(t);
}

}  // namespace

uint32_t nextTxSeq() { return ++g_txSeq; }

uint32_t reserveTxSeq(uint32_t n) { return g_txSeq.fetch_add(n); }

bool queueLine(const std::string& line, TickType_t wait) {
  sb::proto::Frame f;
  if (sb::proto::parseLine(line.c_str(), line.size(), f) != sb::proto::ParseError::OK) return false;
  return queueFrame(f.type, f.seq, line.c_str(), line.size(), wait);
}

bool queueFrame(sb::proto::MsgType type, uint32_t seq, const char* line, size_t len, TickType_t wait) {
  if (len == 0 || len > sb::proto::kMaxLine) return false;
  TxFrame t{};
  t.type = type;
  t.seq = seq;
  t.len = static_cast<uint16_t>(len);
  memcpy(t.line, line, len);
  return xQueueSend(txQueue, &t, wait) == pdTRUE;
}

void linkTask(void*) {
  esp_task_wdt_add(nullptr);
  g_uart.begin(cfg::kLinkBaud, SERIAL_8N1, PIN_LINK_RX, PIN_LINK_TX);
  g_reader.setCallback(onFrame, nullptr);
  sendHello();

  uint8_t buf[64];
  for (;;) {
    int avail;
    while ((avail = g_uart.available()) > 0) {
      const size_t want = avail > static_cast<int>(sizeof(buf)) ? sizeof(buf) : static_cast<size_t>(avail);
      const size_t n = g_uart.readBytes(buf, want);
      g_reader.feed(reinterpret_cast<const char*>(buf), n);
    }

    // Keep order: a frame that found the tracker full goes first.
    if (g_haveWaiting && trySend(g_waiting)) g_haveWaiting = false;
    while (!g_haveWaiting && xQueueReceive(txQueue, &g_waiting, 0) == pdTRUE) {
      if (!trySend(g_waiting)) g_haveWaiting = true;
    }

    g_tracker.poll(millis(), resendCb, failCb, nullptr);
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(kLoopDelayMs));
  }
}

}  // namespace vn
