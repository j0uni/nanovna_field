// SPDX-License-Identifier: GPL-3.0-or-later
#include "field_measure.h"

#include <float.h>
#include <math.h>
#include <stddef.h>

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

const field_band_t field_uhf[FIELD_UHF_RANGES-1] = {
  {"Sat",   434625000,   37500}, // 435-438 MHz, amateur satellites
  {"Sonde", 399250000,   75000}, // 400-406 MHz, radiosondes (allocation 400.15-406)
  {"UHF",   390000000, 1000000}, // 400-480 MHz, balloons and satellites on one antenna
};

const field_band_t field_cable_grid = {"Cable", 1000000, 1000000};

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

void field_turn(float turns, float *c, float *s)
{
  int q = (int)(turns*4 + (turns < 0 ? -0.5f : 0.5f));   // nearest quarter turn
  float x = (turns - q*0.25f) * 6.2831853f, z = x*x;     // within an eighth turn of it
  float sn = x * (1 + z*(-1.0f/6 + z*(1.0f/120 - z*(1.0f/5040))));
  float cs = 1 + z*(-0.5f + z*(1.0f/24 + z*(-1.0f/720 + z*(1.0f/40320))));
  *c = q & 1 ? sn : cs;
  *s = q & 1 ? cs : sn;
  if ((q+1) & 2) *c = -*c;
  if (q & 2) *s = -*s;
}

float field_cable_cm(int vf)
{
  // c / 2 / 101 MHz = 148.412 cm
  return 1.48412f * vf;
}

bool field_cable_window(const float samples[][2], int16_t wave[][2])
{
  for (int i = 0; i < FIELD_POINTS; i++) {
    float w, unused;
    field_turn((i + 1) * (1.0f / 102), &w, &unused);
    w = 8192.0f * (1.0f - w);
    for (int k = 0; k < 2; k++) {
      if (!(fabsf(samples[i][k]) < 1.99f))
        return false;
      wave[i][k] = (int16_t)(samples[i][k] * w);
    }
  }
  return true;
}

// Integer inner loop: the core has a fast multiplier and no FPU.
float field_cable_at(const int16_t wave[][2], float bin, float *phase)
{
  enum { HALF = 1 << 13 };
  float fc, fs;
  field_turn(bin * (1.0f / 101), &fc, &fs);
  int32_t c = (int32_t)(fc * 32768.0f), s = (int32_t)(fs * 32768.0f);
  int32_t u = c >> 1, v = s >> 1, re = 0, im = 0;   // Q14 rotation, starting at 1 MHz
  for (int i = 0; i < FIELD_POINTS; i++) {
    int32_t x = wave[i][0], y = wave[i][1];
    re += (x*u - y*v + HALF) >> 14;
    im += (x*v + y*u + HALF) >> 14;
    int32_t t = (u*c - v*s + HALF*2) >> 15;
    v = (u*s + v*c + HALF*2) >> 15;
    u = t;
  }
  float x = re * (1.0f / (51 * 16384)), y = im * (1.0f / (51 * 16384));  // the window sums to 51
  float m = sqrtf(x*x + y*y);
  if (phase)
    *phase = m > 0 ? x / m : 0;
  return m;
}

// Centre a parabola on the peak. The peak is symmetric, so a few steps settle it.
static float cable_peak(const int16_t wave[][2], float b)
{
  for (int n = 0; n < 4; n++) {
    float l = field_cable_at(wave, b - 0.5f, NULL), m = field_cable_at(wave, b, NULL);
    float r = field_cable_at(wave, b + 0.5f, NULL), d = 2*m - l - r;
    if (d <= 0)
      break;
    float step = (r - l) / (4*d);
    b += step > 0.5f ? 0.5f : step < -0.5f ? -0.5f : step;
  }
  return b > 0 ? b : 0;
}

// Thresholds are provisional. The window's own sidelobes stay below 3 %.
void field_cable_find(const int16_t wave[][2], int16_t *scratch, field_cable_t *out)
{
  int top = 0;
  float phase;
  for (int i = 0; i <= FIELD_CABLE_BINS; i++) {
    scratch[i] = (int16_t)(field_cable_at(wave, i, NULL) * 10000.0f);
    if (scratch[i] > scratch[top])
      top = i;
  }
  *out = (field_cable_t){.fault = -1, .kind = FIELD_CABLE_WEAK};
  if (scratch[top] < 500)
    return;
  out->end = cable_peak(wave, top);
  out->level = field_cable_at(wave, out->end, &phase);
  out->kind = phase > 0.5f ? FIELD_CABLE_OPEN : phase < -0.5f ? FIELD_CABLE_SHORT : FIELD_CABLE_PARTIAL;
  // The first clear peak before the strongest one, outside its main lobe.
  for (int i = 1; i <= top - 3; i++)
    if (scratch[i] >= 500 && scratch[i] > scratch[top] / 10 &&
        scratch[i] > scratch[i-1] && scratch[i] >= scratch[i+1]) {
      out->fault = cable_peak(wave, i);
      return;
    }
}

void field_between(const float series[][2], int first, int i, float out[2])
{
  int j = first + i / FIELD_FINE;
  j = j < 1 ? 1 : j > FIELD_POINTS-3 ? FIELD_POINTS-3 : j;
  float t = first - j + i * (1.0f / FIELD_FINE);
  // Lagrange weights for the nodes at -1, 0, 1 and 2.
  float a = t + 1, b = t - 1, c = t - 2;
  const float w[4] = {-t*b*c / 6, a*b*c / 2, -a*t*c / 2, a*t*b / 6};
  out[0] = out[1] = 0;
  for (int n = 0; n < 4; n++)
    for (int k = 0; k < 2; k++)
      out[k] += w[n] * series[j-1+n][k];
}
