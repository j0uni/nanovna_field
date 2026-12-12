// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FIELD_WIRE_H
#define FIELD_WIRE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
  WIRE_DIPOLE = 1, WIRE_EFHW, WIRE_RANDOM
} field_wire_profile_t;

typedef enum {
  WIRE_INVALID, WIRE_CHECK_CAL, WIRE_CHECK_SETUP, WIRE_OUTSIDE_BAND,
  WIRE_STALE, WIRE_FEATURE_AMBIGUOUS, WIRE_UNSTABLE, WIRE_CHECK_FUNDAMENTAL,
  WIRE_NEAR_TARGET, WIRE_BELOW_RESOLUTION, WIRE_UNRESOLVED, WIRE_WRONG_DIRECTION,
  WIRE_CHECK_GEOMETRY, WIRE_NO_IMPROVEMENT, WIRE_RECHECK_BANDS,
  WIRE_CHECK_HIGH_Z, WIRE_CHECK_TUNER, WIRE_TRIAL
} field_wire_status_t;

typedef struct {
  uint32_t generation;         // Change on grid, plane, topology or calibration changes.
  uint32_t target_hz;
  uint32_t step_hz;
  uint16_t length_cm;          // Total active span, both legs for a dipole.
  field_wire_profile_t profile;
  bool exact_grid, verified_cal;
  bool plane_confirmed, setup_confirmed, target_in_band;
  bool other_bands_ok;         // EFHW only, required before recommending another trial.
} field_wire_request_t;

// Supply three fresh, complete sweeps. Reject weak references, clipping, partial
// sweeps and invalid brackets upstream. Use a unique rising X crossing for a
// dipole, or a unique bracketed SWR minimum on the EFHW fundamental. Assign the
// same nonzero feature_id only while tracking that feature. Random wires need
// neither feature field. Target R and X are always series ohms.
typedef struct {
  uint32_t generation, feature_hz;
  float swr, r, x;
  uint16_t feature_id;
} field_wire_sweep_t;

typedef struct {
  field_wire_status_t status;
  field_wire_profile_t profile;
  uint32_t generation, target_hz, step_hz;
  uint32_t feature_hz, spread_hz;
  float swr, r, x;             // Target medians, valid only after qualification.
  uint16_t length_cm, feature_id;
  int16_t trial_cm;            // Only WIRE_TRIAL. Positive extend, negative fold back.
  uint8_t ends;                // 2 = each dipole leg, 1 = EFHW free end.
  bool learned;
  uint16_t half_waves;         // Random-wire diagnostic only.
  float candidate_hz;
} field_wire_result_t;

// NULL previous starts a new trial. For B pass the previous WIRE_TRIAL unchanged.
// Thresholds are provisional. Never convert a trial to an irreversible cut.
field_wire_result_t field_wire_evaluate(const field_wire_request_t *request,
                                       const field_wire_sweep_t sweeps[3],
                                       const field_wire_result_t *previous);

#endif
