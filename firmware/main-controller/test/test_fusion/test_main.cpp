// Host tests for firmware/shared/fusion: every row of the fusion table,
// points progress and fill-level math.
#include <unity.h>

#include "sb_fusion.h"

using namespace sb::fusion;

void setUp() {}
void tearDown() {}

static FusionResult run(Fomo f, float conf, uint16_t objects, bool inductive) {
  FusionInput in;
  in.fomo = f;
  in.conf = conf;
  in.objects = objects;
  in.inductiveMetal = inductive;
  return fuse(in, FusionConfig());  // defaults: min 0.70, metal 0.60
}

// Row 1: metal, conf >= metal_min_conf (0.60) + inductive metal -> metal
void test_row1_metal_agree() {
  FusionResult r = run(Fomo::METAL, 0.60f, 1, true);
  TEST_ASSERT_EQUAL(Decision::SORT, r.decision);
  TEST_ASSERT_EQUAL(Material::METAL, r.finalClass);
  TEST_ASSERT_EQUAL(Reason::METAL_AGREE, r.reason);
  TEST_ASSERT_EQUAL(Material::METAL, run(Fomo::METAL, 0.95f, 1, true).finalClass);
}

// Row 2: anything / none + inductive metal -> metal (inductive overrides)
void test_row2_inductive_overrides() {
  const Fomo all[] = {Fomo::PLASTIC, Fomo::PAPER, Fomo::OTHER, Fomo::NONE};
  for (Fomo f : all) {
    FusionResult r = run(f, 0.99f, f == Fomo::NONE ? 0 : 1, true);
    TEST_ASSERT_EQUAL(Material::METAL, r.finalClass);
    TEST_ASSERT_EQUAL(Reason::INDUCTIVE_OVERRIDE, r.reason);
  }
  // weak FOMO metal is still metal because the sensor confirms it
  FusionResult weak = run(Fomo::METAL, 0.30f, 1, true);
  TEST_ASSERT_EQUAL(Material::METAL, weak.finalClass);
  TEST_ASSERT_EQUAL(Reason::INDUCTIVE_OVERRIDE, weak.reason);
}

// Row 3: metal + no metal -> unknown (no points)
void test_row3_metal_not_confirmed() {
  FusionResult r = run(Fomo::METAL, 0.95f, 1, false);
  TEST_ASSERT_EQUAL(Material::UNKNOWN, r.finalClass);
  TEST_ASSERT_EQUAL(Reason::METAL_NOT_CONFIRMED, r.reason);
  TEST_ASSERT_FALSE(countsForPoints(r.finalClass, true));
}

// Row 4: plastic/paper conf >= min_conf (0.70), no metal -> plastic/paper
void test_row4_confident_vision() {
  TEST_ASSERT_EQUAL(Material::PLASTIC, run(Fomo::PLASTIC, 0.70f, 1, false).finalClass);
  TEST_ASSERT_EQUAL(Material::PAPER, run(Fomo::PAPER, 0.91f, 1, false).finalClass);
  TEST_ASSERT_EQUAL(Reason::VISION_CONFIDENT, run(Fomo::PAPER, 0.91f, 1, false).reason);
}

// Row 5: plastic/paper conf < min_conf, no metal -> unknown
void test_row5_low_confidence() {
  FusionResult r = run(Fomo::PLASTIC, 0.69f, 1, false);
  TEST_ASSERT_EQUAL(Material::UNKNOWN, r.finalClass);
  TEST_ASSERT_EQUAL(Reason::LOW_CONFIDENCE, r.reason);
  TEST_ASSERT_EQUAL(Material::UNKNOWN, run(Fomo::PAPER, 0.10f, 1, false).finalClass);
}

// Row 6: other or no detection, no metal -> unknown
void test_row6_other_or_none() {
  TEST_ASSERT_EQUAL(Material::UNKNOWN, run(Fomo::OTHER, 0.99f, 1, false).finalClass);
  FusionResult r = run(Fomo::NONE, 0.f, 0, false);
  TEST_ASSERT_EQUAL(Material::UNKNOWN, r.finalClass);
  TEST_ASSERT_EQUAL(Reason::NO_DETECTION, r.reason);
}

// Row 7: objects >= 2 -> reject regardless of anything else
void test_row7_multiple_objects_rejected() {
  const bool ind[] = {false, true};
  for (bool i : ind) {
    FusionResult r = run(Fomo::PLASTIC, 0.99f, 2, i);
    TEST_ASSERT_EQUAL(Decision::REJECT_MULTIPLE, r.decision);
    TEST_ASSERT_EQUAL(Reason::MULTIPLE_OBJECTS, r.reason);
  }
  TEST_ASSERT_EQUAL(Decision::REJECT_MULTIPLE, run(Fomo::METAL, 0.9f, 5, true).decision);
}

void test_thresholds_come_from_config() {
  FusionConfig c;
  c.minConf = 0.50f;
  FusionInput in;
  in.fomo = Fomo::PLASTIC;
  in.conf = 0.55f;
  in.objects = 1;
  TEST_ASSERT_EQUAL(Material::PLASTIC, fuse(in, c).finalClass);
  c.minConf = 0.60f;
  TEST_ASSERT_EQUAL(Material::UNKNOWN, fuse(in, c).finalClass);
}

void test_vision_only_comparison() {
  FusionConfig c;
  FusionInput in;
  in.fomo = Fomo::METAL;
  in.conf = 0.65f;
  in.objects = 1;
  in.inductiveMetal = false;
  TEST_ASSERT_EQUAL(Material::METAL, visionOnly(in, c));       // vision alone says metal
  TEST_ASSERT_EQUAL(Material::UNKNOWN, fuse(in, c).finalClass);  // fusion disagrees
  in.fomo = Fomo::PLASTIC;
  in.inductiveMetal = true;
  in.conf = 0.9f;
  TEST_ASSERT_EQUAL(Material::PLASTIC, visionOnly(in, c));
  TEST_ASSERT_EQUAL(Material::METAL, fuse(in, c).finalClass);
}

void test_label_mapping() {
  TEST_ASSERT_EQUAL(Fomo::PLASTIC, fomoFromLabel("plastic"));
  TEST_ASSERT_EQUAL(Fomo::PAPER, fomoFromLabel("Paper"));
  TEST_ASSERT_EQUAL(Fomo::METAL, fomoFromLabel("METAL"));
  TEST_ASSERT_EQUAL(Fomo::OTHER, fomoFromLabel("other"));
  TEST_ASSERT_EQUAL(Fomo::OTHER, fomoFromLabel("unknown"));  // label used by the current export
  TEST_ASSERT_EQUAL(Fomo::NONE, fomoFromLabel("none"));
  TEST_ASSERT_EQUAL(Fomo::NONE, fomoFromLabel(""));
  TEST_ASSERT_EQUAL(Fomo::NONE, fomoFromLabel(nullptr));
  Material m;
  TEST_ASSERT_TRUE(materialFromName("paper", m));
  TEST_ASSERT_EQUAL(Material::PAPER, m);
  TEST_ASSERT_FALSE(materialFromName("glass", m));
}

void test_compartments() {
  TEST_ASSERT_EQUAL(1, compartmentOf(Material::PLASTIC));
  TEST_ASSERT_EQUAL(2, compartmentOf(Material::PAPER));
  TEST_ASSERT_EQUAL(3, compartmentOf(Material::METAL));
  TEST_ASSERT_EQUAL(4, compartmentOf(Material::UNKNOWN));
  TEST_ASSERT_EQUAL(Material::METAL, materialOfCompartment(3));
  TEST_ASSERT_EQUAL(Material::UNKNOWN, materialOfCompartment(0));
}

void test_points_rules() {
  TEST_ASSERT_TRUE(countsForPoints(Material::PLASTIC, true));
  TEST_ASSERT_TRUE(countsForPoints(Material::METAL, true));
  TEST_ASSERT_FALSE(countsForPoints(Material::PAPER, true));
  TEST_ASSERT_FALSE(countsForPoints(Material::UNKNOWN, true));
  TEST_ASSERT_FALSE(countsForPoints(Material::PLASTIC, false));  // no student
}

void test_points_progress() {
  Progress p = pointsProgress(0);
  TEST_ASSERT_EQUAL_UINT32(0, p.points);
  TEST_ASSERT_EQUAL_UINT32(0, p.progress);
  p = pointsProgress(4);
  TEST_ASSERT_EQUAL_UINT32(0, p.points);
  TEST_ASSERT_EQUAL_UINT32(4, p.progress);
  p = pointsProgress(5);
  TEST_ASSERT_EQUAL_UINT32(1, p.points);
  TEST_ASSERT_EQUAL_UINT32(0, p.progress);
  p = pointsProgress(13);
  TEST_ASSERT_EQUAL_UINT32(2, p.points);
  TEST_ASSERT_EQUAL_UINT32(3, p.progress);
  p = pointsProgress(10, 0);  // guarded
  TEST_ASSERT_EQUAL_UINT32(10, p.points);
}

void test_fill_percent() {
  TEST_ASSERT_EQUAL(0, fillPercent(40.f, 40.f));
  TEST_ASSERT_EQUAL(25, fillPercent(40.f, 30.f));
  TEST_ASSERT_EQUAL(50, fillPercent(40.f, 20.f));
  TEST_ASSERT_EQUAL(75, fillPercent(40.f, 10.f));
  TEST_ASSERT_EQUAL(100, fillPercent(40.f, 0.f));
  TEST_ASSERT_EQUAL(0, fillPercent(40.f, 55.f));   // beyond floor -> clamp
  TEST_ASSERT_EQUAL(0, fillPercent(0.f, 10.f));    // bad config
  TEST_ASSERT_EQUAL(0, fillPercent(40.f, -1.f));   // timeout reading
}

void test_median() {
  const float a[] = {10.f, 50.f, 11.f, 12.f, 9.f};
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 11.f, medianOf(a, 5));
  const float b[] = {-1.f, 20.f, -1.f, 22.f, 21.f};  // timeouts ignored
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 21.f, medianOf(b, 5));
  const float c[] = {-1.f, -1.f};
  TEST_ASSERT_FLOAT_WITHIN(0.001f, -1.f, medianOf(c, 2));
  const float d[] = {4.f, 2.f};
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.f, medianOf(d, 2));
}

void test_echo_to_cm() {
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 17.15f, echoUsToCm(1000));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.f, echoUsToCm(0));
}

void test_fill_latch_full_and_clear_needs_unlock() {
  FillLatch l(85, 20);
  TEST_ASSERT_FALSE(l.update(84));
  TEST_ASSERT_FALSE(l.isFull());
  TEST_ASSERT_TRUE(l.update(85));
  TEST_ASSERT_TRUE(l.isFull());
  // emptied without an admin unlock: stays full
  TEST_ASSERT_FALSE(l.update(5));
  TEST_ASSERT_TRUE(l.isFull());
  // unlock but still >= 20 %: stays full
  l.onAdminUnlock();
  TEST_ASSERT_FALSE(l.update(30));
  TEST_ASSERT_TRUE(l.isFull());
  // reading < 20 % after the unlock: clears
  TEST_ASSERT_TRUE(l.update(19));
  TEST_ASSERT_FALSE(l.isFull());
}

void test_fill_latch_unlock_before_full_does_not_count() {
  FillLatch l(85, 20);
  l.onAdminUnlock();
  l.update(90);  // becomes full now; earlier unlock is forgotten
  TEST_ASSERT_FALSE(l.update(10));
  TEST_ASSERT_TRUE(l.isFull());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_row1_metal_agree);
  RUN_TEST(test_row2_inductive_overrides);
  RUN_TEST(test_row3_metal_not_confirmed);
  RUN_TEST(test_row4_confident_vision);
  RUN_TEST(test_row5_low_confidence);
  RUN_TEST(test_row6_other_or_none);
  RUN_TEST(test_row7_multiple_objects_rejected);
  RUN_TEST(test_thresholds_come_from_config);
  RUN_TEST(test_vision_only_comparison);
  RUN_TEST(test_label_mapping);
  RUN_TEST(test_compartments);
  RUN_TEST(test_points_rules);
  RUN_TEST(test_points_progress);
  RUN_TEST(test_fill_percent);
  RUN_TEST(test_median);
  RUN_TEST(test_echo_to_cm);
  RUN_TEST(test_fill_latch_full_and_clear_needs_unlock);
  RUN_TEST(test_fill_latch_unlock_before_full_does_not_count);
  return UNITY_END();
}
