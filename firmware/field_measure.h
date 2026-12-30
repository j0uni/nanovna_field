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

// The 70 cm slot can hold another range instead. Range 0 is field_bands' own.
enum { FIELD_UHF = 13, FIELD_UHF_RANGES = 4 };
extern const field_band_t field_uhf[FIELD_UHF_RANGES-1];

// The widest range steps 1 MHz. After each sweep a second one looks closely
// at the lowest SWR: ten coarse steps around it, in tenths of a step.
enum { FIELD_FINE = 10 };
// Value of a complex series at position first + i/FIELD_FINE, by cubic
// interpolation. Used for error terms, which turn with the cable's phase.
void field_between(const float series[][2], int first, int i, float out[2]);

// Cable test: 1-101 MHz in 1 MHz steps, from the harmonic-free part of the
// source. Its calibration has a flash page of its own after the bands.
enum { FIELD_CABLE_SLOT = FIELD_BAND_COUNT, FIELD_SLOTS };
extern const field_band_t field_cable_grid;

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

// Distance along a cable, from the calibration plane, by transforming the
// cable sweep to the time domain. The unit is a bin: 1/101 MHz of round trip.
// The transform repeats after 101 bins, so a longer cable reads too short.
enum { FIELD_CABLE_NONE, FIELD_CABLE_WEAK, FIELD_CABLE_OPEN, FIELD_CABLE_SHORT, FIELD_CABLE_PARTIAL };
enum { FIELD_CABLE_BINS = 96 };        // the rest belongs to distances just below zero
typedef struct {
  float end, fault;                    // bins: strongest reflection, and one before it or < 0
  float level;                         // reflected amplitude at end, 1 = all of it
  uint8_t kind;
} field_cable_t;
// Cosine and sine of an angle in turns, within 1e-6 or so. libm's versions pull
// several kilobytes of double precision range reduction into flash.
void field_turn(float turns, float *c, float *s);
// Centimetres of cable per bin at a velocity factor in percent.
float field_cable_cm(int vf);
// Hann window the sweep into Q14. False if a sample is missing or out of range.
bool field_cable_window(const float samples[][2], int16_t wave[][2]);
// Reflected amplitude at one distance. phase, if not NULL, gets its cosine at
// 0 Hz: near +1 for an open, near -1 for a short.
float field_cable_at(const int16_t wave[][2], float bin, float *phase);
// scratch holds FIELD_POINTS values.
void field_cable_find(const int16_t wave[][2], int16_t *scratch, field_cable_t *out);

#endif
