// SPDX-License-Identifier: GPL-3.0-or-later
// Every sample of every grid must keep the synthesizer's PLLs where they lock.
// The frequency plan is the firmware's own, the register writes are replaced.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "field_measure.h"

enum { SI5351_R_DIV_1, SI5351_R_DIV_8, SI5351_R_DIV_64, SI5351_REG_PLL_A = 26, SI5351_REG_PLL_B = 34,
       SI5351_CLK_DRIVE_STRENGTH_MASK = 3, SI5351_CLK_DRIVE_STRENGTH_2MA = 0,
       SI5351_CLK_PLL_SELECT_A = 0, SI5351_CLK_PLL_SELECT_B = 32,
       SI5351_PLL_RESET_A = 32, SI5351_PLL_RESET_B = 128,
       DELAY_NORMAL = 2, DELAY_BAND_1 = 3, DELAY_BAND_2 = 2, DELAY_BANDCHANGE_1 = 3, DELAY_BANDCHANGE_2 = 3 };
#define XTALFREQ 26000000U
#define PLL_N 32
#define CLK2_FREQUENCY 8000000U
static struct { uint32_t harmonic_freq_threshold; } config = {300000000};
static uint32_t current_freq;
static uint8_t current_band;
static int32_t current_offset = 5000;
static double low = 1e12, high;
static int divider;

static void si5351_setupPLL(uint8_t pll, uint32_t mult, uint32_t num, uint32_t denom)
{ (void)pll; (void)num; (void)denom; assert(mult == PLL_N); }
static void si5351_set_frequency_fixedpll(uint8_t ch, uint64_t pll, uint32_t freq, uint32_t rdiv, uint8_t ctl)
{ (void)ch; (void)rdiv; (void)ctl; assert(pll / freq >= 8); }
static void si5351_setupMultisynth(uint8_t ch, uint32_t div, uint32_t num, uint32_t denom, uint32_t rdiv, uint8_t ctl)
{ (void)ch; (void)num; (void)denom; (void)rdiv; (void)ctl; divider = (int)div; }
static void si5351_setupPLL_freq(uint32_t pll, uint32_t freq, uint32_t div, uint32_t mul)
{
  (void)pll;
  assert((int)div == divider);
  double f = (double)freq * div / mul;
  if (f < low) low = f;
  if (f > high) high = f;
}
static void si5351_reset_pll(uint8_t mask) { (void)mask; }
#include "synth_code.inc"

static void grid(const field_band_t *b)
{
  low = 1e12; high = 0;
  for (int i = 0; i < FIELD_POINTS; i++)
    si5351_set_frequency(b->start_hz + (uint32_t)i * b->step_hz, 0);
  if (high) printf("%-6s PLL %4.0f-%4.0f MHz\n", b->label, low / 1e6, high / 1e6);
  // Measured on one device: no lock at 371 MHz, locked from 372. The feedback
  // divider is specified from 15, which is 390 MHz.
  assert(!high || (low >= 390e6 && high <= 1200.1e6));
}

int main(void)
{
  for (int i = 0; i < FIELD_BAND_COUNT; i++) grid(&field_bands[i]);
  for (int i = 0; i < FIELD_UHF_RANGES-1; i++) grid(&field_uhf[i]);
  grid(&field_cable_grid);
  puts("PASS: synthesizer PLLs stay in range on every grid");
  return 0;
}
