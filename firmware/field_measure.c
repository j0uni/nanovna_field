// SPDX-License-Identifier: GPL-3.0-or-later
#include "field_measure.h"

#include <float.h>
#include <math.h>

// Band edges sit on samples 10 and 90. IARU Region 1 limits, except 60 m,
// which uses a 5.350-5.370 MHz window around the 5.3515-5.3665 MHz allocation.
// The order is storage order. The band menu has its own order.
const field_band_t field_bands[FIELD_BAND_COUNT] = {
  {"160 m",  1786250,  2375},
  {"80 m",   3462500,  3750},
  {"60 m",   5347500,   250},
  {"40 m",   6975000,  2500},
  {"30 m",  10093750,   625},
  {"20 m",  13956250,  4375},
  {"17 m",  18055500,  1250},
  {"15 m",  20943750,  5625},
  {"10 m",  27787500, 21250},
  {"6 m",   49750000, 25000},
  {"12 m",  24877500,  1250},   // appended, so earlier records keep their pages
  {"4 m",   69937500,  6250},   // 70.0-70.5 MHz, IARU Region 1; national limits are narrower
  {"2 m",  143750000, 25000},   // 144-146 MHz
  {"70 cm", 428750000, 125000}, // 430-440 MHz, measured on the third harmonic
};

static float magnitude2(const float v[2])
{
  return v[0] * v[0] + v[1] * v[1];
}

static float swr_from_power(float p)
{
  if (!(p < 1.0f))
    return NAN;
  float g = sqrtf(p);
  return (1.0f + g) / (1.0f - g);
}

float field_swr(const float gamma[2])
{
  return swr_from_power(magnitude2(gamma));
}

bool field_impedance(const float gamma[2], float *r, float *x)
{
  float p = magnitude2(gamma);
  float d = (1.0f - gamma[0]) * (1.0f - gamma[0]) + gamma[1] * gamma[1];
  // Near an open the division amplifies even float rounding error.
  if (!(p < 1.0f) || d <= FLT_EPSILON)
    return false;
  float scale = 50.0f / d;
  *r = (1.0f - p) * scale;
  *x = 2.0f * gamma[1] * scale;
  return true;
}

int field_swr_y(float swr)
{
  static const float ticks[] = {1.0f, 1.2f, 1.5f, 2.0f, 3.0f, 5.0f, 10.0f};
  if (!isfinite(swr) || swr < 1.0f)
    return -1;
  for (int i = 0; i < 6; i++) {
    if (swr <= ticks[i + 1]) {
      float t = (swr - ticks[i]) / (ticks[i + 1] - ticks[i]);
      return 90 - i * 15 - (int)(15.0f * t + 0.5f);
    }
  }
  return 0;
}

// Provisional repeatability gate. Validate on hardware.
static float tolerance(float swr)
{
  float relative = 0.03f * swr;
  return relative > 0.05f ? relative : 0.05f;
}

bool field_analyze(const float samples[][2], int first, int last, field_summary_t *out)
{
  *out = (field_summary_t){0};
  if (first < 0 || last >= FIELD_POINTS || first > last)
    return false;

  // SWR is monotonic in |S11|^2. Only take square roots at the minima.
  float in = 1.0f, margin = 1.0f;
  int best = first, outside = -1;
  for (int i = 0; i < FIELD_POINTS; i++) {
    float p = magnitude2(samples[i]);
    if (!(p < 1.0f))
      return false;
    if (i >= first && i <= last) {
      if (p < in) {
        best = i;
        in = p;
      }
    } else if (p < margin) {
      outside = i;
      margin = p;
    } else if (p == margin && outside < first && i > last) {
      outside = -1; // equal minima in both margins give no unique direction
    }
  }

  out->min_index = (uint8_t)best;
  out->min_swr = swr_from_power(in);
  if (outside >= 0 && margin < in) {
    float swr = swr_from_power(margin);
    if (out->min_swr - swr > tolerance(out->min_swr)) {
      out->edge = outside < first ? -1 : 1;
      out->edge_index = (uint8_t)outside;
      out->edge_swr = swr;
      out->widen = outside == 0 || outside == FIELD_POINTS - 1;
    }
  }
  return true;
}

static bool consistent_value(float a, float b, float c)
{
  // Order the three observations. The spread test must not depend on
  // whether the newest trace happens to have the largest value.
  if (a > b) {
    float t = a;
    a = b;
    b = t;
  }
  if (c < a)
    return b - c <= tolerance(a);
  if (c > b)
    return c - a <= tolerance(b);
  return b - a <= tolerance(c);
}

static bool same_feature(const field_summary_t *a, const field_summary_t *b)
{
  int di = a->min_index - b->min_index;
  int de = a->edge_index - b->edge_index;
  return a->edge == b->edge && a->widen == b->widen &&
         di >= -2 && di <= 2 && de >= -2 && de <= 2;
}

bool field_edge_stable(field_edge_history_t *history, const field_summary_t *frame)
{
  field_summary_t *prev = history->previous;
  bool stable = frame->edge && same_feature(frame, &prev[0]) &&
                same_feature(frame, &prev[1]) && same_feature(&prev[0], &prev[1]) &&
                consistent_value(frame->min_swr, prev[0].min_swr, prev[1].min_swr) &&
                consistent_value(frame->edge_swr, prev[0].edge_swr, prev[1].edge_swr);
  prev[1] = prev[0];
  prev[0] = *frame;
  return stable;
}

bool field_best(const float samples[][2], int first, int last, float *swr, int *index)
{
  float least = 1.0f;
  int at = -1;
  for (int i = first; i <= last && i < FIELD_POINTS; i++) {
    float p = magnitude2(samples[i]);
    if (p < least) {
      least = p;
      at = i;
    }
  }
  if (at < 0)
    return false;
  *swr = field_swr(samples[at]);
  *index = at;
  return *swr >= 1.0f;
}

int field_tuner_class(float swr, float limit)
{
  return swr <= limit ? FIELD_TUNED : swr <= 3.0f ? FIELD_RIG_TUNER :
         swr <= 10.0f ? FIELD_EXT_TUNER : FIELD_NO_MATCH;
}
