/*
 * Copyright (c) 2014-2015, TAKAHASHI Tomohiro (TTRFTECH) edy555@gmail.com
 * All rights reserved.
 *
 * This is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 *
 * The software is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with GNU Radio; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */

// Input drivers for the instrument display: lever, resistive touch panel
// and the two service screens that must not depend on a working touch map.

#include "ch.h"
#include "hal.h"
#include "nanovna.h"
#include "field_screen.h"
#include "field_gfx.h"

#define EVT_PUSH   0x01
#define EVT_UP     0x10
#define EVT_DOWN   0x20

#define BUTTON_DOWN_LONG_TICKS      5000   /* 1sec */
#define BUTTON_REPEAT_DELAY_TICKS   2000   /* 400ms */
#define BUTTON_DEBOUNCE_TICKS       200

// lever switch assignment
#define BIT_UP1     3
#define BIT_PUSH    2
#define BIT_DOWN1   1
#define LEVER_MASK  ((1<<BIT_PUSH)|(1<<BIT_UP1)|(1<<BIT_DOWN1))

#define READ_PORT() palReadPort(GPIOA)

static uint16_t last_button;
static uint32_t last_button_down_ticks;

volatile uint8_t operation_requested = OP_NONE;

#define EVT_TOUCH_NONE     0
#define EVT_TOUCH_DOWN     1
#define EVT_TOUCH_PRESSED  2
#define EVT_TOUCH_RELEASED 3

static int8_t last_touch_status = EVT_TOUCH_NONE;
static int16_t last_touch_x;
static int16_t last_touch_y;

// This board triggers EXTI on rising edges only, so a level change to
// high is a press.
static int btn_check(void)
{
  int cur_button = READ_PORT() & LEVER_MASK;
  int pressed = (last_button ^ cur_button) & cur_button;
  int status = 0;
  uint32_t ticks = chVTGetSystemTime();
  if (ticks - last_button_down_ticks >= BUTTON_DEBOUNCE_TICKS) {
    if (pressed & (1<<BIT_PUSH))  status |= EVT_PUSH;
    if (pressed & (1<<BIT_UP1))   status |= EVT_UP;
    if (pressed & (1<<BIT_DOWN1)) status |= EVT_DOWN;
  }
  last_button_down_ticks = ticks;
  last_button = cur_button;
  return status;
}

// Consume the release before accepting another press of the same switch.
static void lever_release(void)
{
  while (READ_PORT() & LEVER_MASK)
    chThdSleepMilliseconds(5);
  last_button = 0;
  last_button_down_ticks = chVTGetSystemTime();
}

static int
touch_measure_y(void)
{
  int v;
  // open Y line
  palSetPadMode(GPIOB, 1, PAL_MODE_INPUT_PULLDOWN );
  palSetPadMode(GPIOA, 7, PAL_MODE_INPUT_PULLDOWN );
  // drive low to high on X line
  palSetPadMode(GPIOB, 0, PAL_MODE_OUTPUT_PUSHPULL );
  palClearPad(GPIOB, 0);
  palSetPadMode(GPIOA, 6, PAL_MODE_OUTPUT_PUSHPULL );
  palSetPad(GPIOA, 6);

  chThdSleepMilliseconds(2);
  v = adc_single_read(ADC_CHSELR_CHSEL7);
  //chThdSleepMilliseconds(2);
  //v += adc_single_read(ADC1, ADC_CHSELR_CHSEL7);
  return v;
}

static int
touch_measure_x(void)
{
  int v;
  // open X line
  palSetPadMode(GPIOB, 0, PAL_MODE_INPUT_PULLDOWN );
  palSetPadMode(GPIOA, 6, PAL_MODE_INPUT_PULLDOWN );
  // drive low to high on Y line
  palSetPadMode(GPIOB, 1, PAL_MODE_OUTPUT_PUSHPULL );
  palSetPad(GPIOB, 1);
  palSetPadMode(GPIOA, 7, PAL_MODE_OUTPUT_PUSHPULL );
  palClearPad(GPIOA, 7);

  chThdSleepMilliseconds(2);
  v = adc_single_read(ADC_CHSELR_CHSEL6);
  //chThdSleepMilliseconds(2);
  //v += adc_single_read(ADC1, ADC_CHSELR_CHSEL6);
  return v;
}

void
touch_prepare_sense(void)
{
  // open Y line
  palSetPadMode(GPIOB, 1, PAL_MODE_INPUT_PULLDOWN );
  palSetPadMode(GPIOA, 7, PAL_MODE_INPUT_PULLDOWN );
  // force high X line
  palSetPadMode(GPIOB, 0, PAL_MODE_OUTPUT_PUSHPULL );
  palSetPad(GPIOB, 0);
  palSetPadMode(GPIOA, 6, PAL_MODE_OUTPUT_PUSHPULL );
  palSetPad(GPIOA, 6);
}

void
touch_start_watchdog(void)
{
  touch_prepare_sense();
  adc_start_analog_watchdogd(ADC_CHSELR_CHSEL7);
}

static int
touch_status(void)
{
  touch_prepare_sense();
  return adc_single_read(ADC_CHSELR_CHSEL7) > TOUCH_THRESHOLD;
}

static int
touch_check(void)
{
  int stat = touch_status();
  if (stat) {
    chThdSleepMilliseconds(10);
    int x = touch_measure_x();
    int y = touch_measure_y();
    if (touch_status()) {
      last_touch_x = x;
      last_touch_y = y;
    }
    touch_prepare_sense();
  }

  if (stat != last_touch_status) {
    last_touch_status = stat;
    return stat ? EVT_TOUCH_PRESSED : EVT_TOUCH_RELEASED;
  }
  return stat ? EVT_TOUCH_DOWN : EVT_TOUCH_NONE;
}

static inline void
touch_wait_release(void)
{
  while (touch_check() != EVT_TOUCH_RELEASED)
    ;
}

// Two targets drawn with plain fills, so a wrong touch map cannot block it.
static void touch_target(int x, int y, const char *text)
{
  ili9341_fill(0, 0, 320, 240, C_BG);
  ili9341_fill(x ? 320-34 : 0, y ? 240-3 : 0, 34, 3, C_LIME);
  ili9341_fill(x ? 320-3 : 0, y ? 240-34 : 0, 3, 34, C_LIME);
  gfx_field(0, 96, 320, ALIGN_CENTER, "Touch the corner", F_L, C_TEXT, C_BG);
  gfx_field(0, 128, 320, ALIGN_CENTER, text, F_L, C_LIME, C_BG);
}

void
touch_cal_exec(void)
{
  int x1, x2, y1, y2;

  adc_stop();
  touch_target(0, 0, "upper left");
  touch_wait_release();
  x1 = last_touch_x;
  y1 = last_touch_y;

  touch_target(1, 1, "lower right");
  touch_wait_release();
  x2 = last_touch_x;
  y2 = last_touch_y;

  // A degenerate pair would divide by zero in touch_position.
  if ((x2 - x1) * 16 / 320 && (y2 - y1) * 16 / 240) {
    config.touch_cal[0] = x1;
    config.touch_cal[1] = y1;
    config.touch_cal[2] = (x2 - x1) * 16 / 320;
    config.touch_cal[3] = (y2 - y1) * 16 / 240;
  }
  touch_start_watchdog();
}

void
touch_position(int *x, int *y)
{
  *x = (last_touch_x - config.touch_cal[0]) * 16 / config.touch_cal[2];
  *y = (last_touch_y - config.touch_cal[1]) * 16 / config.touch_cal[3];
}

void
enter_dfu(void)
{
  adc_stop();
  // leave a last message
  ili9341_fill(0, 0, 320, 240, C_BG);
  gfx_field(0, 84, 320, ALIGN_CENTER, "Firmware update mode", F_L, C_TEXT, C_BG);
  gfx_field(0, 124, 320, ALIGN_CENTER, "Power off and on to leave", F_M, C_MUTED, C_BG);

  // see __early_init in ./NANOVNA_STM32_F072/board.c
  *((unsigned long *)BOOT_FROM_SYTEM_MEMORY_MAGIC_ADDRESS) = BOOT_FROM_SYTEM_MEMORY_MAGIC;
  NVIC_SystemReset();
}

void field_touch_setup(void)
{
  touch_cal_exec();
  config_save();
}

void field_firmware_update(void)
{
  enter_dfu();
}

static void ui_process_lever(void)
{
  int event = btn_check();
  if (!field_active) {
    // Any lever action takes the instrument back from USB control.
    lever_release();
    if (event) field_open();
    return;
  }
  if (event & EVT_PUSH) {
    uint32_t start = chVTGetSystemTime();
    lever_release();
    field_lever((uint32_t)(chVTGetSystemTime()-start) >= BUTTON_DOWN_LONG_TICKS ? 2 : 0);
  } else if (event & (EVT_UP | EVT_DOWN)) {
    int bit = event & EVT_UP ? 1<<BIT_UP1 : 1<<BIT_DOWN1;
    int step = event & EVT_UP ? 1 : -1, count = 0;
    uint32_t start = chVTGetSystemTime();
    field_lever(step);
    // Held: repeat, and move five samples at a time after the first ten.
    while (READ_PORT() & bit) {
      if ((uint32_t)(chVTGetSystemTime()-start) >= BUTTON_REPEAT_DELAY_TICKS)
        field_lever(++count > 10 ? 5*step : step);
      chThdSleepMilliseconds(20);
    }
    lever_release();
  } else {
    lever_release();
  }
}

static void ui_process_touch(void)
{
  adc_stop();
  int status = touch_check();
  if (status == EVT_TOUCH_PRESSED || status == EVT_TOUCH_DOWN) {
    int x, y;
    touch_position(&x, &y);
    touch_wait_release();
    if (field_active) field_touch(x, y);
    else field_open();
  }
  touch_start_watchdog();
}

void
ui_process(void)
{
  if (operation_requested & OP_LEVER)
    ui_process_lever();
  if (operation_requested & OP_TOUCH)
    ui_process_touch();
  operation_requested = OP_NONE;
}

/* Triggered when the button is pressed or released. The LED4 is set to ON.*/
static void extcb1(EXTDriver *extp, expchannel_t channel)
{
  (void)extp;
  (void)channel;
  operation_requested|=OP_LEVER;
  //cur_button = READ_PORT() & BUTTON_MASK;
}

static const EXTConfig extcfg = {
  {
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, extcb1},
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, extcb1},
    {EXT_CH_MODE_RISING_EDGE | EXT_CH_MODE_AUTOSTART | EXT_MODE_GPIOA, extcb1},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL},
    {EXT_CH_MODE_DISABLED, NULL}
  }
};

static const GPTConfig gpt3cfg = {
  1000,    /* 1kHz timer clock.*/
  NULL,   /* Timer callback.*/
  0x0020, /* CR2:MMS=02 to output TRGO */
  0
};

void
handle_touch_interrupt(void)
{
  operation_requested|= OP_TOUCH;
}

void
ui_init()
{
  adc_init();

  /*
   * Activates the EXT driver 1.
   */
  extStart(&EXTD1, &extcfg);

  // Start the periodic 10 ms touch trigger directly as on NanoVNA-H.
  // The preceding one-shot gptPolledDelay can block before the first frame.
  gptStart(&GPTD3, &gpt3cfg);
  gptStartContinuous(&GPTD3, 10);

  touch_start_watchdog();
}
