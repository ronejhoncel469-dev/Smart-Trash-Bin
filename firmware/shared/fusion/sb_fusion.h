// Decision logic shared by the firmware and mirrored by the web reports.
// Pure C++, unit-tested on the host (`pio test -e native`).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sb {
namespace fusion {

// Final material classes. Compartment numbers are 1..4 in this order.
enum class Material : uint8_t { PLASTIC = 0, PAPER = 1, METAL = 2, UNKNOWN = 3 };
constexpr size_t kNumCompartments = 4;

// What FOMO reported. OTHER covers the model's extra class ("other" or
// "unknown" depending on the export), NONE means no centroid above threshold.
enum class Fomo : uint8_t { PLASTIC, PAPER, METAL, OTHER, NONE };

Fomo fomoFromLabel(const char* label);
const char* fomoLabel(Fomo f);
const char* materialName(Material m);       // "plastic", "paper", "metal", "unknown"
const char* materialTitle(Material m);      // "Plastic", ... (for the LCD)
bool materialFromName(const char* name, Material& out);
uint8_t compartmentOf(Material m);          // 1..4
Material materialOfCompartment(uint8_t compartment);  // 1..4 -> class

struct FusionConfig {
  float minConf = 0.70f;       // plastic/paper acceptance threshold
  float metalMinConf = 0.60f;  // FOMO "metal" agreement threshold
};

enum class Decision : uint8_t { SORT, REJECT_MULTIPLE };

enum class Reason : uint8_t {
  METAL_AGREE,          // FOMO metal >= metalMinConf and inductive metal
  INDUCTIVE_OVERRIDE,   // inductive metal, FOMO said something else / weak / none
  METAL_NOT_CONFIRMED,  // FOMO metal but inductive says no metal -> unknown
  VISION_CONFIDENT,     // plastic/paper >= minConf, no metal
  LOW_CONFIDENCE,       // plastic/paper < minConf -> unknown
  NO_DETECTION,         // other / none -> unknown
  MULTIPLE_OBJECTS      // objects >= 2 -> reject, do not tilt
};

struct FusionInput {
  Fomo fomo = Fomo::NONE;
  float conf = 0.f;
  uint16_t objects = 0;
  bool inductiveMetal = false;
};

struct FusionResult {
  Decision decision = Decision::SORT;
  Material finalClass = Material::UNKNOWN;
  Reason reason = Reason::NO_DETECTION;
};

// The fusion table from the thesis (docs/PROTOCOL.md, "Fusion rules").
FusionResult fuse(const FusionInput& in, const FusionConfig& cfg);

// What the result would have been from vision alone (no inductive sensor);
// used for the vision-only vs fusion comparison.
Material visionOnly(const FusionInput& in, const FusionConfig& cfg);

const char* reasonName(Reason r);

// ---- points ---------------------------------------------------------------
// A disposal counts toward points when the final class is plastic or metal
// and a student card was used.
bool countsForPoints(Material finalClass, bool hasStudent);

struct Progress {
  uint32_t points;    // whole points earned from `countedItems`
  uint32_t progress;  // items toward the next point (0..itemsPerPoint-1)
};
Progress pointsProgress(uint32_t countedItems, uint32_t itemsPerPoint = 5);

// ---- fill level ----------------------------------------------------------
// fill% = (emptyDepth - distance) / emptyDepth, clamped to 0..100.
uint8_t fillPercent(float emptyDepthCm, float distanceCm);

// Median of n samples (n <= 15). Ignores samples <= 0 (timeouts).
// Returns -1 if no valid samples.
float medianOf(const float* samples, size_t n);

// HC-SR04 echo time (us) -> distance (cm) at ~20 C.
float echoUsToCm(uint32_t echoUs);

// Full/clear hysteresis per compartment:
//  - becomes FULL when fill >= fullPct
//  - FULL is cleared only after an admin unlock AND a reading < clearPct
class FillLatch {
 public:
  FillLatch(uint8_t fullPct = 85, uint8_t clearPct = 20) : full_(fullPct), clear_(clearPct) {}
  void setThresholds(uint8_t fullPct, uint8_t clearPct) {
    full_ = fullPct;
    clear_ = clearPct;
  }
  // Returns true when the latch state changed.
  bool update(uint8_t fillPct);
  void onAdminUnlock() { unlockSeen_ = true; }
  bool isFull() const { return latched_; }
  void forceClear() {
    latched_ = false;
    unlockSeen_ = false;
  }

 private:
  uint8_t full_;
  uint8_t clear_;
  bool latched_ = false;
  bool unlockSeen_ = false;
};

}  // namespace fusion
}  // namespace sb
