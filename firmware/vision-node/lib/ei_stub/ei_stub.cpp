#include "ei_stub.h"

const char* ei_classifier_inferencing_categories[EI_CLASSIFIER_LABEL_COUNT] = {"metal", "paper",
                                                                               "plastic", "unknown"};

namespace {
ei_impulse_result_bounding_box_t g_boxes[1];
}

EI_IMPULSE_ERROR run_classifier(ei::signal_t* signal, ei_impulse_result_t* result, bool) {
  if (signal == nullptr || result == nullptr) return EI_IMPULSE_ERROR_SHAPES_DONT_MATCH;
  if (signal->total_length != EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT) {
    return EI_IMPULSE_ERROR_SHAPES_DONT_MATCH;
  }
  // Touch the data like the real impulse would (exercises the camera path).
  float px[8];
  signal->get_data(0, 8, px);
  result->bounding_boxes = g_boxes;
  result->bounding_boxes_count = 0;  // never detects anything
  result->timing = {0, 0, 1, 0};
  return EI_IMPULSE_OK;
}

namespace ei {
namespace image {
namespace processing {
// Nearest-neighbour stand-in for the SDK's bilinear crop+resize (RGB888).
int crop_and_interpolate_rgb888(const uint8_t* src, int sw, int sh, uint8_t* dst, int dw, int dh) {
  // centre crop to the destination aspect ratio
  int cw = sw, ch = sh;
  if (sw * dh > sh * dw) cw = sh * dw / dh;
  else ch = sw * dh / dw;
  const int ox = (sw - cw) / 2, oy = (sh - ch) / 2;
  for (int y = 0; y < dh; ++y) {
    for (int x = 0; x < dw; ++x) {
      const int sx = ox + x * cw / dw, sy = oy + y * ch / dh;
      for (int c = 0; c < 3; ++c) dst[(y * dw + x) * 3 + c] = src[(sy * sw + sx) * 3 + c];
    }
  }
  return 0;
}
}  // namespace processing
}  // namespace image
}  // namespace ei
