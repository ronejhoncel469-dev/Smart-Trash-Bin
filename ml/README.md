# Machine learning (Edge Impulse FOMO)

## Current model

| setting | value |
|---|---|
| Edge Impulse project | "Image Recognition" (id 1179211), deployment version 11 |
| Model type | FOMO (object detection, centroids) |
| Input | 96 × 96, grayscale (1 channel), int8 quantized |
| Labels | `metal`, `paper`, `plastic`, `unknown` |
| Box threshold | 0.5 in the export; overridden at runtime by `fomo_threshold` (admin Settings) |
| Library location | `firmware/vision-node/lib/Image_Recognition_inferencing/` (Arduino library export) |
| Version reported to the cloud | `ei-1179211-v11` (shown on the dashboard and stored in `device_status`) |

The brief planned an extra `other` class. Your export calls it `unknown`; the
firmware treats both names the same (anything not plastic/paper/metal is
Unknown). See `docs/DECISIONS.md`.

## How the firmware uses the model

1. IR sensor sees an item → chamber LED on → one frame discarded (auto exposure) → QVGA JPEG.
2. JPEG → RGB888 → crop and resize to 96 × 96 → `run_classifier()`.
3. FOMO boxes above `fomo_threshold` are merged when their centres are closer
   than `kFomoMergePx` (one item = one object). The best box gives the class and
   confidence; the box count is sent as `objects`.
4. The main board fuses it with the inductive sensor (`firmware/shared/fusion`):
   - 2 or more objects → refused ("One item at a time")
   - inductive sensor says metal → **metal** (whatever the camera saw)
   - camera says metal but the inductive sensor does not → **unknown** (not confirmed)
   - camera says plastic/paper with confidence ≥ `min_conf` → that class
   - anything else (low confidence, `unknown`/`other`, nothing seen) → **unknown**

All thresholds are in the admin **Settings** page (sent to the bin as CFG frames).

## Dataset rules (for retraining)

- Photograph items **inside the real chamber**, with the chamber LED on, from the
  ESP32-S3 camera itself (turn on **Collect mode** in Settings: every capture is
  saved to the SD card as `/collect/<time>.jpg`).
- One item per photo. Label it with one centred bounding box.
- Balance: at least 100 images per class; include crushed, wet, dirty, labelled
  and transparent items, and both orientations.
- `unknown`: food wrappers, tissue, styro, glass, cloth, empty tray (no box).
- Keep 20 % as the test set; never photograph the same physical item for both
  training and test.
- Record every retrain in the table below.

## How to update the model on the bin

1. Edge Impulse → **Deployment** → **Arduino library** → Build. Download the zip.
2. Delete `firmware/vision-node/lib/Image_Recognition_inferencing/` and unzip the
   new library there (the folder name must stay `Image_Recognition_inferencing`;
   if Edge Impulse names it differently, rename the folder **and** update the
   `#include` in `src/vision_task.cpp` and `lib_ignore` in `platformio.ini`).
3. If the input size changed (e.g. 160 × 160), nothing else changes: the firmware
   reads `EI_CLASSIFIER_INPUT_WIDTH/HEIGHT` from the library.
4. Build and flash from PowerShell:
   ```powershell
   cd firmware\vision-node
   pio run -e s3cam -t upload
   ```
5. The dashboard shows the new `model` version after the next status upload (≤ 5 min).

`s3cam_stub` builds the same firmware with a fake classifier (`lib/ei_stub`); CI
uses it so the build does not depend on the 24 MB model library.

## Results log

| date | EI version | images (train/test) | EI test accuracy | on-device accuracy (TEST_RESULTS T1) | notes |
|---|---|---|---|---|---|
| | v11 | | | | current export |
