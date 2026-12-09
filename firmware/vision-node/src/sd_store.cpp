// microSD (SD_MMC, 1-bit) storage: the offline event log, the sync index and
// collect-mode JPEGs. All access goes through one mutex because the link task
// appends (before ACKing the main board) while the cloud task plans uploads.
#include <FS.h>
#include <SD_MMC.h>

#include "app.h"
#include "config.h"
#include "pins.h"

namespace vn {

namespace {

SemaphoreHandle_t g_sdMutex = nullptr;
bool g_ready = false;
sb::sync::SyncIndex g_idx;
uint32_t g_backlog = 0;

constexpr const char* kIdxTmp = "/sync.tmp";

// LineSource over an SD file, so the host-tested planner runs on the card.
class FileSource : public sb::sync::LineSource {
 public:
  explicit FileSource(fs::File& f) : f_(f) {}
  bool seek(uint32_t offset) override { return f_.seek(offset); }
  bool next(std::string& line, uint32_t& offset) override {
    for (;;) {
      if (!f_.available()) return false;
      offset = static_cast<uint32_t>(f_.position());
      line.clear();
      bool tooLong = false;
      int c;
      while ((c = f_.read()) >= 0 && c != '\n') {
        if (line.size() < cfg::kLogLineMax) line.push_back(static_cast<char>(c));
        else tooLong = true;
      }
      if (!tooLong) return true;  // over-long lines are skipped (corrupt)
    }
  }
  uint32_t size() override { return static_cast<uint32_t>(f_.size()); }

 private:
  fs::File& f_;
};

class Lock {
 public:
  Lock() { xSemaphoreTake(g_sdMutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(g_sdMutex); }
};

bool saveIndex() {
  fs::File f = SD_MMC.open(kIdxTmp, FILE_WRITE);
  if (!f) return false;
  const std::string s = g_idx.format();
  const bool ok = f.write(reinterpret_cast<const uint8_t*>(s.data()), s.size()) == s.size();
  f.close();
  if (!ok) return false;
  SD_MMC.remove(cfg::kSyncIdxPath);
  return SD_MMC.rename(kIdxTmp, cfg::kSyncIdxPath);
}

void loadIndex() {
  for (const char* path : {cfg::kSyncIdxPath, kIdxTmp}) {  // tmp survives a cut between remove and rename
    fs::File f = SD_MMC.open(path, FILE_READ);
    if (!f) continue;
    const String s = f.readString();
    f.close();
    if (g_idx.parse(s.c_str())) {
      log_i("sync.idx: evt %lu lock %lu tap %lu", static_cast<unsigned long>(g_idx.acked[0]),
            static_cast<unsigned long>(g_idx.acked[1]), static_cast<unsigned long>(g_idx.acked[2]));
      return;
    }
  }
}

}  // namespace

bool sdBegin() {
  g_sdMutex = xSemaphoreCreateMutex();
  SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0);
  if (!SD_MMC.begin("/sdcard", true /* 1-bit */)) return false;
  if (SD_MMC.cardType() == CARD_NONE) return false;
  if (!SD_MMC.exists(cfg::kCollectDir)) SD_MMC.mkdir(cfg::kCollectDir);
  loadIndex();
  g_ready = true;
  log_i("microSD %llu MB", SD_MMC.cardSize() / (1024ULL * 1024ULL));
  return true;
}

bool sdReady() { return g_ready; }

bool sdAppend(sb::sync::Kind kind, uint32_t seq, const std::string& line) {
  if (!g_ready) return false;
  Lock lock;
  uint32_t& last = g_idx.appended[static_cast<size_t>(kind)];
  if (seq <= last) return true;  // resend of a record we already hold
  fs::File f = SD_MMC.open(cfg::kEventsPath, FILE_APPEND);
  if (!f) return false;
  const size_t want = line.size();
  bool ok = f.write(reinterpret_cast<const uint8_t*>(line.data()), want) == want;
  ok = ok && f.write('\n') == 1;
  f.flush();
  f.close();
  if (!ok) return false;
  last = seq;
  saveIndex();
  g_backlog++;
  return true;
}

bool sdPlan(sb::sync::Kind kind, size_t maxRecords, sb::sync::Plan& out) {
  if (!g_ready) return false;
  Lock lock;
  fs::File f = SD_MMC.open(cfg::kEventsPath, FILE_READ);
  if (!f) {  // no log yet: nothing to send
    out = sb::sync::Plan{};
    out.batch.kind = kind;
    out.newScanFrom = 0;
    return true;
  }
  FileSource src(f);
  out = sb::sync::plan(src, g_idx, kind, maxRecords);
  f.close();
  g_backlog = out.pending[0] + out.pending[1] + out.pending[2];
  if (out.newScanFrom != g_idx.scanFrom) {
    g_idx.scanFrom = out.newScanFrom;
    saveIndex();
  }
  return true;
}

void sdApplyAck(sb::sync::Kind kind, uint32_t acked, uint32_t newScanFrom) {
  if (!g_ready) return;
  Lock lock;
  g_idx.applyAck(kind, acked);
  if (newScanFrom > g_idx.scanFrom) g_idx.scanFrom = newScanFrom;
  saveIndex();
}

uint32_t sdBacklog() { return g_backlog; }

bool sdSaveJpeg(const uint8_t* data, size_t len, uint32_t ts) {
  if (!g_ready || data == nullptr || len == 0) return false;
  Lock lock;
  char path[48];
  // ts may be 0 before network time: add millis so names stay unique
  snprintf(path, sizeof(path), "%s/%lu_%lu.jpg", cfg::kCollectDir, static_cast<unsigned long>(ts),
           static_cast<unsigned long>(millis()));
  fs::File f = SD_MMC.open(path, FILE_WRITE);
  if (!f) return false;
  const bool ok = f.write(data, len) == len;
  f.close();
  return ok;
}

}  // namespace vn
