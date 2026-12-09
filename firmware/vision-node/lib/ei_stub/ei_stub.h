// Edge Impulse STUB: same interface as the exported Arduino library
// (run_classifier, ei_impulse_result_t, EI_CLASSIFIER_* macros) so the vision
// node compiles without the model. Selected with -DUSE_EI_STUB (env s3cam_stub).
// It never detects anything: every item ends up "none" -> Unknown (unless the
// inductive sensor says metal). See ml/README.md to use the real model.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <functional>

#define EI_CLASSIFIER_INPUT_WIDTH 96
#define EI_CLASSIFIER_INPUT_HEIGHT 96
#define EI_CLASSIFIER_LABEL_COUNT 4
#define EI_CLASSIFIER_OBJECT_DETECTION 1
#define EI_CLASSIFIER_OBJECT_DETECTION_COUNT 10
#define EI_CLASSIFIER_PROJECT_ID 0
#define EI_CLASSIFIER_PROJECT_DEPLOY_VERSION 0
#define EI_CLASSIFIER_STUB 1

typedef enum {
  EI_IMPULSE_OK = 0,
  EI_IMPULSE_ERROR_SHAPES_DONT_MATCH = -1,
} EI_IMPULSE_ERROR;

typedef struct {
  const char* label;
  uint32_t x;
  uint32_t y;
  uint32_t width;
  uint32_t height;
  float value;
} ei_impulse_result_bounding_box_t;

typedef struct {
  int sampling;
  int dsp;
  int classification;
  int anomaly;
} ei_impulse_result_timing_t;

typedef struct {
  ei_impulse_result_bounding_box_t* bounding_boxes;
  uint32_t bounding_boxes_count;
  ei_impulse_result_timing_t timing;
} ei_impulse_result_t;

namespace ei {
typedef struct ei_signal_t {
  std::function<int(size_t offset, size_t length, float* out_ptr)> get_data;
  size_t total_length;
} signal_t;

namespace image {
namespace processing {
int crop_and_interpolate_rgb888(const uint8_t* srcImage, int srcWidth, int srcHeight, uint8_t* dstImage,
                                int dstWidth, int dstHeight);
}  // namespace processing
}  // namespace image
}  // namespace ei

extern const char* ei_classifier_inferencing_categories[EI_CLASSIFIER_LABEL_COUNT];

EI_IMPULSE_ERROR run_classifier(ei::signal_t* signal, ei_impulse_result_t* result, bool debug = false);
