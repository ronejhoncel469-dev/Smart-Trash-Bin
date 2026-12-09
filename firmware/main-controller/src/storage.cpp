// NVS (Preferences) for config + sequence counters, LittleFS for the card list.
#include <LittleFS.h>
#include <Preferences.h>

#include "app.h"

namespace app {

namespace {
Preferences g_prefs;
constexpr const char* kNs = "sbmain";
constexpr const char* kCardsPath = "/cards.txt";
constexpr const char* kCardsTmp = "/cards.tmp";
}  // namespace

void storageBegin() {
  g_prefs.begin(kNs, false);
  if (!LittleFS.begin(true)) {  // format on first boot
    log_e("LittleFS mount failed");
  }
}

void loadConfig(sb::BinConfig& c) {
  const String s = g_prefs.getString("cfg", "");
  if (s.length() > 0) {
    [[maybe_unused]] const size_t n = c.deserialize(s.c_str());
    log_i("config: %u keys from NVS", static_cast<unsigned>(n));
  }
}

void saveConfig(const sb::BinConfig& c) {
  char buf[768];
  c.serialize(buf, sizeof(buf));
  g_prefs.putString("cfg", buf);
}

uint32_t nextSeq(sb::proto::MsgType type) {
  const char* key = type == sb::proto::MsgType::EVT    ? "seq_evt"
                    : type == sb::proto::MsgType::LOCK ? "seq_lock"
                                                       : "seq_tap";
  // Persist BEFORE use so a reboot can never reuse a seq (server dedupes on it).
  const uint32_t next = g_prefs.getULong(key, 0) + 1;
  g_prefs.putULong(key, next);
  return next;
}

bool loadCards(sb::CardCache& c) {
  File f = LittleFS.open(kCardsPath, "r");
  if (!f) return false;
  const size_t size = f.size();
  char* buf = static_cast<char*>(malloc(size + 1));
  if (buf == nullptr) {
    f.close();
    return false;
  }
  const size_t n = f.readBytes(buf, size);
  buf[n] = '\0';
  f.close();
  const bool ok = c.deserialize(buf);
  free(buf);
  return ok;
}

bool saveCards(const sb::CardCache& c) {
  const size_t cap = 96 * (c.size() + 2);
  char* buf = static_cast<char*>(malloc(cap));
  if (buf == nullptr) return false;
  const size_t n = c.serialize(buf, cap);
  bool ok = false;
  if (n > 0) {
    File f = LittleFS.open(kCardsTmp, "w");
    if (f) {
      ok = f.write(reinterpret_cast<const uint8_t*>(buf), n) == n;
      f.close();
      if (ok) {
        LittleFS.remove(kCardsPath);
        ok = LittleFS.rename(kCardsTmp, kCardsPath);
      }
    }
  }
  free(buf);
  return ok;
}

}  // namespace app
