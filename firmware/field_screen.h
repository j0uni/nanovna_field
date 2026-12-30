// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FIELD_SCREEN_H
#define FIELD_SCREEN_H

#include "field_measure.h"
#include "field_wire.h"

enum { FIELD_CENTER = FIELD_POINTS / 2, FIELD_PREFS_TAG = 0xF6 };
typedef struct {
  float terms[3][2];  // Previous Ed, Es, Er at the exact same frequency.
  float raw[2], before[3];
  bool previous;
} field_cal_effect_t;

// One flash page per band: the three raw standards as Q14 fixed point.
// count is always 3. Versions before H13 also stored unfinished runs with less.
typedef struct {
  uint32_t magic, start_hz, step_hz;
  uint16_t count, bw;
  int16_t data[3][FIELD_POINTS][2];    // OPEN, SHORT, LOAD
  uint32_t checksum;
} field_record_t;
enum { FIELD_RECORD_MAGIC = 0x46434131 };

// OPEN and SHORT of an unfinished run, on the same page after the record.
typedef struct {
  int16_t data[2][FIELD_POINTS][2];
  uint32_t checksum[2];                // includes the grid and bandwidth
} field_pending_t;

// Stored in the reserved bytes of the board configuration record.
typedef struct {
  uint8_t tag, band, tight, view;      // tight selects the SWR 1.5 limit
  uint16_t skip;                       // bit per band: used without calibration by choice
  uint8_t cursor[FIELD_BAND_COUNT];    // operating frequency per band, as a sample index
  // Added later in bytes that older versions left zero, so zero is the default.
  uint8_t uhf;                         // range in the 70 cm slot
  uint8_t vf;                          // cable velocity factor in percent
} field_prefs_t;

// The instrument display owns this state. Keep a completed CH0 frame so an
// interrupted sweep cannot change Hold, the pinned reference or USB data.
typedef struct {
  union {
    float frame[FIELD_POINTS][2];
    int16_t wave[FIELD_POINTS][2];     // cable test: windowed sweep, while valid is false
  };
  int16_t ys[2][FIELD_POINTS];         // chart rows in 1/16 px, per trace
  uint16_t ref[FIELD_POINTS];          // pinned sweep A as SWR x 100, 0 if absent
  field_summary_t summary;
  field_edge_history_t history;
  field_wire_request_t request;
  field_wire_sweep_t observations[3];
  field_wire_result_t baseline, result;
  float reference, recent[3], spot[2];
  field_cal_effect_t effect;
  field_cable_t pipe;                  // cable test result
  uint32_t generation;
  uint32_t near_hz;                    // lowest SWR found by the close sweep, 0 = none
  float near_swr;
  uint16_t scan_swr[FIELD_BAND_COUNT]; // band scan: lowest in-band SWR x 100, 0 = no reading
  uint8_t scan_at[FIELD_BAND_COUNT];   // its sample index; bit 7 = measured without calibration
  uint8_t order[FIELD_BAND_COUNT];     // bands by rising scan_swr
  int8_t focus;
  uint8_t page, view, shown, band, group, cursor, target, best, step, count, repeats, spots;
  uint8_t fine;                        // 1 + first coarse sample of a pending close sweep, or 0
  bool running, valid, cal, raw, stable_edge, compare, failed, second, stale, cable;
} field_state_t;

// True while the instrument display owns the sweep. False under USB control.
extern volatile bool field_active;
void field_open(void);                 // start or resume the instrument display
void field_close(void);                // hand the sweep to USB and say so on screen
bool field_running(void);
int field_spot(void);                  // sample index for single-frequency acquisition, or -1
int field_fine(void);                  // first coarse sample of a close sweep, or -1
void field_complete(const float samples[][2]);
void field_idle(void);                 // call often: saves changed settings once they settle
void field_touch(int x, int y);
void field_lever(int direction);       // signed cursor steps, 0 push, 2 long push
void field_describe(char *t, int n);   // page, band and calibration, for USB info

// Board integration, also supplied by the host replay fixture.
field_state_t *field_workspace(void);
field_prefs_t *field_prefs(void);
void field_prefs_save(void);
uint32_t field_now(void);              // milliseconds, free running
// Set the exact band grid. Recall the band slot if it holds a matching
// calibration. Returns whether corrected data is available.
bool field_select_grid(const field_band_t *preset, int slot);
bool field_slot_ok(const field_band_t *preset, int slot);
bool field_center_terms(float terms[3][2]);
// Measure one standard (0 OPEN, 1 SHORT, 2 LOAD) on a band grid. The band's
// saved calibration stays in use until LOAD replaces it with the new one.
bool field_capture_band(const field_band_t *preset, int slot, unsigned step);
void field_cancel_cal(void);
bool field_grid_ok(const field_band_t *preset);
void field_touch_setup(void);
void field_firmware_update(void);
extern const char field_version[];
#endif
