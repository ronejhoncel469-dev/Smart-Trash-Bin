// link task (core 0): owns UART1 to the ESP32-S3-CAM and runs the protocol:
// framing, ACK + one resend, persistent outbox for EVT/LOCK/TAP, heartbeat,
// and the CFG / CARD / TIME downlink. See docs/PROTOCOL.md.
#include <HardwareSerial.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>

#include "app.h"
#include "config.h"
#include "outbox.h"
#include "pins.h"
#include "sb_link.h"
#include "sb_messages.h"

namespace app {

namespace {

using sb::proto::MsgType;

constexpr const char* kOutboxPath = "/outbox.txt";
constexpr const char* kOutboxTmp = "/outbox.tmp";
constexpr size_t kTypeCount = static_cast<size_t>(MsgType::UNKNOWN) + 1;

HardwareSerial& g_uart = Serial1;
sb::proto::FrameReader g_reader;
sb::proto::AckTracker<6> g_tracker(cfg::kAckTimeoutMs, 1);
sb::proto::PongMonitor g_pong(cfg::kMissedPongLimit);
sb::Outbox g_outbox;

uint32_t g_txSeq = 0;              // RAM counter for non-persistent frames
uint32_t g_lastRx[kTypeCount];     // last seq received per type (duplicate filter)
bool g_haveRx[kTypeCount];
bool g_linkHealthy = true;
bool g_cameraFaulty = false;
bool g_outboxDirty = false;

void sendRaw(const char* line, size_t len) { g_uart.write(reinterpret_cast<const uint8_t*>(line), len); }

void resendCb(const char* line, size_t len, void*) { sendRaw(line, len); }

void failCb(const sb::proto::AckTracker<6>::Entry& e, void*) {
  log_w("no ACK for %s #%lu", sb::proto::typeName(e.type), static_cast<unsigned long>(e.seq));
  // EVT/LOCK/TAP stay in the outbox and are retried later. Report the link
  // FAULT once per outage, not per frame (an ALERT is not persisted).
  if (g_linkHealthy) {
    g_linkHealthy = false;
    CtlEvent ev{};
    ev.type = CtlType::LINK_FAULT;
    sb::proto::copyStr(ev.text, sizeof(ev.text), "uart no ack");
    postCtl(ev);
  }
}

bool inFlight(MsgType t, uint32_t seq, void*) { return g_tracker.pending(seq, t); }

void saveOutbox() {
  File f = LittleFS.open(kOutboxTmp, "w");
  if (!f) return;
  for (size_t i = 0; i < g_outbox.size(); ++i) {
    const sb::Outbox::Item& it = g_outbox.at(i);
    f.printf("%s %lu %s\n", sb::proto::typeName(it.type), static_cast<unsigned long>(it.seq), it.line);
  }
  f.close();
  LittleFS.remove(kOutboxPath);
  LittleFS.rename(kOutboxTmp, kOutboxPath);
  g_outboxDirty = false;
}

void loadOutbox() {
  File f = LittleFS.open(kOutboxPath, "r");
  if (!f) return;
  const size_t size = f.size();
  char* buf = static_cast<char*>(malloc(size + 1));
  if (buf != nullptr) {
    const size_t n = f.readBytes(buf, size);
    buf[n] = '\0';
    [[maybe_unused]] const size_t loaded = g_outbox.deserialize(buf);
    log_i("outbox: %u queued frames restored", static_cast<unsigned>(loaded));
    free(buf);
  }
  f.close();
}

// Sends a frame that needs no persistence (CAP, STAT, ALERT, ...).
void sendTracked(MsgType type, uint32_t seq, const char* line, size_t len) {
  if (len == 0) return;
  sendRaw(line, len);
  if (sb::proto::needsAck(type)) g_tracker.add(type, seq, line, len, millis());
}

void sendAck(const sb::proto::Frame& f) {
  char line[sb::proto::kMaxLine + 1];
  sb::proto::AckMsg a;
  a.ackedSeq = f.seq;
  a.ackedType = f.type;
  const size_t n = sb::proto::encodeAck(line, sizeof(line), a);
  sendRaw(line, n);
}

void handleOut(const LinkOut& o) {
  char line[sb::proto::kMaxLine + 1];
  size_t n = 0;
  switch (o.type) {
    case MsgType::EVT:
    case MsgType::LOCK:
    case MsgType::TAP: {
      const uint32_t seq = nextSeq(o.type);  // persisted, never reused
      if (o.type == MsgType::EVT) n = sb::proto::encodeEvt(line, sizeof(line), seq, o.evt);
      else if (o.type == MsgType::LOCK) n = sb::proto::encodeLock(line, sizeof(line), seq, o.lock);
      else n = sb::proto::encodeTap(line, sizeof(line), seq, o.tap);
      if (n == 0) return;
      g_outbox.push(o.type, seq, line);  // persisted before the first send
      saveOutbox();
      return;  // sent by the outbox pump
    }
    case MsgType::CAP: {
      const uint32_t seq = ++g_txSeq;
      n = sb::proto::encodeCap(line, sizeof(line), seq);
      sendTracked(o.type, seq, line, n);
      return;
    }
    case MsgType::STAT: {
      const uint32_t seq = ++g_txSeq;
      n = sb::proto::encodeStat(line, sizeof(line), seq, o.stat);
      sendTracked(o.type, seq, line, n);
      return;
    }
    case MsgType::ALERT: {
      const uint32_t seq = ++g_txSeq;
      n = sb::proto::encodeAlert(line, sizeof(line), seq, o.alert);
      sendTracked(o.type, seq, line, n);
      return;
    }
    default:
      return;
  }
}

void pumpOutbox(uint32_t now) {
  while (!g_tracker.full()) {
    sb::Outbox::Item* it = g_outbox.next(now, cfg::kQueueRetryMs, inFlight, nullptr);
    if (it == nullptr) return;
    char line[sb::proto::kMaxLine + 2];
    const size_t len = strlen(it->line);
    memcpy(line, it->line, len);
    line[len] = '\n';
    line[len + 1] = '\0';
    sendRaw(line, len + 1);
    g_tracker.add(it->type, it->seq, line, len + 1, now);
    g_outbox.markTried(it, now);
  }
}

void applyCfg(const sb::proto::Frame& f) {
  sb::proto::CfgPair pairs[sb::proto::kMaxFields];
  const int n = sb::proto::decodeCfg(f, pairs, sb::proto::kMaxFields);
  if (n <= 0) return;
  int applied = 0;
  xSemaphoreTake(cfgMutex, portMAX_DELAY);
  for (int i = 0; i < n; ++i) {
    if (config.apply(pairs[i].key, pairs[i].value)) applied++;
    else log_w("CFG ignored %s=%s", pairs[i].key, pairs[i].value);
  }
  if (applied > 0) saveConfig(config);
  xSemaphoreGive(cfgMutex);
  if (applied > 0) {
    CtlEvent ev{};
    ev.type = CtlType::CONFIG;
    postCtl(ev);
  }
}

void onFrame(const sb::proto::Frame& f, void*) {
  const size_t ti = static_cast<size_t>(f.type);
  if (sb::proto::needsAck(f.type)) {
    sendAck(f);
    // The S3 resends when our ACK is lost: process each (type, seq) once.
    if (f.type != MsgType::HELLO && g_haveRx[ti] && g_lastRx[ti] == f.seq) return;
    g_haveRx[ti] = true;
    g_lastRx[ti] = f.seq;
  }
  switch (f.type) {
    case MsgType::ACK: {
      sb::proto::AckMsg a;
      if (!sb::proto::decodeAck(f, a)) return;
      if (g_tracker.onAck(a.ackedSeq, a.ackedType)) g_linkHealthy = true;
      if (a.ackedType == MsgType::EVT || a.ackedType == MsgType::LOCK || a.ackedType == MsgType::TAP) {
        if (g_outbox.remove(a.ackedType, a.ackedSeq)) g_outboxDirty = true;
      }
      return;
    }
    case MsgType::PONG:
      g_pong.onPong(f.seq);
      g_linkHealthy = true;
      return;
    case MsgType::PING: {  // the S3 may ping us too
      char line[32];
      sendRaw(line, sb::proto::encodePong(line, sizeof(line), f.seq));
      return;
    }
    case MsgType::HELLO: {
      sb::proto::HelloMsg h;
      if (sb::proto::decodeHello(f, h)) log_i("S3 online fw=%s model=%s", h.fw, h.model);
      for (size_t i = 0; i < kTypeCount; ++i) g_haveRx[i] = false;  // S3 restarted its seqs
      g_haveRx[ti] = true;
      g_lastRx[ti] = f.seq;
      g_pong.onPong(f.seq);
      return;
    }
    case MsgType::ITEM: {
      CtlEvent ev{};
      ev.type = CtlType::ITEM;
      postCtl(ev);
      return;
    }
    case MsgType::DET: {
      CtlEvent ev{};
      ev.type = CtlType::DET;
      if (sb::proto::decodeDet(f, ev.det)) postCtl(ev);
      return;
    }
    case MsgType::CFG:
      applyCfg(f);
      return;
    case MsgType::CARDBEGIN: {
      uint32_t v, c;
      if (!sb::proto::decodeCardBatch(f, v, c)) return;
      xSemaphoreTake(cardsMutex, portMAX_DELAY);
      cards.beginUpdate(v, c);
      xSemaphoreGive(cardsMutex);
      return;
    }
    case MsgType::CARD: {
      sb::proto::CardMsg m;
      if (!sb::proto::decodeCard(f, m)) return;
      xSemaphoreTake(cardsMutex, portMAX_DELAY);
      cards.stage(m);
      xSemaphoreGive(cardsMutex);
      return;
    }
    case MsgType::CARDEND: {
      uint32_t v, c;
      if (!sb::proto::decodeCardBatch(f, v, c)) return;
      xSemaphoreTake(cardsMutex, portMAX_DELAY);
      const bool ok = cards.commit(v, c);
      if (ok) saveCards(cards);
      xSemaphoreGive(cardsMutex);
      log_i("card list v%lu (%lu cards): %s", static_cast<unsigned long>(v),
            static_cast<unsigned long>(c), ok ? "applied" : "REJECTED (count mismatch)");
      return;
    }
    case MsgType::TIME: {
      uint32_t ts;
      if (sb::proto::decodeTime(f, ts) && ts > 1600000000u) setUnixTime(ts);
      return;
    }
    case MsgType::ERR: {
      char code[32];
      if (sb::proto::decodeErr(f, code, sizeof(code))) log_w("S3 error: %s", code);
      return;
    }
    default:
      return;
  }
}

}  // namespace

void linkTask(void*) {
  esp_task_wdt_add(nullptr);
  g_uart.begin(cfg::kLinkBaud, SERIAL_8N1, PIN_LINK_RX, PIN_LINK_TX);
  g_reader.setCallback(onFrame, nullptr);
  loadOutbox();

  uint32_t lastPing = 0;
  uint8_t buf[64];
  for (;;) {
    const uint32_t now = millis();

    int avail;
    while ((avail = g_uart.available()) > 0) {
      const size_t n = g_uart.readBytes(buf, avail > static_cast<int>(sizeof(buf)) ? sizeof(buf) : avail);
      g_reader.feed(reinterpret_cast<const char*>(buf), n);
    }

    LinkOut o;
    while (xQueueReceive(linkQueue, &o, 0) == pdTRUE) handleOut(o);

    pumpOutbox(now);
    g_tracker.poll(now, resendCb, failCb, nullptr);
    if (g_outboxDirty) saveOutbox();

    if (now - lastPing >= cfg::kPingPeriodMs) {
      lastPing = now;
      char line[32];
      const uint32_t seq = ++g_txSeq;
      sendRaw(line, sb::proto::encodePing(line, sizeof(line), seq));
      g_pong.onPingSent(seq);
      if (g_pong.faulty() != g_cameraFaulty) {
        g_cameraFaulty = g_pong.faulty();
        CtlEvent ev{};
        ev.type = CtlType::CAMERA;
        ev.flag = g_cameraFaulty;
        postCtl(ev);
      }
    }
    if (!g_pong.faulty() && g_cameraFaulty) {
      g_cameraFaulty = false;
      CtlEvent ev{};
      ev.type = CtlType::CAMERA;
      ev.flag = false;
      postCtl(ev);
    }

    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

}  // namespace app
