// SPDX-License-Identifier: GPL-3.0-or-later
#define FIELD_ICON_DATA
#include "field_gfx.h"
#ifdef FIELD_HOST
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#endif

#include "field_font.inc"

// Line box and baseline per font. Glyph rows outside the box are clipped.
static const uint8_t cell_h[] = {13, 20, 24, 37};
static const uint8_t base[]   = {10, 15, 20, 35};

int gfx_height(int font) { return cell_h[font]; }

static const uint8_t *glyph(int c, int font)
{
  const uint16_t *table = font==F_XL ? offset46 : font==F_L ? offset24 :
                          font==F_M ? offset16 : offset11;
  if (c<32 || c>126) c='?';
#ifdef FIELD_HOST
  assert(c==' ' || table[c-32]);
#endif
  return glyphs + table[c-32];
}

int gfx_width(const char *text, int font)
{
  int w=0;
  while (*text) w+=glyph(*text++,font)[0];
  return w;
}

// The ILI9341 driver stores byte-swapped RGB565 words. Mix in native order.
uint16_t gfx_mix(uint16_t a, uint16_t b, unsigned t)
{
  uint32_t x=__builtin_bswap16(a), y=__builtin_bswap16(b);
  uint32_t rb=(((x&0xf81f)*(16-t)+(y&0xf81f)*t)>>4)&0xf81f;
  uint32_t g=(((x&0x07e0)*(16-t)+(y&0x07e0)*t)>>4)&0x07e0;
  return __builtin_bswap16(rb|g);
}

int gfx_text(int x, int y, const char *text, int font, uint16_t fg, uint16_t bg)
{
#ifdef FIELD_HOST
  field_note_label(text);
  if (x<0 || x+gfx_width(text,font)>320) {
    fprintf(stderr,"Text leaves the screen at x=%d font %d: %s\n",x,font,text);
    abort();
  }
#endif
  const uint16_t colors[]={bg,gfx_mix(bg,fg,5),gfx_mix(bg,fg,11),fg};
  int H=cell_h[font];
  while (*text) {
    const uint8_t *g=glyph(*text++,font);
    int adv=g[0], left=g[1], w=g[2], h=g[3], top=base[font]+g[4]-64;
    if (!adv) continue;
    for (int i=0;i<adv*H;++i) spi_buffer[i]=bg;
    for (int j=0;j<h;++j) {
      int row=top+j;
      if (row<0 || row>=H) continue;
      for (int i=0;i<w;++i) {
        int k=j*w+i;
        int level=(g[5+k/4]>>(2*(k%4)))&3;
        if (level) spi_buffer[row*adv+left+i]=colors[level];
      }
    }
    ili9341_bulk(x,y,adv,H);
    x+=adv;
  }
  return x;
}

void gfx_field(int x, int y, int w, int align, const char *text, int font,
               uint16_t fg, uint16_t bg)
{
  int tw=gfx_width(text,font), H=cell_h[font];
  int pad=align==ALIGN_LEFT ? 0 : align==ALIGN_CENTER ? (w-tw)/2 : w-tw;
  if (pad<0) pad=0;
  if (pad) ili9341_fill(x,y,pad,H,bg);
  int end=gfx_text(x+pad,y,text,font,fg,bg);
  if (end<x+w) ili9341_fill(end,y,x+w-end,H,bg);
}

static const uint8_t corner[6][6] = {
  {0,0,0,7,13,16},
  {0,2,13,16,16,16},
  {0,13,16,16,16,16},
  {7,16,16,16,16,16},
  {13,16,16,16,16,16},
  {16,16,16,16,16,16},
};

void gfx_round(int x, int y, int w, int h, uint16_t fill, uint16_t outer)
{
  ili9341_fill(x,y+6,w,h-12,fill);
  ili9341_fill(x+6,y,w-12,6,fill);
  ili9341_fill(x+6,y+h-6,w-12,6,fill);
  for (int q=0;q<4;++q) {
    for (int j=0;j<6;++j)
      for (int i=0;i<6;++i)
        spi_buffer[j*6+i]=gfx_mix(outer,fill,corner[q&2?5-j:j][q&1?5-i:i]);
    ili9341_bulk(q&1?x+w-6:x, q&2?y+h-6:y, 6, 6);
  }
}

void gfx_dot(int cx, int cy, uint16_t fill, uint16_t outer)
{
  static const uint8_t disc[4][4] = {{16,16,14,4},{16,16,12,1},{14,12,3,0},{4,1,0,0}};
  for (int j=-3;j<=3;++j)
    for (int i=-3;i<=3;++i)
      spi_buffer[(j+3)*7+i+3]=gfx_mix(outer,fill,disc[j<0?-j:j][i<0?-i:i]);
  ili9341_bulk(cx-3,cy-3,7,7);
}

void gfx_icon(int x, int y, int icon, uint16_t fg, uint16_t bg)
{
  const uint16_t colors[]={bg,gfx_mix(bg,fg,5),gfx_mix(bg,fg,11),fg};
  for (int k=0;k<576;++k)
    spi_buffer[k]=colors[(icons[icon][k/4]>>(2*(k%4)))&3];
  ili9341_bulk(x,y,24,24);
}
