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

static void check_ranges(void)
{
  static const uint32_t edges[FIELD_UHF_RANGES-1][2] = {
    {435000000, 438000000}, {400000000, 406000000}, {400000000, 480000000}
  };
  for (int i = 0; i < FIELD_UHF_RANGES-1; i++)
    for (int j = 0; j < 2; j++)
      assert(field_uhf[i].start_hz + (j ? 90 : 10) * field_uhf[i].step_hz == edges[i][j]);
  assert(strcmp(field_bands[FIELD_UHF].label, "70 cm") == 0);
  assert(field_cable_grid.start_hz == 1000000 && field_cable_grid.step_hz == 1000000);
}

// A 50 ohm cable measured on the cable grid. One-way loss grows with the root
// of frequency and brings its own phase, as skin effect does.
static float line[FIELD_POINTS][2];
static void add_reflection(double cm, double vf, double rho, double db100)
{
  for (int i = 0; i < FIELD_POINTS; i++) {
    double f = field_cable_grid.start_hz + (double)i * field_cable_grid.step_hz;
    double np = 2 * db100 / 8.685889638 * cm / 10000 * sqrt(f / 1e8);
    double ph = -2 * M_PI * f * 2 * cm / (vf * 29979245800.0) - np;
    line[i][0] += rho * exp(-np) * cos(ph);
    line[i][1] += rho * exp(-np) * sin(ph);
  }
}

static field_cable_t cable(void)
{
  static int16_t wave[FIELD_POINTS][2], scratch[FIELD_POINTS];
  field_cable_t c;
  assert(field_cable_window(line, wave));
  field_cable_find(wave, scratch, &c);
  memset(line, 0, sizeof line);
  return c;
}

static void check_cable(void)
{
  for (int i = -900; i <= 900; i++) {
    float c, s;
    field_turn(i / 300.0f, &c, &s);
    assert(fabs(c - cos(2*M_PI*i/300)) < 3e-6 && fabs(s - sin(2*M_PI*i/300)) < 3e-6);
  }
  // Lossless lengths to the centimetre, both ends, three velocity factors.
  static const int vfs[] = {66, 85, 50};
  double worst = 0;
  for (int v = 0; v < 3; v++)
    for (int cm = 0; cm <= 7000; cm += cm < 300 ? 7 : 331)
      for (int k = -1; k <= 1; k += 2) {
        add_reflection(cm, vfs[v] * 0.01, k, 0);
        field_cable_t c = cable();
        double e = fabs(c.end * field_cable_cm(vfs[v]) - cm);
        if (e > worst) worst = e;
        assert(e < 1 && c.fault < 0 && c.level > 0.99f);
        assert(c.kind == (k > 0 ? FIELD_CABLE_OPEN : FIELD_CABLE_SHORT));
      }
  printf("cable: lossless error at most %.2f cm\n", worst);
  // RG-58 like loss, 16 dB per 100 m at 100 MHz.
  static const int lengths[] = {50, 500, 1500, 3000, 5000};
  for (int i = 0; i < 5; i++) {
    add_reflection(lengths[i], 0.66, 1, 16);
    field_cable_t c = cable();
    double cm = c.end * field_cable_cm(66);
    printf("cable: %d cm of lossy cable reads %.1f cm, %.0f %% back\n", lengths[i], cm, c.level * 100);
    assert(fabs(cm - lengths[i]) < 1 + 0.01 * lengths[i]);
    assert(c.kind == FIELD_CABLE_OPEN && c.fault < 0);
  }
  // Partial damage at 8 m on a 25 m cable, and its own echo from 16 m.
  add_reflection(800, 0.66, 0.25, 5);
  add_reflection(2500, 0.66, 0.93, 5);
  add_reflection(1600, 0.66, -0.01, 5);
  field_cable_t c = cable();
  assert(fabs(c.fault * field_cable_cm(66) - 800) < 12);
  assert(fabs(c.end * field_cable_cm(66) - 2500) < 25);
  // A connector that reflects 3 % is not a problem. A matched load ends nothing.
  add_reflection(800, 0.66, 0.03, 0);
  add_reflection(2500, 0.66, 1, 0);
  assert(cable().fault < 0);
  add_reflection(2500, 0.66, 0.02, 0);
  assert(cable().kind == FIELD_CABLE_WEAK);
  int16_t wave[FIELD_POINTS][2];
  line[40][1] = NAN;
  assert(!field_cable_window(line, wave));
  line[40][1] = 3;
  assert(!field_cable_window(line, wave));
  line[40][1] = 0;
}

// Error terms seen through 10 m of cable turn 36 degrees per 1 MHz step.
static void check_between(void)
{
  double worst = 0;
  for (int i = 0; i < FIELD_POINTS; i++) {
    line[i][0] = (float)(0.8 * cos(0.634 * i));
    line[i][1] = (float)(0.8 * sin(0.634 * i));
  }
  for (int first = 0; first <= 90; first += 5)
    for (int i = 0; i < FIELD_POINTS; i++) {
      float v[2];
      double at = 0.634 * (first + i * 0.1);
      field_between(line, first, i, v);
      double e = hypot(v[0] - 0.8 * cos(at), v[1] - 0.8 * sin(at));
      if (first && first < 90 && e > worst) worst = e;
      assert(e < 0.02);
      if (i % 10 == 0) assert(fabs(v[0] - line[first + i/10][0]) < 1e-5);
    }
  printf("close sweep: error terms within %.4f of 0.8 through 10 m of cable\n", worst);
  memset(line, 0, sizeof line);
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
  check_ranges();
  check_cable();
  check_between();
  check_conversion();
  check_y();
  check_sweep();
  check_history();
  puts("PASS: HAM grids, S11, impedance, cursor scale, margins and sweep stability");
  return 0;
}
