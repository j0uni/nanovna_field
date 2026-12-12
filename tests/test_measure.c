// SPDX-License-Identifier: GPL-3.0-or-later
#include "field_measure.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void check_bands(void)
{
  static const uint32_t edges[14][4] = {
    {1786250,   1810000,   2000000,   2023750},
    {3462500,   3500000,   3800000,   3837500},
    {5347500,   5350000,   5370000,   5372500},
    {6975000,   7000000,   7200000,   7225000},
    {10093750,  10100000,  10150000,  10156250},
    {13956250,  14000000,  14350000,  14393750},
    {18055500,  18068000,  18168000,  18180500},
    {20943750,  21000000,  21450000,  21506250},
    {27787500,  28000000,  29700000,  29912500},
    {49750000,  50000000,  52000000,  52250000},
    {24877500,  24890000,  24990000,  25002500},
    {69937500,  70000000,  70500000,  70562500},
    {143750000, 144000000, 146000000, 146250000},
    {428750000, 430000000, 440000000, 441250000}
  };
  static const int points[] = {0, 10, 90, 100};
  assert(FIELD_POINTS == 101 && FIELD_BAND_COUNT == 14);
  for (int i = 0; i < FIELD_BAND_COUNT; i++) {
    for (int j = 0; j < 4; j++)
      assert(field_bands[i].start_hz + points[j] * field_bands[i].step_hz == edges[i][j]);
  }
  assert(strcmp(field_bands[5].label, "20 m") == 0);
}

static void check_conversion(void)
{
  // Independent double precision reference from known series loads.
  for (int r = 10; r <= 300; r += 10) {
    for (int x = -200; x <= 200; x += 10) {
      double d = (r + 50) * (r + 50) + x * x;
      float v[] = {(float)((r*r + x*x - 2500) / d), (float)(100.0*x / d)};
      float rr, xx;
      assert(field_impedance(v, &rr, &xx));
      assert(fabsf(rr - r) < 0.001f && fabsf(xx - x) < 0.001f);
      double rho = sqrt(((r - 50) * (r - 50) + x * x) / d);
      double swr = (1 + rho) / (1 - rho);
      assert(fabs(field_swr(v) - swr) < 0.00001 * swr);
    }
  }

  const float invalid[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0.9f, 0.8f},
                               {NAN, 0}, {0, INFINITY}, {INFINITY, NAN}};
  float r = 0, x = 0;
  for (size_t i = 0; i < sizeof invalid / sizeof *invalid; i++) {
    assert(isnan(field_swr(invalid[i])));
    assert(!field_impedance(invalid[i], &r, &x));
  }
  const float almost_open[] = {0.99999f, 0};
  assert(!field_impedance(almost_open, &r, &x));
  assert(field_swr(almost_open) > 10);
}

static void check_y(void)
{
  const float ticks[] = {1, 1.2f, 1.5f, 2, 3, 5, 10};
  for (int i = 0; i < 7; i++)
    assert(field_swr_y(ticks[i]) == 90 - i * 15);
  assert(field_swr_y(1.6f) == 57);
  assert(field_swr_y(6.0f) == 12);
  assert(field_swr_y(11.0f) == 0);
  assert(field_swr_y(0.99f) == -1);
  assert(field_swr_y(NAN) == -1);
  assert(field_swr_y(INFINITY) == -1);
  for (int i = 100; i < 1000; i++)
    assert(field_swr_y(i/100.0f) >= field_swr_y((i+1)/100.0f));
}

static float s11[FIELD_POINTS][2];
static void set_swr(int i, float swr)
{
  s11[i][0] = (swr - 1) / (swr + 1);
}

static void check_sweep(void)
{
  field_summary_t frame;
  for (int i = 0; i < FIELD_POINTS; i++)
    set_swr(i, 3.0f);
  set_swr(10, 2.0f);
  set_swr(90, 2.0f);
  assert(field_analyze(s11, 10, 90, &frame));
  assert(frame.min_index == 10 && frame.edge == 0);
  set_swr(10, 2.5f);
  set_swr(91, 1.945f); // within 3% of in-band minimum
  assert(field_analyze(s11, 10, 90, &frame));
  assert(frame.min_index == 90 && frame.edge == 0);
  set_swr(91, 1.9f);
  assert(field_analyze(s11, 10, 90, &frame));
  assert(frame.min_index == 90 && fabsf(frame.min_swr - 2) < 1e-5f);
  assert(frame.edge == 1 && frame.edge_index == 91 && !frame.widen);
  assert(field_analyze(s11, 0, 100, &frame));
  assert(frame.min_index == 91 && frame.edge == 0);
  set_swr(9, 1.9f);
  assert(field_analyze(s11, 10, 90, &frame) && frame.edge == 0);
  set_swr(0, 1.1f);
  assert(field_analyze(s11, 10, 90, &frame));
  assert(frame.edge == -1 && frame.edge_index == 0 && frame.widen);
  set_swr(100, 1.0f);
  assert(field_analyze(s11, 10, 90, &frame));
  assert(frame.edge == 1 && frame.edge_index == 100 && frame.widen);
  s11[0][1] = NAN;  // even a guard gap prevents the complete-sweep verdict
  assert(!field_analyze(s11, 10, 90, &frame));
  assert(frame.edge == 0 && !frame.widen);
  s11[0][1] = 0;
  assert(!field_analyze(s11, -1, 90, &frame));
  assert(!field_analyze(s11, 10, 101, &frame));
  assert(!field_analyze(s11, 90, 10, &frame));
}

static void check_history(void)
{
  for (int i = 0; i < FIELD_POINTS; i++)
    set_swr(i, 3.0f);
  set_swr(90, 2.0f);
  set_swr(97, 1.0f);
  field_edge_history_t h = {0};
  field_summary_t frame;
  assert(field_analyze(s11, 10, 90, &frame));
  assert(!field_edge_stable(&h, &frame));
  assert(!field_edge_stable(&h, &frame));
  assert(field_edge_stable(&h, &frame));
  // Spread 0.061 exceeds 3% of the median (2.0) even if latest is higher.
  frame.min_swr = 2.061f;
  assert(!field_edge_stable(&h, &frame));
  frame.min_swr = 2.0f;
  assert(!field_edge_stable(&h, &frame));
  assert(!field_edge_stable(&h, &frame));
  assert(field_edge_stable(&h, &frame));
  frame.min_index -= 2;
  assert(field_edge_stable(&h, &frame));
  frame.min_index--;
  assert(!field_edge_stable(&h, &frame));
  frame.edge_swr += 0.08f;
  assert(!field_edge_stable(&h, &frame));
  frame.edge = 0;
  assert(!field_edge_stable(&h, &frame));
  assert(field_analyze(s11, 10, 90, &frame));
  assert(!field_edge_stable(&h, &frame));
  assert(!field_edge_stable(&h, &frame));
  assert(field_edge_stable(&h, &frame));
}

static void check_scan(void)
{
  float s11[FIELD_POINTS][2], swr;
  int at;
  for (int i = 0; i < FIELD_POINTS; i++) {
    s11[i][0] = 0.5f;
    s11[i][1] = 0;
  }
  s11[5][0] = 0.1f;   // better, but outside the band
  s11[40][0] = 0.2f;
  s11[60][0] = 1.5f;  // invalid samples are skipped
  assert(field_best(s11, 10, 90, &swr, &at) && at == 40 && fabsf(swr - 1.5f) < 1e-4f);
  for (int i = 0; i < FIELD_POINTS; i++)
    s11[i][0] = 1.0f;
  assert(!field_best(s11, 10, 90, &swr, &at));
  assert(field_tuner_class(1.5f, 1.5f) == FIELD_TUNED && field_tuner_class(1.6f, 1.5f) == FIELD_RIG_TUNER);
  assert(field_tuner_class(2.0f, 2.0f) == FIELD_TUNED && field_tuner_class(3.0f, 2.0f) == FIELD_RIG_TUNER);
  assert(field_tuner_class(3.1f, 2.0f) == FIELD_EXT_TUNER && field_tuner_class(10.0f, 2.0f) == FIELD_EXT_TUNER);
  assert(field_tuner_class(10.1f, 2.0f) == FIELD_NO_MATCH);
}

int main(void)
{
  check_scan();
  check_bands();
  check_conversion();
  check_y();
  check_sweep();
  check_history();
  puts("PASS: HAM grids, S11, impedance, cursor scale, margins and sweep stability");
  return 0;
}
