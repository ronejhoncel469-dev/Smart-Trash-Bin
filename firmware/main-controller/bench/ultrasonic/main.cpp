// Bench: the four HC-SR04 sensors, one at a time, median of 5, with fill %.
// Use it for the fill-level error table (25/50/75/100 %) in TEST_RESULTS.md.
#include "../bench_common.h"
#include "sb_fusion.h"
#include "sensors_io.h"

sb::Ultrasonic g_us[4];
const char* const kNames[4] = {"plastic", "paper", "metal", "unknown"};

void setup() {
  bench::begin("ultrasonic");
  for (int i = 0; i < 4; ++i) g_us[i].begin(kUsTrigPins[i], kUsEchoPins[i], cfg::kUsTimeoutUs);
}

void loop() {
  for (int i = 0; i < 4; ++i) {
    float samples[cfg::kUsSamples];
    for (uint8_t s = 0; s < cfg::kUsSamples; ++s) {
      samples[s] = g_us[i].pingCm();
      delay(cfg::kUsGapMs);
    }
    const float cm = sb::fusion::medianOf(samples, cfg::kUsSamples);
    Serial.printf("%-8s %6.1f cm  fill %3u %%  (raw:", kNames[i], cm,
                  sb::fusion::fillPercent(cfg::kEmptyDepthCm[i], cm));
    for (uint8_t s = 0; s < cfg::kUsSamples; ++s) Serial.printf(" %.1f", samples[s]);
    Serial.println(")");
  }
  Serial.println();
  delay(1000);
}
