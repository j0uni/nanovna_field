// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

void reset_dsp_accumerator(void);
void dsp_process(int16_t *src, size_t length);
bool dsp_reference_ok(unsigned blocks);
void calculate_gamma(float gamma[2]);

static _Alignas(4) int16_t block[96];
static void tone(int amplitude)
{
  for (int i=0; i<48; ++i) {
    double x=sin(2.0*3.141592653589793*5.0*(i+0.5)/48.0);
    block[2*i]=(int16_t)(x*amplitude);
    block[2*i+1]=block[2*i]/2;
  }
}

int main(void)
{
  reset_dsp_accumerator();
  assert(!dsp_reference_ok(1));
  tone(3);
  dsp_process(block,96);
  assert(!dsp_reference_ok(1));
  tone(4000);
  reset_dsp_accumerator();
  for (unsigned i=1;i<=100;++i) {
    dsp_process(block,96);
    assert(dsp_reference_ok(i));
  }
  float g[2];
  calculate_gamma(g);
  assert(fabsf(g[0]-0.5f)<0.001f && fabsf(g[1])<0.001f);
  // A DMA sample pair may start on a halfword boundary. A word load here
  // would fault on Cortex-M0, even when it happens to work on the host.
  _Alignas(4) int16_t offset[97];
  for (int i=0;i<96;i++) offset[i+1]=block[i];
  reset_dsp_accumerator();
  dsp_process(offset+1,96);
  calculate_gamma(g);
  assert(fabsf(g[0]-0.5f)<0.001f && fabsf(g[1])<0.001f);
  for (int j=0;j<2;++j) {
    reset_dsp_accumerator();
    tone(4000);
    block[j]=j==0 ? INT16_MIN : INT16_MAX;
    dsp_process(block,96);
    tone(4000);
    dsp_process(block,96);
    assert(!dsp_reference_ok(2));
  }
  reset_dsp_accumerator();
  dsp_process(block,96);
  assert(dsp_reference_ok(1));
  puts("PASS: DSP quadratures, weak reference, clipping and recovery");
  return 0;
}
