// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdint.h>
#include <stdio.h>
extern uint16_t spi_buffer[2048];
#define RGB565(r,g,b) ((((g)&0x1c)<<11)|(((b)&0xf8)<<5)|((r)&0xf8)|(((g)&0xe0)>>5))
#define plot_printf snprintf
void field_note_label(const char *text);
void ili9341_fill(int x,int y,int w,int h,int c);
void ili9341_bulk(int x,int y,int w,int h);
