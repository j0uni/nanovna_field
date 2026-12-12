// SPDX-License-Identifier: GPL-3.0-or-later
// Drawing layer for the 320 x 240 instrument display. Everything is composed
// in the shared SPI tile and sent whole, so updates never flash.
#ifndef FIELD_GFX_H
#define FIELD_GFX_H

#include <stdint.h>

#ifdef FIELD_HOST
#include "field_mock.h"
#else
#include "ch.h"
#include "nanovna.h"
#endif

enum { F_S, F_M, F_L, F_XL };            // 11, 16, 24 and 46 px Inter
#include "field_icons.inc"
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

// Symbols stored in unused ASCII slots of the glyph table.
#define G_OHM   "$"
#define G_DELTA "^"
#define G_LE    "{"
#define G_ARROW "}"
#define G_MINUS "_"
#define G_DOT   "*"
#define G_UP    "#"
#define G_LEFT  "["
#define G_RIGHT "]"
#define G_DOWN  "\\"
#define G_CHECK "|"

enum {
  C_BG      = RGB565( 10, 16, 20),
  C_SURFACE = RGB565( 20, 30, 37),
  C_KEY     = RGB565( 31, 45, 55),
  C_LINE    = RGB565( 40, 56, 66),
  C_MUTED   = RGB565(146,166,176),
  C_TEXT    = RGB565(243,246,247),
  C_LIME    = RGB565(201,245,106),
  C_CYAN    = RGB565( 95,221,214),
  C_AMBER   = RGB565(255,184,107),
  C_CORAL   = RGB565(255,122,102),
  C_BLUE    = RGB565( 90,184,255),
};

uint16_t gfx_mix(uint16_t a, uint16_t b, unsigned sixteenths_of_b);
int gfx_height(int font);
int gfx_width(const char *text, int font);
// Draw text in full line cells over a solid background. Returns the next x.
int gfx_text(int x, int y, const char *text, int font, uint16_t fg, uint16_t bg);
// Repaint a whole field of the given width, so shorter text leaves no residue.
void gfx_field(int x, int y, int w, int align, const char *text, int font,
               uint16_t fg, uint16_t bg);
void gfx_round(int x, int y, int w, int h, uint16_t fill, uint16_t outer);
void gfx_icon(int x, int y, int icon, uint16_t fg, uint16_t bg);     // 24 x 24
void gfx_dot(int cx, int cy, uint16_t fill, uint16_t outer); // 7 px disc
#endif
