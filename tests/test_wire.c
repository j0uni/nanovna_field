// SPDX-License-Identifier: GPL-3.0-or-later
// cc -std=c11 -Ifirmware firmware/field_wire.c tests/test_wire.c -lm -o /tmp/test_wire
#include "field_wire.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static field_wire_request_t q;
static field_wire_sweep_t s[3];

static void capture(uint32_t feature, float swr) {
  for (int i = 0; i < 3; ++i) {
    s[i] = (field_wire_sweep_t){
      .generation = q.generation, .feature_hz = feature, .feature_id = 1,
      .swr = swr, .r = 46.0f, .x = -47.7f
    };
  }
}

static void reset(void) {
  q = (field_wire_request_t){
    .generation = 12, .target_hz = 14175000, .step_hz = 4375,
    .length_cm = 1006, .profile = WIRE_DIPOLE,
    .exact_grid = true, .verified_cal = true, .plane_confirmed = true,
    .setup_confirmed = true, .target_in_band = true
  };
  capture(14253750, 2.61f);
}

static void stop(field_wire_status_t reason, const field_wire_result_t *a) {
  field_wire_result_t b = field_wire_evaluate(&q, s, a);
  assert(b.status == reason);
  assert(!b.trial_cm && !b.ends && !b.learned);
}

static void qualification(void) {
  reset();
  assert(field_wire_evaluate(NULL, s, NULL).status == WIRE_INVALID);
  assert(field_wire_evaluate(&q, NULL, NULL).status == WIRE_INVALID);
  q.exact_grid = false;
  stop(WIRE_CHECK_CAL, NULL);
  reset();
  q.verified_cal = false;
  stop(WIRE_CHECK_CAL, NULL);
  reset();
  q.plane_confirmed = false;
  stop(WIRE_CHECK_SETUP, NULL);
  reset();
  q.setup_confirmed = false;
  stop(WIRE_CHECK_SETUP, NULL);
  reset();
  q.target_in_band = false;
  stop(WIRE_OUTSIDE_BAND, NULL);
  reset();
  q.length_cm = 0;
  stop(WIRE_INVALID, NULL);
  q.length_cm = 10000;
  stop(WIRE_INVALID, NULL);
  reset();
  q.target_hz = 0;
  stop(WIRE_INVALID, NULL);
  reset();
  q.step_hz = UINT32_MAX;
  stop(WIRE_INVALID, NULL);
  reset();
  q.profile = 0;
  stop(WIRE_INVALID, NULL);
  reset();
  s[2].generation++;
  stop(WIRE_STALE, NULL);
  reset();
  s[1].feature_id = 0;
  stop(WIRE_FEATURE_AMBIGUOUS, NULL);
  s[1].feature_id = 2;
  stop(WIRE_FEATURE_AMBIGUOUS, NULL);
  reset();
  s[0].swr = NAN;
  stop(WIRE_INVALID, NULL);
  s[0].swr = INFINITY;
  stop(WIRE_INVALID, NULL);
  s[0].swr = 0.99f;
  stop(WIRE_INVALID, NULL);
  reset();
  s[1].x = -INFINITY;
  stop(WIRE_INVALID, NULL);
  reset();
  s[2].r = NAN;
  stop(WIRE_INVALID, NULL);
  reset();
  s[1].feature_hz += 2 * q.step_hz + 1;
  stop(WIRE_UNSTABLE, NULL);
  reset();
  s[0].swr += 0.08f;
  stop(WIRE_UNSTABLE, NULL);

  // The median, not the latest sample, controls the result.
  reset();
  s[0].feature_hz += q.step_hz;
  s[2].feature_hz -= q.step_hz;
  s[0].swr -= 0.02f;
  s[2].swr += 0.04f;
  s[1].r = 47.0f;
  s[2].r = 45.0f;
  s[0].x = -47.9f;
  s[1].x = -47.5f;
  field_wire_result_t a = field_wire_evaluate(&q, s, NULL);
  assert(a.status == WIRE_TRIAL && a.feature_hz == 14253750);
  assert(a.spread_hz == 8750 && a.swr == 2.61f && a.r == 46.0f && a.x == -47.7f);
  q.length_cm += 2;
  for (int i = 0; i < 3; ++i) s[i].feature_hz -= 3 * q.step_hz;
  stop(WIRE_UNRESOLVED, &a); // A and B have overlapping repeatability limits.
}

static void dipole(void) {
  reset();
  field_wire_result_t a = field_wire_evaluate(&q, s, NULL);
  assert(a.status == WIRE_TRIAL && !a.learned && a.trial_cm == 1 && a.ends == 2);
  q.length_cm = 1008;
  capture(14227500, 1.93f);
  field_wire_result_t b = field_wire_evaluate(&q, s, &a);
  assert(b.status == WIRE_TRIAL && b.learned && b.trial_cm == 1 && b.ends == 2);

  q.length_cm = 1006;
  stop(WIRE_UNRESOLVED, &a);
  q.length_cm = 1004;
  stop(WIRE_WRONG_DIRECTION, &a);
  q.length_cm = 1008;
  capture(14253750, 2.61f);
  stop(WIRE_UNRESOLVED, &a);
  capture(14266875, 2.95f);
  stop(WIRE_WRONG_DIRECTION, &a);
  capture(14227500, 2.9f);
  stop(WIRE_NO_IMPROVEMENT, &a);
  capture(14175000, 2.9f);
  stop(WIRE_NO_IMPROVEMENT, &a);
  capture(14175000, 1.09f);
  stop(WIRE_NEAR_TARGET, &a);
  capture(14227500, 1.93f);
  q.length_cm = 1040;
  stop(WIRE_CHECK_GEOMETRY, &a);
  q.length_cm = 1020;
  stop(WIRE_CHECK_GEOMETRY, &a);
  q.length_cm = 1008;
  q.generation++;
  capture(14227500, 1.93f);
  stop(WIRE_STALE, &a);
  reset();
  q.target_hz += q.step_hz;
  stop(WIRE_STALE, &a);
  reset();
  capture(14096250, 2.61f);
  a = field_wire_evaluate(&q, s, NULL);
  assert(a.status == WIRE_TRIAL && a.trial_cm == -1 && a.ends == 2);
  capture(q.target_hz + 2 * q.step_hz, 1.08f);
  stop(WIRE_NEAR_TARGET, NULL);
  capture(q.target_hz + 3 * q.step_hz, 1.11f);
  stop(WIRE_BELOW_RESOLUTION, NULL);

  // Large correction limited to 1% total, split across the two ends.
  q.step_hz = 20000;
  capture(15200000, 4.0f);
  a = field_wire_evaluate(&q, s, NULL);
  assert(a.status == WIRE_TRIAL && a.trial_cm == 5 && a.ends == 2);
}

static void efhw(void) {
  reset();
  q.profile = WIRE_EFHW;
  q.length_cm = 2010;
  stop(WIRE_CHECK_FUNDAMENTAL, NULL);
  q.target_hz = 7100000;
  q.step_hz = 2500;
  capture(7055000, 2.75f);
  field_wire_result_t a = field_wire_evaluate(&q, s, NULL);
  assert(a.status == WIRE_TRIAL && a.trial_cm == -3 && a.ends == 1);
  q.length_cm -= 3;
  capture(7065000, 2.3f);
  stop(WIRE_RECHECK_BANDS, &a);
  q.other_bands_ok = true;
  field_wire_result_t b = field_wire_evaluate(&q, s, &a);
  assert(b.status == WIRE_TRIAL && b.learned && b.trial_cm == -2 && b.ends == 1);
}

static void random_wire(void) {
  reset();
  q.profile = WIRE_RANDOM;
  capture(0, 3.0f);
  for (int i = 0; i < 3; ++i) s[i].feature_id = 0;
  for (q.length_cm = 10; q.length_cm <= 9999; ++q.length_cm) {
    field_wire_result_t b = field_wire_evaluate(&q, s, NULL);
    assert(b.status == WIRE_CHECK_HIGH_Z || b.status == WIRE_CHECK_TUNER);
    assert(!b.trial_cm && !b.ends && !b.learned);
  }
  q.length_cm = 2012;
  field_wire_result_t b = field_wire_evaluate(&q, s, NULL);
  assert(b.status == WIRE_CHECK_HIGH_Z && b.half_waves == 2);
  assert(fabsf(b.candidate_hz - 14179563.0f) <= 2.0f);
  q.length_cm = 1280;
  stop(WIRE_CHECK_TUNER, NULL);
}

int main(void) {
  qualification();
  dipole();
  efhw();
  random_wire();
  puts("PASS wire trials, qualification, A/B learning and random-wire diagnostics");
  return 0;
}
