// Vision node entry point: safe pin states, NVS settings, SD, camera, tasks,
// and a small USB-serial console for provisioning (device key, URL, APN).
//
// Console commands (115200 baud, newline):
//   show                 print settings (key masked)
//   set url <https://..> base URL of the web app
//   set id <BIN-001>     device id
//   set key <secret>     device API key (from the admin "rotate key" page)
//   set apn <apn>        SIM APN
//   reboot
#include <Arduino.h>
#include <Preferences.h>
#include <esp_task_wdt.h>

#include "app.h"
#include "config.h"
#include "pins.h"

namespace vn {

Settings settings;
std::atomic<bool> collectMode{false};
std::atomic<float> fomoThreshold{cfg::kFomoThreshold};

namespace {
Preferences g_prefs;
constexpr const char* kNs = "sbvision";

portMUX_TYPE g_timeMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t g_unixBase = 0;     // unix seconds at g_millisBase
uint32_t g_millisBase = 0;

constexpr uint8_t kLightLevel = 24;  // keep the onboard LED dim
}  // namespace

void settingsLoad() {
  g_prefs.begin(kNs, false);
  settings.baseUrl = g_prefs.getString("url", cfg::kDefaultBaseUrl);
  settings.deviceId = g_prefs.getString("id", cfg::kDefaultDeviceId);
  settings.deviceKey = g_prefs.getString("key", cfg::kDefaultDeviceKey);
  settings.apn = g_prefs.getString("apn", cfg::kDefaultApn);
  while (settings.baseUrl.endsWith("/")) settings.baseUrl.remove(settings.baseUrl.length() - 1);
}

bool settingsSet(const char* key, const char* value) {
  String v(value);
  v.trim();
  if (v.length() == 0) return false;
  if (strcmp(key, "url") == 0) {
    if (!v.startsWith("https://") && !v.startsWith("http://")) return false;
    while (v.endsWith("/")) v.remove(v.length() - 1);
    settings.baseUrl = v;
    g_prefs.putString("url", v);
  } else if (strcmp(key, "id") == 0) {
    settings.deviceId = v;
    g_prefs.putString("id", v);
  } else if (strcmp(key, "key") == 0) {
    settings.deviceKey = v;
    g_prefs.putString("key", v);
  } else if (strcmp(key, "apn") == 0) {
    settings.apn = v;
    g_prefs.putString("apn", v);
  } else {
    return false;
  }
  return true;
}

namespace {
void printSettings() {
  const String& k = settings.deviceKey;
  String masked = k.length() > 4 ? String("****") + k.substring(k.length() - 4) : String(k.length() ? "****" : "(not set)");
  Serial.printf("fw    %s\nurl   %s\nid    %s\nkey   %s\napn   %s\ntime  %lu\nsd    %s\ncam   %s\n", FW_VERSION,
                settings.baseUrl.c_str(), settings.deviceId.c_str(), masked.c_str(), settings.apn.c_str(),
                static_cast<unsigned long>(unixTime()), sdReady() ? "ok" : "FAIL", cameraOk ? "ok" : "FAIL");
}

String g_consoleLine;
}  // namespace

void serialConsolePoll() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') continue;
    if (c != '\n') {
      if (g_consoleLine.length() < 200) g_consoleLine += c;
      continue;
    }
    String line = g_consoleLine;
    g_consoleLine = "";
    line.trim();
    if (line.length() == 0) continue;
    if (line == "show") {
      printSettings();
    } else if (line == "reboot") {
      Serial.println("rebooting");
      delay(100);
      ESP.restart();
    } else if (line.startsWith("set ")) {
      const int sp = line.indexOf(' ', 4);
      if (sp < 0) {
        Serial.println("usage: set <url|id|key|apn> <value>");
        continue;
      }
      const String key = line.substring(4, sp);
      const String value = line.substring(sp + 1);
      if (settingsSet(key.c_str(), value.c_str())) Serial.printf("ok: %s saved (reboot to apply)\n", key.c_str());
      else Serial.println("error: bad key or value");
    } else {
      Serial.println("commands: show | set url|id|key|apn <value> | reboot");
    }
  }
}

void setUnixTime(uint32_t ts) {
  portENTER_CRITICAL(&g_timeMux);
  g_unixBase = ts;
  g_millisBase = millis();
  portEXIT_CRITICAL(&g_timeMux);
}

uint32_t unixTime() {
  portENTER_CRITICAL(&g_timeMux);
  const uint32_t base = g_unixBase;
  const uint32_t mb = g_millisBase;
  portEXIT_CRITICAL(&g_timeMux);
  if (base == 0) return 0;
  return base + (millis() - mb) / 1000u;
}

void setLight(Light l) {
#if PIN_STATUS_RGB >= 0
  uint8_t r = 0, g = 0, b = 0;
  switch (l) {
    case Light::BOOT: r = g = b = kLightLevel; break;
    case Light::NO_NETWORK: r = kLightLevel; g = kLightLevel / 2; break;
    case Light::ONLINE: g = kLightLevel; break;
    case Light::SYNCING: b = kLightLevel; break;
    case Light::ERROR: r = kLightLevel; break;
  }
  rgbLedWrite(PIN_STATUS_RGB, r, g, b);
#else
  (void)l;
#endif
}

}  // namespace vn

void setup() {
  // Safe states first: chamber LED off, inputs pulled up.
  pinMode(PIN_CHAMBER_LED, OUTPUT);
  digitalWrite(PIN_CHAMBER_LED, LOW);
  pinMode(PIN_IR_ITEM, INPUT_PULLUP);
  pinMode(PIN_INDUCTIVE, INPUT_PULLUP);

  Serial.begin(115200);
  vn::setLight(vn::Light::BOOT);
  log_i("vision node %s", FW_VERSION);

  vn::settingsLoad();
  if (vn::settings.deviceKey.length() == 0) {
    log_w("device key not set: type 'set key <key>' on this console (see README)");
  }

  vn::txQueue = xQueueCreate(16, sizeof(vn::TxFrame));
  vn::capQueue = xQueueCreate(2, sizeof(uint32_t));
  vn::alertQueue = xQueueCreate(8, sizeof(sb::proto::AlertMsg));

  if (!vn::sdBegin()) log_e("microSD not available: events stay queued on the main board");
  vn::cameraOk = vn::cameraBegin();
  if (!vn::cameraOk) log_e("camera init failed");

  // Task watchdog: every task registers itself (Arduino core 3.x / IDF 5).
  esp_task_wdt_config_t wdt = {};
  wdt.timeout_ms = cfg::kWatchdogMs;
  wdt.idle_core_mask = 0;
  wdt.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);

  xTaskCreatePinnedToCore(vn::linkTask, "link", 6144, nullptr, 3, nullptr, 1);
  xTaskCreatePinnedToCore(vn::visionTask, "vision", 16384, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(vn::cloudTask, "cloud", 16384, nullptr, 1, &vn::cloudTaskHandle, 0);
}

void loop() {
  vn::serialConsolePoll();
  delay(20);
}
