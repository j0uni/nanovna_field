// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <complex.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "field_reflection.h"
#include "field_screen.h"
#include "cal_defs.inc"

float measured[2][POINTS_COUNT][2];
typedef struct {
  float _cal_data[5][POINTS_COUNT][2];
  uint32_t _frequencies[POINTS_COUNT], _frequency0, _frequency1;
  float _electrical_delay;
  uint16_t _sweep_points, _cal_status;
  uint8_t _bandwidth, _domain_mode, _freq_mode;
} properties_t;

// The board keeps the working set in RAM and one flash page per band.
static properties_t current_props, stock, *active_props=&current_props;
#define cal_data active_props->_cal_data
#define frequencies current_props._frequencies
#define frequency0 current_props._frequency0
#define frequency1 current_props._frequency1
#define sweep_points current_props._sweep_points
#define cal_status current_props._cal_status
#define bandwidth current_props._bandwidth
#define domain_mode current_props._domain_mode
#define freq_mode current_props._freq_mode
#define electrical_delay current_props._electrical_delay
static uint16_t pages[FIELD_SLOTS][1024];
static unsigned erases;
static bool duplicate, weak, write_fails, loud;
#define FIELD_RECORD(slot) ((const field_record_t *)pages[(slot)<10?(slot)+5:14-(slot)])   // one page each, as on the board
// The flash controller: locked after power-on, and it ignores writes until the
// real driver has given the key. The driver itself comes from flash.c.
enum { FLASH_CR_LOCK=0x80, FLASH_CR_PG=1, FLASH_CR_PER=2, FLASH_CR_STRT=0x40,
       FLASH_SR_BSY=1, FLASH_SR_PGERR=4, FLASH_SR_WRPERR=16, FLASH_SR_EOP=32 };
static struct { uint32_t KEYR, SR, CR, AR; } registers={.CR=FLASH_CR_LOCK};
#define __IO volatile
#define FLASH (&registers)
#include "flash_code.inc"
static void locked_put(uint16_t *at, uint16_t half, uint16_t worn)
{
  uint16_t old=*at;
  registers.KEYR=0;
  flash_program_half_word((uintptr_t)at,half);
  if (registers.KEYR==0xCDEF89AB) registers.CR&=~FLASH_CR_LOCK;
  *at=registers.CR & FLASH_CR_LOCK ? old : old & half & worn;
}
#define FIELD_RECORD_ERASE(slot) (registers.CR&=~FLASH_CR_LOCK, memset((void *)FIELD_RECORD(slot),0xff,sizeof pages[0]), ++erases)
// Flash can only clear bits. A worn cell loses one more.
#define FIELD_RECORD_PUT(at, half) locked_put((uint16_t *)(at), (half), write_fails ? 0xfffe : 0xffff)
#define FIELD_PENDING(slot) ((const field_pending_t *)(FIELD_RECORD(slot)+1))
static field_state_t state;
static void calculate_gamma(void) {}
static void (*sample_func)(void)=calculate_gamma;
static void ensure_edit_config(void)
{
  if (active_props==&current_props) return;
  active_props=&current_props;
  cal_status=0;                    // as on the board: detaching drops the status
}
void field_cancel_cal(void) { ensure_edit_config(); cal_status=0; }
field_state_t *field_workspace(void) { return &state; }
static void update_frequencies(void)
{
  for (int i=0;i<POINTS_COUNT;i++)
    frequencies[i]=frequency0+(uint32_t)i*((frequency1-frequency0)/(POINTS_COUNT-1));
}
static void resume_sweep(void) {}

// Inject a known directivity, reflection tracking and source match.
// Construct a forward measurement independently of the firmware inverse.
static void inject(int i, double complex gamma)
{
  double complex m=0.03+0.02*I + (0.82-0.09*I)*gamma/(1-(0.04+0.01*I)*gamma);
  measured[0][i][0]=creal(m);
  measured[0][i][1]=cimag(m);
}

static bool sweep(bool interruptible)
{
  assert(!interruptible && !(cal_status & CALSTAT_APPLY));
  int kind=cal_status & CALSTAT_LOAD ? 2 : cal_status & CALSTAT_SHORT ? 1 : 0;
  assert(cal_status & CALSTAT_OPEN);
  for (int i=0;i<POINTS_COUNT;i++) {
    double complex y=I*2*VNA_PI*frequencies[i]*50e-15*50;
    double complex open=(1-y)/(1+y);
    inject(i,kind==0 || duplicate ? open : kind==1 ? -1 : 0);
  }
  if (weak) measured[0][100][1]=NAN;
  if (loud) measured[0][3][0]=2.5f;
  return true;
}

#include "cal_code.inc"

int main(void)
{
  const field_band_t *band=&field_bands[5], *other=&field_bands[3];
  float terms[3][2];
  sweep_points=POINTS_COUNT;
  memset(pages,0xff,sizeof pages);
  assert(sizeof(field_record_t)<=2048 && FIELD_BAND_COUNT==14);

  // A blank device has nothing to recall. The exact grid is still set.
  assert(!field_slot_ok(band,5) && !field_select_grid(band,5));
  assert(frequencies[0]==13956250 && frequencies[100]==13956250+100*4375);
  assert(!field_grid_ok(band) && !field_center_terms(terms));
  assert(!field_capture_band(band,5,1));    // SHORT cannot come first
  assert(!field_capture_band(band,5,3) && !field_capture_band(band,FIELD_SLOTS,0));

  // One standard at a time across two bands, as the instrument does it.
  weak=true;
  assert(!field_capture_band(band,5,0));
  weak=false;
  loud=true;                                // outside the stored range
  assert(!field_capture_band(band,5,0) && !erases);
  loud=false;
  assert(field_capture_band(other,3,0) && field_capture_band(band,5,0) && !erases);
  assert(!field_slot_ok(band,5) && !field_slot_ok(other,3) && !(cal_status & CALSTAT_APPLY));
  assert(!field_capture_band(band,5,2));    // LOAD cannot follow OPEN directly
  duplicate=true;
  assert(!field_capture_band(other,3,1));   // SHORT that looks like OPEN
  duplicate=false;
  assert(field_capture_band(other,3,1) && field_capture_band(band,5,1));
  assert(!field_capture_band(band,3,1));    // another band's partial result
  write_fails=true;
  assert(!field_capture_band(other,3,2) && !field_slot_ok(other,3));
  write_fails=false;
  assert(field_capture_band(band,5,2));
  assert(field_slot_ok(band,5) && field_grid_ok(band));
  assert(cal_status & CALSTAT_APPLY);

  // Selecting the band rebuilds the terms from the Q14 record. The
  // correction must still recover a known reflection.
  assert(!field_select_grid(other,3) && !cal_status && frequencies[0]==6975000);
  assert(field_select_grid(band,5) && field_grid_ok(band));
  assert(frequencies[100]==13956250+100*4375);
  for (int i=0;i<POINTS_COUNT;i++) {
    double complex expected=0.32+I*(i-50)*0.004;
    inject(i,expected);
    apply_error_term_at(i);
    assert(cabs(measured[0][i][0]+I*measured[0][i][1]-expected)<3e-4);
  }
  assert(field_center_terms(terms) && fabsf(terms[0][0]-0.03f)<1e-4f);

  // The first capture after power-on writes to a blank tail with no erase before it.
  registers.CR=FLASH_CR_LOCK;
  assert(field_capture_band(&field_bands[7],7,0) && field_slot_ok(band,5));

  // A second run leaves the calibration alone until LOAD, however it ends.
  uint16_t before[sizeof(field_record_t)/2];
  memcpy(before,FIELD_RECORD(5),sizeof before);
  erases=0;
  for (unsigned n=0;n<3;n++) {
    assert(field_capture_band(band,5,0) && field_slot_ok(band,5));
    if (n) assert(field_capture_band(band,5,1) && field_slot_ok(band,5));
    assert(erases==n && !memcmp(before,FIELD_RECORD(5),sizeof before));
  }
  assert(field_select_grid(band,5));       // cancelled: the old one is back
  assert(field_capture_band(band,5,0) && !field_capture_band(band,5,2));  // stale SHORT is gone
  assert(field_slot_ok(band,5) && field_capture_band(band,5,1));
  assert(!field_capture_band(other,5,2) && field_slot_ok(band,5));        // another grid
  duplicate=true;                          // LOAD not fitted: rejected before it replaces
  assert(!field_capture_band(band,5,2) && field_slot_ok(band,5));
  duplicate=false;
  assert(field_capture_band(band,5,2) && field_slot_ok(band,5));
  assert(!field_capture_band(band,5,2) && field_slot_ok(band,5));         // nothing pending any more
  assert(field_select_grid(band,5));

  // A stock slot recalled over USB never counts as a band calibration.
  stock=current_props;
  active_props=&stock;
  assert(!field_grid_ok(band));
  assert(field_select_grid(band,5) && active_props==&current_props);

  // Another bandwidth, a flipped bit or another band's page disqualify a record.
  bandwidth=1;
  assert(!field_select_grid(band,5) && !cal_status);
  bandwidth=0;
  pages[10][300]^=4;
  assert(!field_slot_ok(band,5) && !field_select_grid(band,5));
  pages[10][300]^=4;
  assert(field_select_grid(band,5));
  memcpy(pages[9],pages[10],sizeof pages[9]);   // 20 m record on the 30 m page
  assert(!field_slot_ok(&field_bands[4],4));

  // The cable test has a page of its own and leaves the bands alone.
  for (unsigned k=0;k<3;k++)
    assert(field_capture_band(&field_cable_grid,FIELD_CABLE_SLOT,k));
  assert(field_slot_ok(&field_cable_grid,FIELD_CABLE_SLOT) && field_slot_ok(band,5));
  assert(field_select_grid(&field_cable_grid,FIELD_CABLE_SLOT) && frequencies[100]==101000000);

  // Another 70 cm range finds no calibration, the right one still does.
  for (unsigned k=0;k<3;k++)
    assert(field_capture_band(&field_uhf[2],FIELD_UHF,k));
  assert(!field_slot_ok(&field_bands[FIELD_UHF],FIELD_UHF) && !field_slot_ok(&field_uhf[1],FIELD_UHF));
  assert(field_select_grid(&field_uhf[2],FIELD_UHF));
  // The close sweep recovers a known load between the calibrated points.
  for (int i=0;i<POINTS_COUNT;i++) {
    inject(i,0.2-0.1*I);
    field_correct_between(i,45);
    assert(cabs(measured[0][i][0]+I*measured[0][i][1]-(0.2-0.1*I))<3e-4);
  }
  puts("PASS: OPEN, SHORT, LOAD across bands, complex S11 correction and compact band records in flash");
  return 0;
}
