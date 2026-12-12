// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FIELD_MEASURE_H
#define FIELD_MEASURE_H

#include <stdbool.h>
#include <stdint.h>

enum { FIELD_POINTS = 101, FIELD_BAND_COUNT = 14 };

typedef struct {
  const char *label;
  uint32_t start_hz;  // sample 0 (lower guard); sample 100 = start_hz + 100 * step_hz
  uint32_t step_hz;
} field_band_t;

extern const field_band_t field_bands[FIELD_BAND_COUNT];

// Corrected S11, in real/imaginary order. Reject |gamma| >= 1 and nonfinite inputs.
float field_swr(const float gamma[2]);  // NAN if invalid
bool field_impedance(const float gamma[2], float *r, float *x);  // series ohms, Z0 = 50
int field_swr_y(float swr);  // SWR 1...10 maps to 90...0; clip above 10, -1 if invalid

typedef struct {
  float min_swr;
  float edge_swr;
  uint8_t min_index;
  uint8_t edge_index;
  int8_t edge;  // provisional direction of a better match: -1 below, +1 above, 0 none
  bool widen;   // best margin sample is at the outer limit
} field_summary_t;

// Analyze one complete 101-point sweep. Inclusive in-band limits are 10..90
// for guarded bands, 0..100 for an ordinary sweep. Any invalid sample fails.
bool field_analyze(const float samples[][2], int first, int last, field_summary_t *out);

// Lowest SWR among the valid samples first..last. False if none is valid.
bool field_best(const float samples[][2], int first, int last, float *swr, int *index);

// What it takes to use an antenna at a given SWR. Transceiver tuners are
// specified for 16.7 to 150 ohms, which is SWR 3. Common external automatic
// tuners are specified for 6 to 1000 ohms, which is about SWR 10.
enum { FIELD_TUNED, FIELD_RIG_TUNER, FIELD_EXT_TUNER, FIELD_NO_MATCH };
int field_tuner_class(float swr, float limit);

typedef struct {
  field_summary_t previous[2];
} field_edge_history_t;

// Zero initialize on setup, invalid data or configuration change. Update once
// per completed sweep. Only display edge or widen after three stable sweeps.
bool field_edge_stable(field_edge_history_t *history, const field_summary_t *frame);

#endif
