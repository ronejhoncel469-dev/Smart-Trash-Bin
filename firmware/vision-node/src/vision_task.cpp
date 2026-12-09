// vision task (core 1): IR item sensor -> ITEM; CAP -> chamber LED, capture,
// Edge Impulse FOMO, inductive majority vote -> DET.
//
// Image pipeline = the one from the working Edge Impulse sketch
// (bench/ei_original): JPEG QVGA capture -> RGB888 -> crop + resize to the
// model input (96x96). The impulse's DSP block converts to grayscale itself,
// so the camera does not need to run in grayscale (docs/DECISIONS.md).
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <img_converters.h>

#include "app.h"
#include "cloud_logic.h"
#include "config.h"
#include "pins.h"

#if defined(USE_EI_STUB)
#include "ei_stub.h"
#else
#include <Image_Recognition_inferencing.h>

#include "edge-impulse-sdk/dsp/image/image.hpp"
#endif

namespace vn {

std::atomic<bool> cameraOk{false};

namespace {

constexpr size_t kRgbBytes = 3;
constexpr uint32_t kIdleDelayMs = 10;

uint8_t* g_snapshot = nullptr;  // RGB888 QVGA buffer in PSRAM, reused for every item
volatile uint32_t g_irEdgeAt = 0;
volatile bool g_irEdge = false;
uint32_t g_lastItemAt = 0;
char g_model[32] = {};

void IRAM_ATTR onIrEdge() {
  g_irEdge = true;
  g_irEdgeAt = millis();
}

int getData(size_t offset, size_t length, float* out) {
  // fmt2rgb888 writes BGR; the impulse expects 0xRRGGBB packed in a float.
  size_t px = offset * kRgbBytes;
  for (size_t i = 0; i < length; ++i, px += kRgbBytes) {
    out[i] = static_cast<float>((g_snapshot[px + 2] << 16) + (g_snapshot[px + 1] << 8) + g_snapshot[px]);
  }
  return 0;
}

bool readInductive() {
  int levels[cfg::kInductiveSamples];
  for (uint8_t i = 0; i < cfg::kInductiveSamples; ++i) {
    levels[i] = digitalRead(PIN_INDUCTIVE);
    vTaskDelay(pdMS_TO_TICKS(cfg::kInductiveGapMs));
  }
  return sb::cloud::majorityLow(levels, cfg::kInductiveSamples);
}

// Captures one frame into g_snapshot (RGB888, raw size). Saves the JPEG in
// collect mode. Returns false on any camera error.
bool capture() {
  camera_fb_t* fb = esp_camera_fb_get();  // discard one frame: exposure settles under the LED
  if (fb != nullptr) esp_camera_fb_return(fb);
  fb = esp_camera_fb_get();
  if (fb == nullptr) return false;
  if (collectMode.load()) {
    if (!sdSaveJpeg(fb->buf, fb->len, unixTime())) log_w("collect: JPEG not saved");
  }
  const bool ok = fb->width == cfg::kRawWidth && fb->height == cfg::kRawHeight &&
                  fmt2rgb888(fb->buf, fb->len, fb->format, g_snapshot);
  esp_camera_fb_return(fb);
  return ok;
}

void sendDet(const sb::proto::DetMsg& d) {
  char line[sb::proto::kMaxLine + 1];
  const uint32_t seq = nextTxSeq();
  const size_t n = sb::proto::encodeDet(line, sizeof(line), seq, d);
  if (!queueFrame(sb::proto::MsgType::DET, seq, line, n)) log_w("DET not queued");
}

void sendItem() {
  char line[32];
  const uint32_t seq = nextTxSeq();
  queueFrame(sb::proto::MsgType::ITEM, seq, line, sb::proto::encodeItem(line, sizeof(line), seq));
}

void classify() {
  const uint32_t t0 = millis();
  sb::proto::DetMsg det;
  sb::proto::copyStr(det.cls, sizeof(det.cls), "none");

  digitalWrite(PIN_CHAMBER_LED, HIGH);
  vTaskDelay(pdMS_TO_TICKS(cfg::kLedWarmupMs));
  const bool captured = cameraOk.load() && g_snapshot != nullptr && capture();
  det.inductive = readInductive();
  digitalWrite(PIN_CHAMBER_LED, LOW);

  if (captured) {
    ei::image::processing::crop_and_interpolate_rgb888(g_snapshot, cfg::kRawWidth, cfg::kRawHeight, g_snapshot,
                                                       EI_CLASSIFIER_INPUT_WIDTH, EI_CLASSIFIER_INPUT_HEIGHT);
    ei::signal_t signal;
    signal.total_length = EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT;
    signal.get_data = &getData;
    ei_impulse_result_t result = {};
    const EI_IMPULSE_ERROR err = run_classifier(&signal, &result, false);
    if (err == EI_IMPULSE_OK) {
      sb::cloud::Box boxes[EI_CLASSIFIER_OBJECT_DETECTION_COUNT];
      size_t n = 0;
      for (uint32_t i = 0; i < result.bounding_boxes_count && n < EI_CLASSIFIER_OBJECT_DETECTION_COUNT; ++i) {
        const auto& bb = result.bounding_boxes[i];
        if (bb.value <= 0.f) continue;
        boxes[n++] = {bb.label, bb.value, bb.x, bb.y, bb.width, bb.height};
      }
      const sb::cloud::Summary s = sb::cloud::summarize(boxes, n, fomoThreshold.load(), cfg::kFomoMergePx);
      sb::proto::copyStr(det.cls, sizeof(det.cls), s.label);
      det.conf = s.conf;
      det.objects = s.objects;
    } else {
      log_e("run_classifier error %d", static_cast<int>(err));
    }
  } else {
    log_e("capture failed: sending 'none' (inductive still counts)");
  }
  det.inferMs = millis() - t0;
  sendDet(det);
  log_i("DET %s %.2f objects=%u inductive=%d %lums", det.cls, det.conf, det.objects, det.inductive,
        static_cast<unsigned long>(det.inferMs));
}

}  // namespace

const char* modelVersion() {
  if (g_model[0] == '\0') {
#if defined(EI_CLASSIFIER_STUB)
    snprintf(g_model, sizeof(g_model), "stub");
#else
    snprintf(g_model, sizeof(g_model), "ei-%d-v%d", EI_CLASSIFIER_PROJECT_ID, EI_CLASSIFIER_PROJECT_DEPLOY_VERSION);
#endif
  }
  return g_model;
}

bool cameraBegin() {
  camera_config_t c = {};
  c.pin_pwdn = PWDN_GPIO_NUM;
  c.pin_reset = RESET_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM;
  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_d6 = Y8_GPIO_NUM;
  c.pin_d5 = Y7_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;
  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d2 = Y4_GPIO_NUM;
  c.pin_d1 = Y3_GPIO_NUM;
  c.pin_d0 = Y2_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;
  c.pin_href = HREF_GPIO_NUM;
  c.pin_pclk = PCLK_GPIO_NUM;
  c.xclk_freq_hz = cfg::kXclkHz;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_QVGA;  // = cfg::kRawWidth x cfg::kRawHeight
  c.jpeg_quality = cfg::kJpegQuality;
  c.fb_count = 1;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  if (esp_camera_init(&c) != ESP_OK) return false;

  sensor_t* s = esp_camera_sensor_get();
  if (s != nullptr && s->id.PID == OV3660_PID) {  // same tweak as the Edge Impulse example
    s->set_vflip(s, 1);
    s->set_brightness(s, 1);
    s->set_saturation(s, 0);
  }
  g_snapshot = static_cast<uint8_t*>(
      heap_caps_malloc(cfg::kRawWidth * cfg::kRawHeight * kRgbBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  return g_snapshot != nullptr;
}

void visionTask(void*) {
  esp_task_wdt_add(nullptr);
  attachInterrupt(digitalPinToInterrupt(PIN_IR_ITEM), onIrEdge, FALLING);

  for (;;) {
    const uint32_t now = millis();
    // IR: valid when still LOW after the debounce time, and not right after an item.
    if (g_irEdge && now - g_irEdgeAt >= cfg::kIrDebounceMs) {
      g_irEdge = false;
      if (digitalRead(PIN_IR_ITEM) == LOW && now - g_lastItemAt >= cfg::kItemCooldownMs) {
        g_lastItemAt = now;
        sendItem();
      }
    }

    uint32_t capSeq;
    if (xQueueReceive(capQueue, &capSeq, pdMS_TO_TICKS(kIdleDelayMs)) == pdTRUE) {
      esp_task_wdt_reset();
      classify();
      g_lastItemAt = millis();  // the item falling out of the chamber must not re-trigger
    }
    esp_task_wdt_reset();
  }
}

}  // namespace vn
