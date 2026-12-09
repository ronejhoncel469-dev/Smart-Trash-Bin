// Bench: onboard microSD in SD_MMC 1-bit mode (CLK 39, CMD 38, D0 40).
// Writes, appends, reads back and times a 100-line JSONL file like events.jsonl.
#include <FS.h>
#include <SD_MMC.h>

#include "../bench_common.h"

constexpr int kLines = 100;

void setup() {
  bench::begin("sd");
  SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0);
  if (!SD_MMC.begin("/sdcard", true)) {
    Serial.println("mount FAILED (card inserted? FAT32?)");
    return;
  }
  Serial.printf("card type %d, size %llu MB, used %llu KB\n", SD_MMC.cardType(), SD_MMC.cardSize() >> 20,
                SD_MMC.usedBytes() >> 10);
  SD_MMC.remove("/bench.jsonl");
  uint32_t t0 = millis();
  for (int i = 1; i <= kLines; ++i) {
    File f = SD_MMC.open("/bench.jsonl", FILE_APPEND);
    f.printf("{\"k\":\"evt\",\"seq\":%d,\"final_class\":\"plastic\"}\n", i);
    f.close();
  }
  const uint32_t appendMs = millis() - t0;
  t0 = millis();
  File f = SD_MMC.open("/bench.jsonl", FILE_READ);
  int lines = 0;
  while (f.available()) {
    if (f.read() == '\n') ++lines;
  }
  f.close();
  Serial.printf("%d appends (open+write+close each) in %lu ms (%.1f ms/event); read back %d lines in %lu ms\n", kLines,
                static_cast<unsigned long>(appendMs), appendMs / static_cast<float>(kLines), lines,
                static_cast<unsigned long>(millis() - t0));
  Serial.println(lines == kLines ? "PASS" : "FAIL");
  if (SD_MMC.exists(cfg::kEventsPath)) {
    File e = SD_MMC.open(cfg::kEventsPath, FILE_READ);
    Serial.printf("%s exists: %u bytes\n", cfg::kEventsPath, static_cast<unsigned>(e.size()));
    e.close();
  }
}

void loop() { delay(1000); }
