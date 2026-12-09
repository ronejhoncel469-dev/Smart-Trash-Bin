// Bench: camera (ESP32S3_EYE pin map), JPEG QVGA into PSRAM, with the chamber
// LED. Prints frame size, capture time and mean brightness of the RGB888 image.
// Type "s" to save a JPEG on the SD card (checks LED placement / focus).
#include <FS.h>
#include <SD_MMC.h>
#include <esp_camera.h>
#include <img_converters.h>

#include "../bench_common.h"

uint8_t* g_rgb = nullptr;

bool cameraInit() {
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
  c.frame_size = FRAMESIZE_QVGA;
  c.jpeg_quality = cfg::kJpegQuality;
  c.fb_count = 1;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  const esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) Serial.printf("esp_camera_init error 0x%x\n", err);
  return err == ESP_OK;
}

void setup() {
  bench::begin("camera");
  Serial.printf("PSRAM %u bytes free\n", static_cast<unsigned>(ESP.getFreePsram()));
  pinMode(PIN_CHAMBER_LED, OUTPUT);
  if (!cameraInit()) return;
  sensor_t* s = esp_camera_sensor_get();
  Serial.printf("sensor PID 0x%04X\n", s ? s->id.PID : 0);
  g_rgb = static_cast<uint8_t*>(ps_malloc(cfg::kRawWidth * cfg::kRawHeight * 3));
  SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0);
  if (!SD_MMC.begin("/sdcard", true)) Serial.println("(no SD card: 's' disabled)");
}

void loop() {
  String line;
  const bool save = bench::readLine(line) && line == "s";
  digitalWrite(PIN_CHAMBER_LED, HIGH);
  delay(cfg::kLedWarmupMs);
  camera_fb_t* fb = esp_camera_fb_get();
  if (fb) esp_camera_fb_return(fb);
  const uint32_t t0 = millis();
  fb = esp_camera_fb_get();
  const uint32_t capMs = millis() - t0;
  digitalWrite(PIN_CHAMBER_LED, LOW);
  if (!fb) {
    Serial.println("capture FAILED");
    delay(1000);
    return;
  }
  uint64_t sum = 0;
  const bool ok = g_rgb && fmt2rgb888(fb->buf, fb->len, fb->format, g_rgb);
  if (ok) {
    for (size_t i = 0; i < cfg::kRawWidth * cfg::kRawHeight * 3; ++i) sum += g_rgb[i];
  }
  Serial.printf("%ux%u jpeg %u B, capture %lu ms, mean %u\n", fb->width, fb->height, static_cast<unsigned>(fb->len),
                static_cast<unsigned long>(capMs),
                ok ? static_cast<unsigned>(sum / (cfg::kRawWidth * cfg::kRawHeight * 3)) : 0u);
  if (save) {
    File f = SD_MMC.open("/bench.jpg", FILE_WRITE);
    if (f) {
      f.write(fb->buf, fb->len);
      f.close();
      Serial.println("saved /bench.jpg");
    }
  }
  esp_camera_fb_return(fb);
  delay(1000);
}
