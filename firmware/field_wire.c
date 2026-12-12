// SPDX-License-Identifier: GPL-3.0-or-later
#include "field_wire.h"

#include <math.h>

// 468 ft MHz in cm Hz. A plausibility check, not an antenna model.
#define HALF_WAVE UINT64_C(14264640000)

static uint32_t distance_hz(uint32_t a, uint32_t b) {
  return a < b ? b - a : a - b;
}

static float median(float a, float b, float c, float *spread) {
  if (a > b) { float t = a; a = b; b = t; }
  if (b > c) { float t = b; b = c; c = t; }
  if (spread) *spread = c - (a < b ? a : b);
  return a < b ? b : a;
}

static field_wire_status_t qualify(const field_wire_request_t *q,
                                   const field_wire_sweep_t s[3],
                                   field_wire_result_t *b) {
  if (!q || !s || q->profile < WIRE_DIPOLE || q->profile > WIRE_RANDOM ||
      q->length_cm < 10 || q->length_cm > 9999 || !q->target_hz ||
      !q->step_hz || q->step_hz > UINT32_MAX / 100u)
    return WIRE_INVALID;
  if (!q->exact_grid || !q->verified_cal) return WIRE_CHECK_CAL;
  if (!q->plane_confirmed || !q->setup_confirmed) return WIRE_CHECK_SETUP;
  if (!q->target_in_band) return WIRE_OUTSIDE_BAND;

  uint32_t f[3] = {0};
  for (unsigned i = 0; i < 3; ++i) {
    if (s[i].generation != q->generation) return WIRE_STALE;
    if (!isfinite(s[i].swr) || s[i].swr < 1.0f ||
        !isfinite(s[i].r) || s[i].r <= 0.0f || !isfinite(s[i].x))
      return WIRE_INVALID;
    if (q->profile == WIRE_RANDOM) continue;
    if (!s[i].feature_id || s[i].feature_id != s[0].feature_id || !s[i].feature_hz ||
        distance_hz(s[i].feature_hz, q->target_hz) > 100u * q->step_hz)
      return WIRE_FEATURE_AMBIGUOUS;
    // Insertion sort preserves integer-Hz precision above 16 MHz.
    unsigned j = i;
    while (j && f[j - 1] > s[i].feature_hz) {
      f[j] = f[j - 1];
      --j;
    }
    f[j] = s[i].feature_hz;
  }

  float spread;
  float swr = median(s[0].swr, s[1].swr, s[2].swr, &spread);
  if ((spread > 0.05f && spread > 0.03f * swr) || f[2] - f[0] > 2u * q->step_hz)
    return WIRE_UNSTABLE;

  b->profile = q->profile;
  b->generation = q->generation;
  b->length_cm = q->length_cm;
  b->target_hz = q->target_hz;
  b->step_hz = q->step_hz;
  b->swr = swr;
  b->r = median(s[0].r, s[1].r, s[2].r, 0);
  b->x = median(s[0].x, s[1].x, s[2].x, 0);
  b->feature_hz = f[1];
  b->spread_hz = f[2] - f[0];
  b->feature_id = q->profile == WIRE_RANDOM ? 0 : s[0].feature_id;
  return WIRE_TRIAL;
}

static field_wire_status_t random_wire(field_wire_result_t *b) {
  float ratio = (float)b->length_cm * b->target_hz / (float)HALF_WAVE;
  b->half_waves = ratio < 1.0f ? 1u : (uint16_t)(ratio + 0.5f);
  b->candidate_hz = b->half_waves * (float)HALF_WAVE / b->length_cm;
  return fabsf(b->candidate_hz - b->target_hz) <= 0.05f * b->target_hz
         ? WIRE_CHECK_HIGH_Z : WIRE_CHECK_TUNER;
}

static field_wire_status_t trial(field_wire_result_t *b, const field_wire_result_t *a,
                                 bool other_bands_ok) {
  const uint32_t target = b->target_hz, feature = b->feature_hz;
  const uint32_t error = distance_hz(feature, target);
  const uint32_t resolution = 2u * b->step_hz;
  const uint64_t product = (uint64_t)feature * b->length_cm;
  if (product < HALF_WAVE * 85 / 100 || product > HALF_WAVE * 115 / 100)
    return WIRE_CHECK_FUNDAMENTAL;

  // Initial sensitivity is T/L in Hz/cm. For B use observed |dF|/|dL|.
  uint32_t hz = target, cm = b->length_cm;
  if (a) {
    if (a->status != WIRE_TRIAL || !a->trial_cm || a->generation != b->generation ||
        a->profile != b->profile || a->target_hz != target || a->step_hz != b->step_hz ||
        a->feature_id != b->feature_id || !a->feature_hz || !isfinite(a->swr) ||
        a->swr < 1.0f || a->spread_hz > resolution || a->length_cm < 10 ||
        a->length_cm > 9999)
      return WIRE_STALE;
    if (error <= resolution)
      return b->swr > a->swr + 0.10f ? WIRE_NO_IMPROVEMENT : WIRE_NEAR_TARGET;

    hz = distance_hz(feature, a->feature_hz);
    int delta = (int)b->length_cm - (int)a->length_cm;
    cm = (uint32_t)(delta < 0 ? -delta : delta);
    if (!cm || hz < resolution || hz <= a->spread_hz + b->spread_hz)
      return WIRE_UNRESOLVED;
    if ((delta > 0) != (a->trial_cm > 0) || (delta > 0) == (feature > a->feature_hz))
      return WIRE_WRONG_DIRECTION;

    // Reject a geometry change over 3% or normalized slope outside 0.25..2.
    uint64_t observed = (uint64_t)hz * a->length_cm;
    uint64_t expected = (uint64_t)a->feature_hz * cm;
    if (100u * cm > 3u * a->length_cm || 4u * observed < expected || observed > 2u * expected)
      return WIRE_CHECK_GEOMETRY;
    if (error >= distance_hz(a->feature_hz, target) || b->swr > a->swr + 0.10f)
      return WIRE_NO_IMPROVEMENT;
    if (b->profile == WIRE_EFHW && !other_bands_ok) return WIRE_RECHECK_BANDS;
  } else if (error <= resolution) {
    return WIRE_NEAR_TARGET;
  }

  // Dipole: half the correction split over two legs. EFHW: one quarter
  // on one end. Both give |error| * cm / (4 * hz) per end. Integer math
  // avoids a float rounding a sub-centimetre correction up to a trial.
  unsigned ends = b->profile == WIRE_DIPOLE ? 2u : 1u;
  unsigned amount = b->length_cm / (100u * ends);
  const uint64_t numerator = (uint64_t)error * cm;
  const uint64_t divisor = (uint64_t)hz * 4u;
  // At most 99 iterations. Avoid linking a 64-bit division helper on M0.
  while (amount && amount * divisor > numerator) --amount;
  if (!amount) return WIRE_BELOW_RESOLUTION;
  b->ends = (uint8_t)ends;
  b->trial_cm = (int16_t)(feature > target ? (int)amount : -(int)amount);
  b->learned = a != 0;
  return WIRE_TRIAL;
}

field_wire_result_t field_wire_evaluate(const field_wire_request_t *q,
                                       const field_wire_sweep_t sweeps[3],
                                       const field_wire_result_t *previous) {
  field_wire_result_t b = {0};
  b.status = qualify(q, sweeps, &b);
  if (b.status == WIRE_TRIAL)
    b.status = b.profile == WIRE_RANDOM ? random_wire(&b) : trial(&b, previous, q->other_bands_ok);
  return b;
}
