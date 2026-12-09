#include "sb_fusion.h"

#include <string.h>

namespace sb {
namespace fusion {

namespace {

bool ieq(const char* a, const char* b) {
  if (a == nullptr || b == nullptr) return false;
  for (; *a && *b; ++a, ++b) {
    char ca = *a, cb = *b;
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
    if (ca != cb) return false;
  }
  return *a == '\0' && *b == '\0';
}

}  // namespace

Fomo fomoFromLabel(const char* label) {
  if (label == nullptr || *label == '\0' || ieq(label, "none") || ieq(label, "-")) return Fomo::NONE;
  if (ieq(label, "plastic")) return Fomo::PLASTIC;
  if (ieq(label, "paper")) return Fomo::PAPER;
  if (ieq(label, "metal")) return Fomo::METAL;
  // "other", "unknown" and any unexpected label from a re-trained model.
  return Fomo::OTHER;
}

const char* fomoLabel(Fomo f) {
  switch (f) {
    case Fomo::PLASTIC: return "plastic";
    case Fomo::PAPER: return "paper";
    case Fomo::METAL: return "metal";
    case Fomo::OTHER: return "other";
    case Fomo::NONE: return "none";
  }
  return "none";
}

const char* materialName(Material m) {
  switch (m) {
    case Material::PLASTIC: return "plastic";
    case Material::PAPER: return "paper";
    case Material::METAL: return "metal";
    case Material::UNKNOWN: return "unknown";
  }
  return "unknown";
}

const char* materialTitle(Material m) {
  switch (m) {
    case Material::PLASTIC: return "Plastic";
    case Material::PAPER: return "Paper";
    case Material::METAL: return "Metal";
    case Material::UNKNOWN: return "Unknown";
  }
  return "Unknown";
}

bool materialFromName(const char* name, Material& out) {
  if (ieq(name, "plastic")) out = Material::PLASTIC;
  else if (ieq(name, "paper")) out = Material::PAPER;
  else if (ieq(name, "metal")) out = Material::METAL;
  else if (ieq(name, "unknown")) out = Material::UNKNOWN;
  else return false;
  return true;
}

uint8_t compartmentOf(Material m) { return static_cast<uint8_t>(m) + 1; }

Material materialOfCompartment(uint8_t c) {
  if (c >= 1 && c <= kNumCompartments) return static_cast<Material>(c - 1);
  return Material::UNKNOWN;
}

FusionResult fuse(const FusionInput& in, const FusionConfig& cfg) {
  FusionResult r;
  if (in.objects >= 2) {
    r.decision = Decision::REJECT_MULTIPLE;
    r.finalClass = Material::UNKNOWN;
    r.reason = Reason::MULTIPLE_OBJECTS;
    return r;
  }
  r.decision = Decision::SORT;
  if (in.inductiveMetal) {
    r.finalClass = Material::METAL;
    r.reason = (in.fomo == Fomo::METAL && in.conf >= cfg.metalMinConf) ? Reason::METAL_AGREE
                                                                         : Reason::INDUCTIVE_OVERRIDE;
    return r;
  }
  switch (in.fomo) {
    case Fomo::METAL:
      r.finalClass = Material::UNKNOWN;
      r.reason = Reason::METAL_NOT_CONFIRMED;
      break;
    case Fomo::PLASTIC:
    case Fomo::PAPER:
      if (in.conf >= cfg.minConf) {
        r.finalClass = in.fomo == Fomo::PLASTIC ? Material::PLASTIC : Material::PAPER;
        r.reason = Reason::VISION_CONFIDENT;
      } else {
        r.finalClass = Material::UNKNOWN;
        r.reason = Reason::LOW_CONFIDENCE;
      }
      break;
    case Fomo::OTHER:
    case Fomo::NONE:
      r.finalClass = Material::UNKNOWN;
      r.reason = Reason::NO_DETECTION;
      break;
  }
  return r;
}

Material visionOnly(const FusionInput& in, const FusionConfig& cfg) {
  switch (in.fomo) {
    case Fomo::PLASTIC: return in.conf >= cfg.minConf ? Material::PLASTIC : Material::UNKNOWN;
    case Fomo::PAPER: return in.conf >= cfg.minConf ? Material::PAPER : Material::UNKNOWN;
    case Fomo::METAL: return in.conf >= cfg.metalMinConf ? Material::METAL : Material::UNKNOWN;
    default: return Material::UNKNOWN;
  }
}

const char* reasonName(Reason r) {
  switch (r) {
    case Reason::METAL_AGREE: return "METAL_AGREE";
    case Reason::INDUCTIVE_OVERRIDE: return "INDUCTIVE_OVERRIDE";
    case Reason::METAL_NOT_CONFIRMED: return "METAL_NOT_CONFIRMED";
    case Reason::VISION_CONFIDENT: return "VISION_CONFIDENT";
    case Reason::LOW_CONFIDENCE: return "LOW_CONFIDENCE";
    case Reason::NO_DETECTION: return "NO_DETECTION";
    case Reason::MULTIPLE_OBJECTS: return "MULTIPLE_OBJECTS";
  }
  return "?";
}

bool countsForPoints(Material finalClass, bool hasStudent) {
  return hasStudent && (finalClass == Material::PLASTIC || finalClass == Material::METAL);
}

Progress pointsProgress(uint32_t countedItems, uint32_t itemsPerPoint) {
  if (itemsPerPoint == 0) itemsPerPoint = 1;
  return Progress{countedItems / itemsPerPoint, countedItems % itemsPerPoint};
}

uint8_t fillPercent(float emptyDepthCm, float distanceCm) {
  if (emptyDepthCm <= 0.f || distanceCm < 0.f) return 0;
  float pct = (emptyDepthCm - distanceCm) / emptyDepthCm * 100.f;
  if (pct < 0.f) pct = 0.f;
  if (pct > 100.f) pct = 100.f;
  return static_cast<uint8_t>(pct + 0.5f);
}

float medianOf(const float* samples, size_t n) {
  float v[15];
  size_t m = 0;
  for (size_t i = 0; i < n && m < 15; ++i) {
    if (samples[i] > 0.f) v[m++] = samples[i];
  }
  if (m == 0) return -1.f;
  // insertion sort (tiny n)
  for (size_t i = 1; i < m; ++i) {
    const float x = v[i];
    size_t j = i;
    while (j > 0 && v[j - 1] > x) {
      v[j] = v[j - 1];
      --j;
    }
    v[j] = x;
  }
  return (m % 2 == 1) ? v[m / 2] : (v[m / 2 - 1] + v[m / 2]) / 2.f;
}

float echoUsToCm(uint32_t echoUs) {
  // speed of sound 343 m/s -> 0.0343 cm/us, round trip /2
  return static_cast<float>(echoUs) * 0.01715f;
}

bool FillLatch::update(uint8_t fillPct) {
  if (!latched_) {
    if (fillPct >= full_) {
      latched_ = true;
      unlockSeen_ = false;
      return true;
    }
    return false;
  }
  if (unlockSeen_ && fillPct < clear_) {
    latched_ = false;
    unlockSeen_ = false;
    return true;
  }
  return false;
}

}  // namespace fusion
}  // namespace sb
