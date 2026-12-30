// SPDX-License-Identifier: GPL-3.0-or-later
// The instrument display. It opens on antenna tuning and owns every screen.
#include "field_screen.h"
#include "field_gfx.h"
#include "field_reflection.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifndef FIELD_HOST
#include "hal.h"
#endif

enum page { TUNE, BAND, RX, METER, RLOSS,     // live views of the same band sweep
            MENU, BANDS, BANDSEL, SYSTEM, STANDARDS, CONNECT, SAMPLING, EFFECT,
            PROFILES, LENGTH, SETUP, ACQUIRE, RESULT, REJECT, REMOTE,
            SCAN, SCANNED,                    // sweep every band, then the ranked list
            CABLE,                            // distance to the end or a fault
            CONFIRM };                        // asked before every calibration
enum { KEY_Y = 196, KEY_H = 40, BODY_Y = 27, BODY_H = 168 };
enum { SHOW_DATA, SHOW_CAL, SHOW_FAIL, SHOW_WAIT };

volatile bool field_active;
static field_state_t *s;

// The 70 cm slot holds the range chosen in System.
static const field_band_t *band_at(int i)
{
  int r = field_prefs()->uhf;
  return i == FIELD_UHF && r && r < FIELD_UHF_RANGES ? &field_uhf[r-1] : &field_bands[i];
}
static const field_band_t *preset(void) { return band_at(s->band); }
static uint32_t hz(int i) { return preset()->start_hz + i * preset()->step_hz; }
static int xpos(int i) { return 30 + (14*i + 2)/5; }
static bool live(void) { return s->page <= RLOSS; }
// View steps through them in this order. RLOSS came last, so it has the last number.
static const uint8_t next_view[] = {[TUNE]=BAND, [BAND]=RLOSS, [RLOSS]=RX, [RX]=METER, [METER]=TUNE};
// Readings are shown with a calibration, or without one if the user chose to skip.
static bool usable(void) { return s->cal || s->raw; }
// The view and frequency are written to flash a few seconds after the last
// change, so power-on resumes where the user left off without a write per step.
static uint32_t touched;
static bool dirty;
static void settle(void) { dirty=true; touched=field_now(); }
static void save_now(void) { dirty=false; field_prefs_save(); }

void field_idle(void)
{
  if (field_active && dirty && field_now()-touched>=5000) save_now();
}

static float limit(void) { return field_prefs()->tight ? 1.5f : 2.0f; }

// ---------------------------------------------------------------- text

static void minus(char *t)
{
  for (; *t; ++t) if (*t == '-') *t = '_';
}

static void fmt_mhz(char *t, int n, uint32_t f)
{
  plot_printf(t, n, "%u.%03u MHz", f/1000000, (f/1000)%1000);
}

static void fmt_swr(char *t, int n, float v)
{
  if (!(v < 100)) plot_printf(t, n, ">99");
  else if (v >= 10) plot_printf(t, n, "%.1f", v);
  else plot_printf(t, n, "%.2f", v);
}

static const char *grade(float swr, uint16_t *color)
{
  *color = swr <= 2.0f ? C_LIME : swr <= 3.0f ? C_AMBER : C_CORAL;
  return swr <= 1.5f ? "Excellent" : swr <= 2.0f ? "Good" : swr <= 3.0f ? "Fair" :
         swr <= 6.0f ? "Poor" : "Mismatch";
}

static float tolerance(float swr)
{
  return swr*0.03f > 0.05f ? swr*0.03f : 0.05f;
}

// Three independent target readings must agree before showing a delta.
static bool steady(const float v[3])
{
  float lo = v[0], hi = lo;
  for (int i = 1; i < 3; ++i) {
    if (v[i] < lo) lo = v[i];
    if (v[i] > hi) hi = v[i];
  }
  return hi-lo <= 0.05f || hi-lo <= lo*0.03f;
}

static bool stable(void)
{
  return s->repeats >= 3 && steady(s->recent);
}

// ------------------------------------------------------------ controls

static void key(int id, int x, int y, int w, int h, const char *text, bool primary)
{
  bool focus = id == s->focus;
  uint16_t bg = focus ? C_TEXT : primary ? C_LIME : C_KEY;
  int font = gfx_width(text,F_M) <= w-4 ? F_M : F_S;
  gfx_round(x, y, w, h, bg, C_BG);
  gfx_text(x+(w-gfx_width(text,font))/2, y+(h-gfx_height(font))/2, text, font,
           focus || primary ? C_BG : C_TEXT, bg);
}

static void bar(int n, const char *const *labels, int primary)
{
  int w = (312-4*(n-1))/n;
  for (int i = 0; i < n; ++i)
    key(i, 4+i*(w+4), KEY_Y, w, KEY_H, labels[i], i == primary);
}

static void bar2(const char *a, const char *b)
{
  const char *const labels[] = {a, b};
  bar(2, labels, 1);
}

static void bar1(const char *a)
{
  const char *const labels[] = {a};
  bar(1, labels, -1);
}

// Two columns of large tiles below the page title.
static int tile_h(int n) { return (206-4*((n+1)/2-1))/((n+1)/2); }

// wide: the tile takes the whole row, for an odd last item.
static void tile(int id, int n, int icon, const char *text, uint16_t color, bool wide)
{
  int h = tile_h(n), w = wide ? 312 : 154, x = 4+(wide ? 0 : id%2)*158, y = 30+(id/2)*(h+4);
  bool focus = id == s->focus;
  uint16_t bg = focus ? C_TEXT : C_KEY, fg = focus ? C_BG : color;
  int font = gfx_width(text,F_L) <= 130 ? F_L : F_M;
  int tw = gfx_width(text,font), th = gfx_height(font);
  gfx_round(x, y, w, h, bg, C_BG);
  // Icon and label form one centred group.
  if (icon == I_NONE)
    gfx_text(x+(w-tw)/2, y+(h-th)/2, text, font, fg, bg);
  else if (h < 50) {
    // Low tiles: the icon stands beside the label.
    if (tw > w-46) { font = F_M; tw = gfx_width(text,font); th = gfx_height(font); }
    int left = x+(w-30-tw)/2;
    gfx_icon(left, y+(h-24)/2, icon, fg, bg);
    gfx_text(left+30, y+(h-th)/2, text, font, fg, bg);
  } else {
    int gap = h > 80 ? 8 : 2, top = y+(h-24-gap-th)/2;
    gfx_icon(x+(w-24)/2, top, icon, fg, bg);
    gfx_text(x+(w-tw)/2, top+24+gap, text, font, fg, bg);
  }
}

// Bands are picked in two steps so that every key stays large: a group
// first, then a band inside it. Indices refer to field_bands.
enum { NO_BAND = 255 };
enum { GROUPS = 4 };
static const uint8_t band_groups[GROUPS][4] = {
  {0, 1, 2, 3},                          // 160 80 60 40 m
  {4, 5, 6, 7},                          // 30 20 17 15 m
  {10, 8, 9, NO_BAND},                   // 12 10 6 m
  {11, 12, 13, NO_BAND},                 // 4 m, 2 m, 70 cm
};

static int group_size(int g)
{
  int n = 0;
  while (n < 4 && band_groups[g][n] != NO_BAND) ++n;
  return n;
}

// Full-width group keys and Back. The group of the current band is lime.
static void group_tile(int id)
{
  char text[32];
  bool focus = id == s->focus, here = false;
  int y = 30+id*42, at = 0;
  uint16_t bg = focus ? C_TEXT : C_KEY;
  if (id == GROUPS) plot_printf(text, sizeof text, "Back");
  else {
    // The last group mixes metres and centimetres, so its labels stay whole.
    bool whole = id == GROUPS-1;
    for (int k = 0; k < group_size(id); ++k) {
      const char *label = band_at(band_groups[id][k])->label;
      if (k) { text[at++] = ' '; text[at++] = '*'; text[at++] = ' '; }
      while (*label && (whole || *label != ' ')) text[at++] = *label++;
      if (band_groups[id][k] == s->band) here = true;
    }
    if (!whole) { text[at++] = ' '; text[at++] = 'm'; }
    text[at] = 0;
  }
  gfx_round(4, y, 312, 38, bg, C_BG);
  gfx_text(4+(312-gfx_width(text,F_L))/2, y+7, text, F_L,
           focus ? C_BG : id == GROUPS ? C_MUTED : here ? C_LIME : C_TEXT, bg);
}

// The bands of one group as large tiles, Back in the key row. A dot marks a
// band with a saved calibration.
static void pick_tile(int id)
{
  int n = group_size(s->group);
  if (id == n) { key(id, 4, KEY_Y, 312, KEY_H, "Back", false); return; }
  int band = band_groups[s->group][id];
  bool focus = id == s->focus;
  int x = 4+(id%2)*158, y = 30+(id/2)*83;
  const char *text = band_at(band)->label;
  uint16_t bg = focus ? C_TEXT : C_KEY;
  gfx_round(x, y, 154, 79, bg, C_BG);
  gfx_text(x+(154-gfx_width(text,F_L))/2, y+27, text, F_L,
           focus ? C_BG : band == s->band ? C_LIME : C_TEXT, bg);
  if (field_slot_ok(band_at(band),band))
    gfx_dot(x+154-13, y+13, focus ? C_BG : C_CYAN, bg);
}

static void title(const char *text, const char *right)
{
  gfx_text(12, 5, text, F_M, C_TEXT, C_BG);
  if (right)
    gfx_text(308-gfx_width(right,F_M), 5, right, F_M, C_MUTED, C_BG);
}

static void say(int y, const char *text, uint16_t color)
{
  gfx_text(12, y, text, F_M, color, C_BG);
}

// --------------------------------------------------------------- chart

typedef struct {
  uint8_t top, h, ngrid, grid[7];
  int16_t limit;      // dashed row, or -1
  int8_t mark;        // sample with a triangle on the baseline, or -1
  bool fill, pair;    // pair: two solid traces. Otherwise ys[1] is the dashed A.
  bool distance;      // cable test: one trace, no band edges, the line is at s->best
  uint16_t color[2];
} plot_t;

enum { NO_Y = INT16_MIN };

static int16_t clamp_y(float y16)
{
  if (!isfinite(y16)) return NO_Y;
  return y16 < -3000 ? -3000 : y16 > 6000 ? 6000 : (int16_t)y16;
}

// Stream 16-column strips. The tallest chart, 16 x 97, fits the shared tile.
static void plot(const plot_t *p)
{
  int i = 0, x0 = xpos(0), x1 = xpos(1), H = p->h;
  bool compare = s->compare && !p->distance;
  int traces = p->pair || compare ? 2 : 1, at = p->distance ? s->best : s->cursor;
  int prev[2] = {NO_Y, NO_Y};
  int cx = xpos(at), tx = xpos(s->target), mx = p->mark >= 0 ? xpos(p->mark) : -99;
  for (int left = 0; left < 288; left += 16) {
    for (int j = 0; j < 16; ++j) {
      int x = 26+left+j;
      bool guard = !p->distance && (x < xpos(10) || x > xpos(90));
      uint16_t base = guard ? C_SURFACE : C_BG;
      if (!p->distance && (x == xpos(10) || x == xpos(90))) base = gfx_mix(base, C_BLUE, 7);
      uint16_t line = gfx_mix(base, C_LINE, guard ? 8 : 16);
      for (int y = 0; y < H; ++y) spi_buffer[16*y+j] = base;
      for (int g = 0; g < p->ngrid; ++g) spi_buffer[16*p->grid[g]+j] = line;
      if (p->limit >= 0 && p->limit < H && x%6 < 3)
        spi_buffer[16*p->limit+j] = gfx_mix(base, C_AMBER, 11);
      if (x == tx && compare && tx != cx && !p->pair)
        for (int y = x&1; y < H; y += 2) spi_buffer[16*y+j] = gfx_mix(base, C_CYAN, 10);
      if (x == cx)
        for (int y = 0; y < H; ++y) spi_buffer[16*y+j] = gfx_mix(base, C_TEXT, 9);
      if (x < 30 || x > 310) continue;
      if (x > x1) {
        ++i;
        x0 = x1; x1 = xpos(i+1);
      }
      int a = x1-x, b = x-x0, span = x1-x0;
      // Interpolate display coordinates only. Numeric readings use samples.
      for (int t = traces-1; t >= 0; --t) {
        int ya = s->ys[t][i], yb = s->ys[t][i+1];
        if (ya == NO_Y || yb == NO_Y) { prev[t] = NO_Y; continue; }
        int yv = (a*ya+b*yb)/span;
        int from = prev[t] == NO_Y ? yv : prev[t];
        prev[t] = yv;
        bool dashed = t == 1 && !p->pair;
        if (dashed && x%6 >= 4) continue;
        uint16_t color = dashed ? C_CYAN : p->color[t];
        if (p->fill && t == 0) {
          // A soft area under the trace, strongest at the line.
          int start = (yv>>4)+1;
          for (int y = start < 0 ? 0 : start; y < H && y-start < 44; ++y) {
            // Quarter steps of the blend, ordered-dithered into whole ones.
            int fine = 22-(y-start)/2;
            int level = (fine>>2)+((fine&3) > ((x&1)*2^(y&1)*3) ? 1 : 0);
            spi_buffer[16*y+j] = gfx_mix(spi_buffer[16*y+j], color, level);
          }
        }
        int half = dashed ? 8 : 13;
        int lo = (yv < from ? yv : from)-half, hi = (yv > from ? yv : from)+half;
        for (int y = lo>>4; y <= hi>>4; ++y) {
          if (y < 0 || y >= H) continue;
          int top = y*16 > lo ? y*16 : lo, bottom = y*16+16 < hi ? y*16+16 : hi;
          spi_buffer[16*y+j] = gfx_mix(spi_buffer[16*y+j], color, bottom-top);
        }
        // Off the top of the scale: point up at the cursor.
        if (x >= cx-3 && x <= cx+3 && t == 0 && s->ys[0][at] < 0)
          for (int y = 2+abs(x-cx); y < 6; ++y) spi_buffer[16*y+j] = color;
      }
      int d = x > mx ? x-mx : mx-x;
      for (int y = H-5+d; d < 5 && y < H; ++y) spi_buffer[16*y+j] = C_TEXT;
    }
    ili9341_bulk(26+left, p->top, 16, H);
  }
  int y = s->ys[0][at];
  if (y != NO_Y && y >= 48 && y <= (H-4)*16)
    gfx_dot(cx, p->top+(y>>4), p->color[0], C_BG);
}

// ----------------------------------------------------------- live views
// Small display: each view shows one large reading, one chart and one
// sentence. Anything else belongs to another view.

static void status(void)
{
  bool bad = usable() && s->failed;
  gfx_field(190, 4, 124, ALIGN_RIGHT,
            !usable() ? "NO CAL" : bad ? "NO SIGNAL" : !s->running ? "HOLD" : s->cal ? "LIVE" : "UNCAL", F_M,
            bad ? C_CORAL : !s->cal || !s->running ? C_AMBER : C_LIME, C_BG);
}

static void live_keys(void)
{
  if (!usable()) {
    const char *const due[] = {"Menu", "Skip", "Calibrate"};
    bar(3, due, 2);
    return;
  }
  const char *const labels[] = {
    "Menu", "View",
    s->compare ? "Clear A" : "Pin A",
    s->running ? "Hold" : "Run"
  };
  bar(4, labels, s->compare ? -1 : 2);
}

static void sentence(int y, int align, const char *text, uint16_t color)
{
  gfx_field(8, y, 304, align, text, F_M, color, C_BG);
}

// A pinned sweep A compares the same frequency before and after an adjustment.
static bool compared(char *t, int n, uint16_t *color)
{
  if (!s->compare) return false;
  float now = field_swr(s->frame[s->target]), d = now-s->reference;
  char x[8], y[8], z[20];
  fmt_swr(x, sizeof x, s->reference);
  fmt_swr(y, sizeof y, now);
  *color = C_CYAN;
  if (!stable()) plot_printf(z, sizeof z, "settling");
  else if (fabsf(d) <= tolerance(s->reference)) plot_printf(z, sizeof z, "no clear change");
  else {
    plot_printf(z, sizeof z, G_DELTA " %+.2f", d);
    minus(z);
    *color = d < 0 ? C_LIME : C_CORAL;
  }
  plot_printf(t, n, "A %s " G_ARROW " %s   %s", x, y, z);
  return true;
}

static void band_labels(int y)
{
  char t[16];
  for (int k = 10; k <= 90; k += 80) {
    uint32_t f = hz(k);
    plot_printf(t, sizeof t, "%u.%03u", f/1000000, (f/1000)%1000);
    gfx_text(xpos(k)-gfx_width(t,F_S)/2, y, t, F_S, C_BLUE, C_BG);
  }
}

static void tick(int y, const char *t)
{
  int x = 23-gfx_width(t,F_S);
  gfx_text(x < 1 ? 1 : x, y-6, t, F_S, C_MUTED, C_BG);
}

// What the match means in practice: the share of transmitter power the
// load accepts at the measuring point, and the same as S-meter units (6 dB).
static int accepted(const float g[2], float *s_units)
{
  float p = 1-g[0]*g[0]-g[1]*g[1];
  if (!(p > 0.001f)) { *s_units = 5; return 0; }
  *s_units = -logf(p)*0.72382f;
  return (int)(p*100+0.5f);
}

static void tune(bool fresh)
{
  enum { TOP = 92, H = 85 };
  static const plot_t p = {TOP, H, 5, {0,21,42,63,84}, -1, -1, true, false, false, {C_LIME, C_CYAN}};
  char t[44], w[12];
  float swr = field_swr(s->frame[s->cursor]);
  uint16_t color;
  const char *word = grade(swr, &color);
  if (fresh) {
    tick(TOP, "5"); tick(TOP+42, "3"); tick(TOP+63, "2"); tick(TOP+84, "1");
    band_labels(TOP+H+3);
  }
  fmt_swr(t, sizeof t, swr);
  gfx_field(8, 28, 146, ALIGN_LEFT, t, F_XL, color, C_BG);
  fmt_mhz(t, sizeof t, hz(s->cursor));
  gfx_field(156, 34, 156, ALIGN_RIGHT, t, F_L, C_TEXT, C_BG);

  // One sentence: the change since A, or where the match is.
  int off = s->best-s->cursor;
  // The close sweep places the best point between the coarse steps.
  int near = s->near_hz ? (int)(s->near_hz-hz(s->cursor)) : 0;
  if (compared(t, sizeof t, &color)) ;
  else if (abs(near) >= 200000 && s->near_swr < swr-tolerance(swr)) {
    char at[16];
    fmt_swr(w, sizeof w, s->near_swr);
    fmt_mhz(at, sizeof at, s->near_hz);
    plot_printf(t, sizeof t, "Best %s at %s", w, at);
  } else if (!s->near_hz && (off >= 2 || off <= -2) && field_swr(s->frame[s->best]) < swr-tolerance(swr)) {
    fmt_swr(w, sizeof w, field_swr(s->frame[s->best]));
    plot_printf(t, sizeof t, "Best %s is %u kHz %s", w,
                (unsigned)((off < 0 ? -off : off)*preset()->step_hz/1000), off > 0 ? "higher" : "lower");
  } else if (s->raw) {
    // Without calibration the number is only a rough guide. Say so.
    plot_printf(t, sizeof t, "Uncalibrated, rough reading");
    color = C_AMBER;
  } else if (swr <= 6) {
    float su;
    plot_printf(t, sizeof t, "%s * %d%% of power accepted", word, accepted(s->frame[s->cursor], &su));
  } else plot_printf(t, sizeof t, "%s", word);
  sentence(68, ALIGN_LEFT, t, color);

  for (int i = 0; i < FIELD_POINTS; ++i) {
    s->ys[0][i] = clamp_y((5-field_swr(s->frame[i]))*((H-1)*4));
    s->ys[1][i] = s->ref[i] ? clamp_y((500-s->ref[i])*((H-1)*4)/100) : NO_Y;
  }
  plot_t q = p;
  q.limit = (int16_t)((5-limit())*(H-1)/4);
  q.mark = s->best;
  plot(&q);
}

static int16_t band_y(float swr)
{
  static const float ticks[] = {1.0f, 1.2f, 1.5f, 2.0f, 3.0f, 5.0f, 10.0f};
  if (!isfinite(swr)) return NO_Y;
  for (int i = 0; i < 6; i++)
    if (swr <= ticks[i+1])
      return (int16_t)((90-15*i-15*(swr-ticks[i])/(ticks[i+1]-ticks[i]))*16);
  return -64;
}

static void band(bool fresh)
{
  enum { TOP = 58, H = 91 };
  static const plot_t p = {TOP, H, 7, {0,15,30,45,60,75,90}, -1, -1, true, false, false, {C_LIME, C_CYAN}};
  static const char *const ticks[] = {"10","5","3","2","1.5","1.2","1"};
  char t[48], w[12];
  float swr = field_swr(s->frame[s->cursor]);
  uint16_t color;
  grade(swr, &color);
  if (fresh) {
    for (int i = 0; i < 7; ++i) tick(TOP+15*i, ticks[i]);
    band_labels(TOP+H+3);
  }
  fmt_mhz(t, sizeof t, hz(s->cursor));
  gfx_field(8, 29, 170, ALIGN_LEFT, t, F_L, C_TEXT, C_BG);
  fmt_swr(w, sizeof w, swr);
  plot_printf(t, sizeof t, "SWR %s", w);
  gfx_field(180, 29, 132, ALIGN_RIGHT, t, F_L, color, C_BG);

  for (int i = 0; i < FIELD_POINTS; ++i) {
    s->ys[0][i] = band_y(field_swr(s->frame[i]));
    s->ys[1][i] = s->ref[i] ? band_y(s->ref[i]*0.01f) : NO_Y;
  }
  plot_t q = p;
  q.limit = band_y(limit())>>4;
  q.mark = s->summary.min_index;
  plot(&q);

  // One sentence: how well the band is covered, or where to look instead.
  color = C_TEXT;
  if (compared(t, sizeof t, &color)) ;
  else if (s->stable_edge) {
    plot_printf(t, sizeof t, s->summary.widen ? "Still falling beyond the sweep" :
                s->summary.edge < 0 ? G_LEFT " Better match below the band" :
                "Better match above the band " G_RIGHT);
    color = C_AMBER;
  } else {
    int inside = 0;
    for (int i = 10; i <= 90; ++i)
      if (field_swr(s->frame[i]) <= limit()) ++inside;
    fmt_swr(w, sizeof w, s->summary.min_swr);
    plot_printf(t, sizeof t, "Min %s, " G_LE "%.1f on %d%% of band", w, limit(), (inside*100+40)/81);
    if (inside == 81) color = C_LIME;
  }
  sentence(170, ALIGN_LEFT, t, color);
}

// A unique interior feature is required. Repeated zero samples, a flat
// minimum and a second candidate do not establish an unambiguous mode.
static uint32_t feature(const float a[][2], int profile)
{
  uint32_t hit=0;
  for (int i=1;i<100;++i) {
    uint32_t f=0;
    if (profile==WIRE_DIPOLE) {
      // Im(Z) = 2*Z0*Im(gamma)/|1-gamma|^2, so the signs are identical.
      if (a[i-1][1]<0 && a[i][1]>=0 && a[i+1][1]>a[i][1]) {
        float r, left, right;
        if (!field_impedance(a[i-1],&r,&left) || !field_impedance(a[i],&r,&right))
          return 0;
        f=hz(i-1)+(uint32_t)(preset()->step_hz*(-left)/(right-left)+0.5f);
      }
    } else {
      float mid=field_swr(a[i]);
      if (mid<field_swr(a[i-1]) && mid<field_swr(a[i+1]))
        f=hz(i);
    }
    if (f && hit) return 0;
    if (f) hit=f;
  }
  return hit;
}

static void rx(bool fresh)
{
  enum { TOP = 58, H = 91 };
  static const plot_t p = {TOP, H, 5, {0,22,45,68,90}, -1, -1, false, true, false, {C_LIME, C_CYAN}};
  char t[44];
  float r = 0, x = 0;
  bool ok = field_impedance(s->frame[s->cursor], &r, &x);
  if (fresh) {
    tick(TOP, "300"); tick(TOP+45, "0");
    band_labels(TOP+H+3);
  }
  fmt_mhz(t, sizeof t, hz(s->cursor));
  gfx_field(8, 32, 96, ALIGN_LEFT, t, F_M, C_TEXT, C_BG);
  plot_printf(t, sizeof t, ok ? "R %.1f" : "R ...", r);
  gfx_field(104, 29, 100, ALIGN_RIGHT, t, F_L, C_LIME, C_BG);
  plot_printf(t, sizeof t, ok ? "X %+.1f" : "X ...", x);
  minus(t);
  gfx_field(206, 29, 106, ALIGN_RIGHT, t, F_L, C_CYAN, C_BG);

  for (int i = 0; i < FIELD_POINTS; ++i) {
    float ri, xi;
    bool v = field_impedance(s->frame[i], &ri, &xi);
    s->ys[0][i] = v ? clamp_y((300-ri)*((H-1)*16)/600) : NO_Y;
    s->ys[1][i] = v ? clamp_y((300-xi)*((H-1)*16)/600) : NO_Y;
  }
  plot(&p);
  tick(TOP+86, G_MINUS "300"); // a little wider than the margin

  // Resonance in the plain sense: reactance crosses zero going upward.
  uint32_t f = s->stale ? 0 : feature(s->frame, WIRE_DIPOLE);
  if (f) {
    char at[16];
    fmt_mhz(at, sizeof at, f);
    plot_printf(t, sizeof t, "Resonant (X = 0) at %s", at);
  } else plot_printf(t, sizeof t, "No single X = 0 in this sweep");
  sentence(170, ALIGN_LEFT, t, f ? C_TEXT : C_MUTED);
}

static void meter(bool fresh)
{
  static const char *const ticks[] = {"1","1.2","1.5","2","3","5","10"};
  static const uint16_t zone[] = {C_LIME, C_LIME, C_LIME, C_AMBER, C_CORAL, C_CORAL};
  char t[44];
  const float *g = s->frame[s->cursor];
  float swr = field_swr(g);
  uint16_t color;
  const char *word = grade(swr, &color);
  if (fresh)
    for (int i = 0; i < 7; ++i)
      gfx_text(16+48*i-gfx_width(ticks[i],F_S)/2, 143, ticks[i], F_S, C_MUTED, C_BG);
  fmt_mhz(t, sizeof t, hz(s->cursor));
  gfx_field(60, 28, 200, ALIGN_CENTER, t, F_L, C_TEXT, C_BG);
  fmt_swr(t, sizeof t, swr);
  gfx_field(60, 55, 200, ALIGN_CENTER, t, F_XL, color, C_BG);
  uint16_t tone = color;
  if (compared(t, sizeof t, &tone)) ;
  else if (s->raw) { plot_printf(t, sizeof t, "Uncalibrated, rough reading"); tone = C_AMBER; }
  else plot_printf(t, sizeof t, swr <= 6 ? "%s match" : "%s", word);
  sentence(95, ALIGN_CENTER, t, tone);

  // Segmented scale with the usual expanded low end. Three 96 x 20 tiles.
  int at = 16+(90*16-band_y(swr < 10 ? swr : 10))*288/(90*16);
  for (int left = 0; left < 288; left += 96) {
    for (int y = 0; y < 20; ++y)
      for (int j = 0; j < 96; ++j) {
        int x16 = left+j, seg = x16/48;
        bool body = y >= 4 && y < 16 && x16%48 < 46;
        uint16_t c = body ? gfx_mix(C_BG, zone[seg], x16+16 <= at ? 16 : 5) : C_BG;
        int d = x16+16-at;
        if (d >= -1 && d <= 1) c = C_TEXT;
        spi_buffer[96*y+j] = c;
      }
    ili9341_bulk(16+left, 120, 96, 20);
  }
  float su;
  int pct = accepted(g, &su);
  // The share is what the connected cable or antenna takes in. Through a lossy
  // cable calibrated at the radio end it hides a poor antenna, so not "to antenna".
  // Loss in dB, not S-units: those are 6 dB only by convention, few receivers follow it.
  if (su*6 < 0.05f) plot_printf(t, sizeof t, "%d%% accepted * 0 dB", pct);
  else plot_printf(t, sizeof t, "%d%% accepted * " G_MINUS "%.1f dB", pct, su*6);
  gfx_field(8, 164, 304, ALIGN_CENTER, t, F_L, C_TEXT, C_BG);
}

// Return loss: the same match as SWR, in dB. 20 dB is SWR 1.22, 10 dB about SWR 1.9.
static float rloss(const float g[2])
{
  float m = g[0]*g[0]+g[1]*g[1];
  if (!isfinite(m)) return NAN;
  return m >= 1 ? 0 : m < 1e-5f ? 50 : -10*log10f(m);
}

static float rl_of_swr(float swr) { return -20*log10f((swr-1)/(swr+1)); }

static int16_t rl_y(float rl, int h)
{
  if (isnan(rl)) return NO_Y;
  return clamp_y((rl < 30 ? rl : 30)*((h-1)*16)/30);
}

static void fmt_rl(char *t, int n, float rl)
{
  if (!(rl < 40)) plot_printf(t, n, ">40");
  else plot_printf(t, n, "%.1f", rl);
}

static void rl(bool fresh)
{
  enum { TOP = 92, H = 85 };           // 0 dB at the top, 30 dB at the bottom: a dip is a match
  static const plot_t p = {TOP, H, 4, {0,28,56,84}, -1, -1, true, false, false, {C_LIME, C_CYAN}};
  char t[44], w[12];
  const float *g = s->frame[s->cursor];
  float swr = field_swr(g), loss = rloss(g);
  uint16_t color;
  grade(swr, &color);
  if (fresh) {
    tick(TOP, "0"); tick(TOP+28, "10"); tick(TOP+56, "20"); tick(TOP+84, "30");
    band_labels(TOP+H+3);
  }
  // The large font has digits only: the unit follows in the next size.
  fmt_rl(t, sizeof t, loss);
  gfx_field(8, 28, 146, ALIGN_LEFT, t, F_XL, color, C_BG);
  gfx_text(8+gfx_width(t, F_XL)+6, 39, "dB", F_L, color, C_BG);
  fmt_mhz(t, sizeof t, hz(s->cursor));
  gfx_field(156, 34, 156, ALIGN_RIGHT, t, F_L, C_TEXT, C_BG);

  // One sentence: the change since A, or the same reading as SWR and power.
  if (compared(t, sizeof t, &color)) ;
  else if (s->raw) {
    plot_printf(t, sizeof t, "Uncalibrated, rough reading");
    color = C_AMBER;
  } else {
    float su;
    fmt_swr(w, sizeof w, swr);
    plot_printf(t, sizeof t, "Same as SWR %s * %d%% accepted", w, accepted(g, &su));
    color = C_TEXT;
  }
  sentence(68, ALIGN_LEFT, t, color);

  for (int i = 0; i < FIELD_POINTS; ++i) {
    float v = rloss(s->frame[i]);
    s->ys[0][i] = rl_y(v, H);
    s->ys[1][i] = s->ref[i] ? rl_y(rl_of_swr(s->ref[i]*0.01f), H) : NO_Y;
  }
  plot_t q = p;
  q.limit = (int16_t)(rl_of_swr(limit())*(H-1)/30);
  q.mark = s->best;
  plot(&q);
}

static void card(const char *head, uint16_t color, const char *a, const char *b)
{
  gfx_round(8, 34, 304, 152, C_SURFACE, C_BG);
  gfx_text(22, 52, head, F_L, color, C_SURFACE);
  gfx_text(22, 96, a, F_M, C_TEXT, C_SURFACE);
  gfx_text(22, 120, b, F_M, C_TEXT, C_SURFACE);
}

// Repaint the body of a live view. A full repaint also draws the frame.
static void view(bool full)
{
  if (full) {
    ili9341_fill(0, 0, 320, 240, C_BG);
    gfx_round(4, 3, 62, 22, C_KEY, C_BG);
    gfx_text(4+(62-gfx_width(preset()->label,F_M))/2, 4, preset()->label, F_M, C_TEXT, C_KEY);
    live_keys();
  }
  status();
  int want = !usable() ? SHOW_CAL : s->failed ? SHOW_FAIL : !s->valid ? SHOW_WAIT : SHOW_DATA;
  bool fresh = full || want != s->shown;
  if (fresh && !full) ili9341_fill(0, BODY_Y, 320, BODY_H, C_BG);
  s->shown = want;
  switch (want) {
  case SHOW_CAL:
    if (!fresh) return;
    card("Not calibrated", C_AMBER, "One pass with OPEN, SHORT and", "50 " G_OHM " LOAD covers all bands.");
    return;
  case SHOW_FAIL:
    if (!fresh) return;
    card("No valid reading", C_CORAL, "Check the cable and connectors.", "If it stays, calibrate again.");
    return;
  case SHOW_WAIT:
    if (fresh) gfx_text(12, 96, "Measuring...", F_M, C_MUTED, C_BG);
    return;
  }
  switch (s->page) {
  case TUNE: tune(fresh); break;
  case BAND: band(fresh); break;
  case RX: rx(fresh); break;
  case RLOSS: rl(fresh); break;
  default: meter(fresh); break;
  }
}

// --------------------------------------------------------------- pages

static const char *const profiles[]={"Dipole","EFHW","Random","Back"};
static const char *const digits[]={"1","2","3","4","5","6","7","8","9","Del","0","OK"};

// The scan list shows four bands per page, best first.
enum { SCAN_ROWS = 4, SCAN_PAGES = (FIELD_BAND_COUNT+SCAN_ROWS-1)/SCAN_ROWS };

static int scan_rows(void)
{
  int n = FIELD_BAND_COUNT-SCAN_ROWS*s->step;
  return n > SCAN_ROWS ? SCAN_ROWS : n;
}

// One band of the scan: name, lowest SWR in the band, where it is, and what
// it takes to use it. A leading ~ marks a band measured without calibration.
static void scan_row(int id)
{
  static const char *const words[] = {"Tuned", "Rig tuner", "Ext tuner", "No match"};
  static const uint16_t colors[] = {C_LIME, C_CYAN, C_AMBER, C_CORAL};
  int b = s->order[SCAN_ROWS*s->step+id], y = 30+41*id, at = s->scan_at[b] & 127;
  bool focus = id == s->focus;
  uint16_t bg = focus ? C_TEXT : C_KEY;
  char t[16], v[8];
  gfx_round(4, y, 312, 38, bg, C_BG);
  gfx_text(14, y+10, band_at(b)->label, F_M, focus ? C_BG : C_TEXT, bg);
  if (!s->scan_swr[b]) {
    gfx_text(306-gfx_width("No reading",F_M), y+10, "No reading", F_M, focus ? C_BG : C_MUTED, bg);
    return;
  }
  float swr = s->scan_swr[b]/100.0f;
  int kind = field_tuner_class(swr, limit());
  uint16_t fg = focus ? C_BG : colors[kind];
  fmt_swr(v, sizeof v, swr);
  plot_printf(t, sizeof t, "%s%s", s->scan_at[b] & 128 ? "~" : "", v);
  gfx_text(72, y+5, t, F_L, fg, bg);
  // A lowest point on the band edge means the dip itself lies outside.
  uint32_t f = band_at(b)->start_hz+at*band_at(b)->step_hz;
  plot_printf(t, sizeof t, "%s%u.%03u", at == 10 ? "<" : at == 90 ? ">" : "", f/1000000, (f/1000)%1000);
  gfx_text(152, y+10, t, F_M, focus ? C_BG : C_MUTED, bg);
  gfx_text(306-gfx_width(words[kind],F_M), y+10, words[kind], F_M, fg, bg);
}

static void scan_progress(void)
{
  char t[32];
  plot_printf(t, sizeof t, "%s", band_at(s->count)->label);
  gfx_field(12, 52, 200, ALIGN_LEFT, t, F_L, C_LIME, C_BG);
  plot_printf(t, sizeof t, "%u / %u", s->count+1, FIELD_BAND_COUNT);
  gfx_field(228, 5, 80, ALIGN_RIGHT, t, F_M, C_MUTED, C_BG);
  ili9341_fill(12, 100, 296, 6, C_KEY);
  if (s->count) ili9341_fill(12, 100, 296*s->count/FIELD_BAND_COUNT, 6, C_LIME);
}

// ---------------------------------------------------------- cable test
// Distance to the strongest reflection, which is the end of the cable or a
// break, and to the first clear reflection before it.

static int velocity(void)
{
  int v = field_prefs()->vf;
  return v >= 50 && v <= 99 ? v : 66;
}

static void cable_page(bool fresh)
{
  enum { TOP = 92, H = 85 };
  static const uint16_t scales[] = {500, 1000, 2000, 5000, 10000};
  static const plot_t p = {TOP, H, 3, {0,42,84}, -1, -1, true, false, true, {C_LIME, C_CYAN}};
  const field_cable_t *c = &s->pipe;
  float unit = field_cable_cm(velocity());
  char t[44];
  if (fresh) {
    title("Cable", 0);
    tick(TOP, "1"); tick(TOP+42, ".5"); tick(TOP+84, "0");
  }
  bool bad = s->failed;
  gfx_field(190, 4, 124, ALIGN_RIGHT, bad ? "NO SIGNAL" : s->cal ? "LIVE" : "UNCAL", F_M,
            bad ? C_CORAL : s->cal ? C_LIME : C_AMBER, C_BG);
  bool found = c->kind >= FIELD_CABLE_OPEN;
  int cm = (int)(c->end*unit+0.5f), fault = c->fault < 0 ? -1 : (int)(c->fault*unit+0.5f);
  uint16_t color = C_AMBER;
  if (found) plot_printf(t, sizeof t, "%d", cm);
  else plot_printf(t, sizeof t, "__");
  int w = gfx_width(t, F_XL);
  gfx_field(8, 28, 150, ALIGN_LEFT, t, F_XL, fault >= 0 ? C_TEXT : C_LIME, C_BG);
  gfx_text(8+w+6, 39, "cm", F_L, C_TEXT, C_BG);
  // Without calibration the phase does not tell an open from a short.
  bool sure = found && s->cal;
  gfx_field(206, 34, 106, ALIGN_RIGHT, !sure || c->kind == FIELD_CABLE_PARTIAL ? "" :
            c->kind == FIELD_CABLE_OPEN ? "Open" : "Short", F_L, C_TEXT, C_BG);

  if (bad) plot_printf(t, sizeof t, "No valid reading");
  else if (!c->kind) { plot_printf(t, sizeof t, "Measuring..."); color = C_MUTED; }
  else if (!found) plot_printf(t, sizeof t, "No reflection. Leave the far end open.");
  else if (fault >= 0) { plot_printf(t, sizeof t, "Problem at %d cm, before the end", fault); color = C_CORAL; }
  else if (!s->cal) plot_printf(t, sizeof t, "Uncalibrated, rough reading");
  else {
    plot_printf(t, sizeof t, cm < 3 ? "Nothing connected" :
                c->kind == FIELD_CABLE_OPEN ? "End of the cable, or a break" :
                c->kind == FIELD_CABLE_SHORT ? "Shorted end, or a short circuit" :
                "Partial reflection: load or damage");
    color = C_TEXT;
  }
  sentence(68, ALIGN_LEFT, t, color);
  if (bad || !c->kind) return;

  // The shortest scale that leaves room after the end.
  int k = 0;
  while (k < 4 && cm*5 > scales[k]*4) ++k;
  int full = scales[k];
  for (int i = 0; i < FIELD_POINTS; ++i) {
    float bin = i*full/(100*unit);
    s->ys[0][i] = bin > FIELD_CABLE_BINS ? NO_Y : clamp_y((1-field_cable_at(s->wave, bin, NULL))*((H-1)*16));
  }
  plot_t q = p;
  s->best = cm*100/full > 100 ? 100 : cm*100/full;
  if (fault >= 0) q.mark = fault*100/full;
  plot(&q);
  gfx_text(xpos(0), TOP+H+3, "0", F_S, C_BLUE, C_BG);
  plot_printf(t, sizeof t, "%d", full/2);
  gfx_field(xpos(50)-20, TOP+H+3, 40, ALIGN_CENTER, t, F_S, C_BLUE, C_BG);
  plot_printf(t, sizeof t, "%d cm", full);
  gfx_field(250, TOP+H+3, 62, ALIGN_RIGHT, t, F_S, C_BLUE, C_BG);
}

static int buttons(void)
{
  switch (s->page) {
  case MENU: return 7;
  case CABLE: return 3;
  case BANDS: return GROUPS+1;
  case BANDSEL: return group_size(s->group)+1;
  case SYSTEM: return 6;
  case PROFILES: return 4;
  case LENGTH: return 12;
  case SCANNED: return scan_rows()+3;
  case ACQUIRE: case CONNECT: case SAMPLING: case REJECT: case REMOTE: case SCAN: return 1;
  case STANDARDS: case EFFECT: case SETUP: case RESULT: case CONFIRM: return 2;
  default: return usable() ? 4 : 3;
  }
}

static void result_page(void)
{
  const field_wire_result_t *r=&s->result;
  char text[40];
  static const char *const messages[]={
    "Check signal","Check calibration","Check setup","Target outside band",
    "Repeat from A","No unique feature","Unstable, retry","Check fundamental",
    "Close to target","Below 1 cm","Shift too small","Wrong way, restore",
    "Check geometry","Restore previous span","Check other bands",
    "Check high impedance","Check tuner range"
  };
  title(profiles[s->request.profile-1], s->second ? "trial B" : "baseline A");
  if (r->status==WIRE_TRIAL) {
    int cm=r->trial_cm;
    plot_printf(text,sizeof text,"%s %d cm",cm>0?"Extend":"Fold back",cm>0?cm:-cm);
    gfx_text(12,36,text,F_L,C_LIME,C_BG);
    say(68,r->ends==2?"on EACH leg":"at the free end only",C_TEXT);
    say(94,"Trial only. Do not cut.",C_AMBER);
    if (r->ends==1) say(120,"Recheck the upper bands after.",C_TEXT);
  } else {
    gfx_text(12,36,messages[r->status],F_L,C_AMBER,C_BG);
    if (r->status==WIRE_CHECK_HIGH_Z || r->status==WIRE_CHECK_TUNER) {
      plot_printf(text,sizeof text,"R %.1f   X %+.1f " G_OHM,r->r,r->x);
      minus(text);
      say(68,text,C_TEXT);
      say(94,"Keep the return path fixed.",C_TEXT);
    }
  }
  if (r->swr>=1 && r->swr<100 && (!s->second || s->baseline.swr<100)) {
    if (s->second) plot_printf(text,sizeof text,"SWR %.2f " G_ARROW " %.2f",s->baseline.swr,r->swr);
    else plot_printf(text,sizeof text,"Target SWR %.2f",r->swr);
    gfx_text(12,156,text,F_L,C_CYAN,C_BG);
  }
}

static void controls(void)
{
  char t[32];
  switch (s->page) {
  case MENU:
    tile(0,7,I_BAND,"Band",C_TEXT,false);
    tile(1,7,I_SCAN,"Scan",C_TEXT,false);
    tile(2,7,I_CAL,"Calibrate",s->cal?C_TEXT:C_AMBER,false);
    tile(3,7,I_WIRE,"Wire",C_TEXT,false);
    tile(4,7,I_CABLE,"Cable",C_TEXT,false);
    tile(5,7,I_SYSTEM,"System",C_TEXT,false);
    tile(6,7,I_BACK,"Back",C_MUTED,true);
    break;
  case BANDS:
    for (int i=0;i<=GROUPS;++i) group_tile(i);
    break;
  case BANDSEL:
    for (int i=0;i<=group_size(s->group);++i) pick_tile(i);
    break;
  case SYSTEM:
    tile(0,6,I_TOUCH,"Touch",C_TEXT,false);
    plot_printf(t,sizeof t,"Limit " G_LE " %.1f",limit());
    tile(1,6,I_LIMIT,t,C_TEXT,false);
    tile(2,6,I_UPDATE,s->step?"Tap again":"Update",s->step?C_AMBER:C_TEXT,false);
    tile(3,6,I_PC,"PC control",C_TEXT,false);
    {
      const field_band_t *b=band_at(FIELD_UHF);
      plot_printf(t,sizeof t,"%u_%u MHz",(b->start_hz+10*b->step_hz)/1000000,(b->start_hz+90*b->step_hz)/1000000);
    }
    tile(4,6,I_BAND,t,C_TEXT,false);
    tile(5,6,I_BACK,"Back",C_MUTED,false);
    break;
  case CABLE:
    plot_printf(t,sizeof t,"VF 0.%u",velocity());
    { const char *const labels[]={"Back",t,"Calibrate"}; bar(3,labels,s->cal?-1:2); }
    break;
  case SCAN: bar1("Cancel"); break;
  case SCANNED: {
    static const char *const keys[]={"Back","More","Rescan"};
    int rows=scan_rows();
    for (int i=0;i<rows;++i) scan_row(i);
    for (int i=0;i<3;++i) key(rows+i,4+i*105,KEY_Y,102,KEY_H,keys[i],false);
    break;
  }
  case PROFILES:
    for (int i=0;i<4;++i) tile(i,4,I_DIPOLE+(i<3?i:I_BACK-I_DIPOLE),profiles[i],i==3?C_MUTED:C_TEXT,false);
    break;
  case LENGTH:
    for (int i=0;i<12;++i)
      key(i,4+i%3*105,34+i/3*51,102,47,i==9 && !s->request.length_cm ? "Back" : digits[i],i==11);
    break;
  case STANDARDS: bar2("Cancel",s->step==2?"Capture, save":"Capture"); break;
  case CONFIRM: bar2("Yes","Cancel"); break;
  case CONNECT: bar1("Done"); break;
  case SAMPLING: bar1("Skip"); break;
  case EFFECT: bar2("Retry","Done"); break;
  case ACQUIRE: bar1("Cancel"); break;
  case SETUP: bar2("Cancel","Confirmed"); break;
  case RESULT: bar2("Done",s->result.status==WIRE_TRIAL?"Measure B":"New trial"); break;
  case REJECT: bar1("OK"); break;
  case REMOTE: bar1("Return to the analyzer"); break;
  default: live_keys(); break;
  }
}

static void length_value(void)
{
  char t[16];
  plot_printf(t,sizeof t,"%u",s->request.length_cm);
  gfx_field(196,3,88,ALIGN_RIGHT,s->request.length_cm?t:"",F_L,C_LIME,C_BG);
  gfx_text(288,7,"cm",F_M,C_MUTED,C_BG);
}

static void render(void)
{
  char text[44];
  if (live()) { view(true); return; }
  ili9341_fill(0,0,320,240,C_BG);
  switch (s->page) {
  case MENU: title("Menu",preset()->label); break;
  case BANDS: case BANDSEL: title("Band",0); break;
  case SYSTEM: title("System",field_version); break;
  case PROFILES: title("Wire helper",0); break;
  case STANDARDS: {
    static const char *const names[]={"OPEN","SHORT",("LOAD 50 " G_OHM)};
    plot_printf(text,sizeof text,"%u / 3",s->step+1);
    title(s->cable?"Calibrate cable test":"Calibrate all bands",text);
    for (int i=0;i<3;++i)
      ili9341_fill(12+100*i,33,96,4,i<s->step?C_CYAN:i==s->step?C_LIME:C_KEY);
    gfx_text(12,52,names[s->step],F_L,C_LIME,C_BG);
    say(90,s->cable?"Fit it where the cable will be":"Fit it at the antenna end",C_TEXT);
    say(114,s->cable?"connected.":"of the feed cable.",C_TEXT);
    if (s->failed) {
      if (s->cable) plot_printf(text,sizeof text,"That did not work. Start again.");
      else plot_printf(text,sizeof text,"%s did not work. Start again.",band_at(s->count)->label);
      say(150,text,C_CORAL);
    }
    else say(150,s->step<2?"Cancel keeps the old calibration.":"This replaces the old calibration.",C_MUTED);
    break;
  }
  case CONFIRM:
    title(s->cable?"Calibrate cable test":"Calibrate all bands",0);
    say(44,"Are you sure you want to calibrate?",C_AMBER);
    say(84,"You need OPEN, SHORT and LOAD.",C_TEXT);
    say(118,"The old calibration stays until",C_MUTED);
    say(142,"all three are measured.",C_MUTED);
    break;
  case CONNECT:
    title("Calibrate","all bands");
    gfx_text(12,36,"Saved",F_L,C_LIME,C_BG);
    say(72,"Now connect the antenna",C_TEXT);
    say(96,"at the same cable end.",C_TEXT);
    break;
  case SAMPLING:
    title("Calibration effect",0);
    say(44,"Reading the antenna with the old",C_TEXT);
    say(68,"and the new correction.",C_TEXT);
    say(110,"Keep the setup still.",C_MUTED);
    break;
  case EFFECT: {
    fmt_mhz(text,sizeof text,hz(FIELD_CENTER));
    title("Calibration effect",text);
    if (s->failed) {
      gfx_text(12,52,"No comparison",F_L,C_AMBER,C_BG);
      say(90,"Check the signal and retry.",C_TEXT);
    } else {
      float old=s->effect.before[2], now=s->recent[2], delta=now-old;
      // Require three changes beyond the repeatability band in one direction.
      bool changed=true;
      for (int i=0;i<3;++i) {
        float a=s->effect.before[i], b=s->recent[i];
        float shift=delta>0?b-a:a-b;
        if (shift<=0.05f || shift<=(a<b?a:b)*0.03f) changed=false;
      }
      say(34,s->effect.previous?"Previous":"Uncorrected",C_MUTED);
      gfx_text(168,34,"New",F_M,C_CYAN,C_BG);
      plot_printf(text,sizeof text,"%.2f",old);
      gfx_text(12,58,text,F_XL,C_MUTED,C_BG);
      plot_printf(text,sizeof text,"%.2f",now);
      gfx_text(168,58,text,F_XL,C_CYAN,C_BG);
      if (fabsf(delta)<0.005f) delta=0;
      plot_printf(text,sizeof text,"%s   %+.2f",changed?"Clear change":"No clear change",delta);
      minus(text);
      say(108,text,changed?C_AMBER:C_LIME);
      say(140,"Antenna SWR, same raw reading.",C_MUTED);
    }
    break;
  }
  case ACQUIRE:
    title("Measuring the wire",0);
    say(44,"Three sweeps.",C_TEXT);
    say(68,"Keep the setup still.",C_TEXT);
    break;
  case LENGTH:
    title(s->second?"B: new total":"A: total length",0);
    length_value();
    break;
  case SETUP:
    plot_printf(text,sizeof text,"%u cm",s->request.length_cm);
    title(profiles[s->request.profile-1],text);
    fmt_mhz(text,sizeof text,hz(s->cursor));
    gfx_text(12,34,text,F_L,C_LIME,C_BG);
    if (s->request.profile==WIRE_DIPOLE) {
      say(70,"Length is both legs combined.",C_TEXT);
      say(94,"Measured at the feed point.",C_TEXT);
    } else if (s->request.profile==WIRE_EFHW) {
      say(70,"Unloaded wire on its fundamental.",C_TEXT);
      say(94,"Measured at the transformer input.",C_TEXT);
    } else {
      say(70,"Tuner bypassed.",C_TEXT);
      say(94,"Measured at the tuner output.",C_TEXT);
    }
    say(134,"Same height and feed as in use?",C_AMBER);
    break;
  case RESULT: result_page(); break;
  case SCAN:
    title("Band scan",0);
    say(34,"Measuring",C_MUTED);
    scan_progress();
    say(124,"Keep the antenna connected.",C_TEXT);
    break;
  case SCANNED:
    plot_printf(text,sizeof text,"%u / %u",s->step+1,SCAN_PAGES);
    title("Lowest SWR per band",text);
    break;
  case CABLE: cable_page(true); break;
  case REJECT:
    title("Wire helper",0);
    say(44,s->cal?"Put the target inside the band":"Calibrate this band first.",C_TEXT);
    if (s->cal) say(68,"edges, on a steady reading.",C_TEXT);
    break;
  case REMOTE:
    gfx_round(8,8,304,178,C_SURFACE,C_BG);
    gfx_text(22,30,"USB control",F_L,C_CYAN,C_SURFACE);
    gfx_text(22,78,"A computer drives the sweep.",F_M,C_TEXT,C_SURFACE);
    gfx_text(22,102,"Screen readings are paused.",F_M,C_TEXT,C_SURFACE);
    break;
  }
  controls();
}

static void show(enum page page)
{
  s->page=page;
  if (page<=RLOSS) {
    s->view=page;
    if (field_prefs()->view!=page) { field_prefs()->view=page; settle(); }
  }
  s->focus=-1;
  render();
}

// Fresh readings only. Nothing measured before a change may be shown or pinned.
static void fresh_start(void)
{
  s->valid=s->failed=s->stable_edge=s->stale=false;
  s->repeats=s->spots=s->fine=0;
  s->near_hz=0;
  s->running=true;
  memset(&s->history,0,sizeof s->history);
}

static void golive(void)
{
  if (s->cable) {                      // give the sweep back to the band in use
    s->cable=false;
    s->cal=field_select_grid(preset(),s->band);
  }
  fresh_start();
  show(s->view);
}

static void enter_band(int id)
{
  field_prefs_t *p=field_prefs();
  s->band=id;
  ++s->generation;
  s->compare=false;
  memset(s->ref,0,sizeof s->ref);
  s->cursor=s->target=p->cursor[id]<=100?p->cursor[id]:FIELD_CENTER;
  s->cal=field_select_grid(preset(),id);
  s->raw=!s->cal && (p->skip>>id & 1);
}

static void start_cable(void)
{
  s->cable=true;
  s->valid=s->failed=false;            // the band sweep in frame is overwritten
  s->pipe=(field_cable_t){0};
  s->cal=field_select_grid(&field_cable_grid,FIELD_CABLE_SLOT);
  show(CABLE);
}

static void set_velocity(int v)
{
  field_prefs()->vf=v<50?50:v>99?99:v;
  settle();
  cable_page(false);
  controls();
}

void field_open(void)
{
  field_prefs_t *p=field_prefs();
  bool resume=s && s->page==REMOTE;
  int at=resume?s->view:TUNE;
  s=field_workspace();
  if (!resume) {
    memset(s,0,sizeof *s);
    if (p->tag!=FIELD_PREFS_TAG || p->band>=FIELD_BAND_COUNT) {
      memset(p,0,sizeof *p);
      p->tag=FIELD_PREFS_TAG;
      p->band=5;                       // 20 m
      memset(p->cursor,FIELD_CENTER,sizeof p->cursor);
    }
  }
  if (!resume && p->view<=RLOSS) at=p->view;
  field_active=true;
  enter_band(resume?s->band:p->band);
  s->view=at;
  golive();
}

void field_close(void)
{
  if (!field_active) return;
  if (s->page==STANDARDS && s->step)
    field_cancel_cal();
  field_active=false;
  show(REMOTE);
}

bool field_running(void)
{
  if (s->page==SCAN || s->page==CABLE) return true;
  if (!usable()) return false;
  return (live() && s->running) || s->page==SAMPLING || s->page==ACQUIRE;
}

int field_spot(void)
{
  return s->page==METER && s->running && usable() ? s->cursor : -1;
}

int field_fine(void)
{
  return s->fine && live() && s->page!=METER ? s->fine-1 : -1;
}

static void wire_frame(const float a[][2])
{
  field_wire_sweep_t *v=&s->observations[s->count++];
  *v=(field_wire_sweep_t){.generation=s->generation};
  field_summary_t summary;
  if (field_analyze(a,10,90,&summary) && field_impedance(a[s->cursor],&v->r,&v->x)) {
    v->swr=field_swr(a[s->cursor]);
    if (s->request.profile!=WIRE_RANDOM) {
      v->feature_hz=feature(a,s->request.profile);
      // Reuse an identity only within the neighborhood of A. A larger
      // jump could be a different resonance and needs a fresh baseline.
      if (v->feature_hz) {
        uint32_t f=v->feature_hz, prior=s->baseline.feature_hz;
        uint32_t shift=f>prior ? f-prior : prior-f;
        if (!s->second)
          v->feature_id=1;
        else if (shift<=12*preset()->step_hz)
          v->feature_id=s->baseline.feature_id;
      }
    }
  }
  if (s->count==3) {
    s->result=field_wire_evaluate(&s->request,s->observations,s->second?&s->baseline:NULL);
    show(RESULT);
  }
}

// The band scan steps the sweep through every band grid, one sweep each,
// using each band's own calibration where there is one.
static void scan_select(int b)
{
  s->scan_at[b]=field_select_grid(band_at(b),b)?0:128;
}

static void start_scan(void)
{
  memset(s->scan_swr,0,sizeof s->scan_swr);
  s->count=0;
  scan_select(0);
  show(SCAN);
}

// Give the sweep back to the band in use.
static void end_scan(void)
{
  s->cal=field_select_grid(preset(),s->band);
}

static void scan_frame(const float a[][2])
{
  float swr;
  int at, b=s->count;
  if (field_best(a,10,90,&swr,&at)) {
    s->scan_swr[b]=swr<600?(uint16_t)(swr*100+0.5f):60000;
    s->scan_at[b]|=at;
  }
  if (++s->count<FIELD_BAND_COUNT) {
    scan_select(s->count);
    scan_progress();
    return;
  }
  end_scan();
  // Best first. Bands without a reading go last.
  for (int i=0;i<FIELD_BAND_COUNT;++i) {
    int k=i;
    for (; k>0 && (uint16_t)(s->scan_swr[s->order[k-1]]-1) > (uint16_t)(s->scan_swr[i]-1); --k)
      s->order[k]=s->order[k-1];
    s->order[k]=i;
  }
  s->step=0;
  show(SCANNED);
}

static void reading(float swr)
{
  s->recent[2]=s->recent[1];
  s->recent[1]=s->recent[0];
  s->recent[0]=swr;
  if (s->repeats<3) ++s->repeats;
}

void field_complete(const float a[][2])
{
  if (!field_active || !field_running()) return;
  if (s->page==SCAN) { scan_frame(a); return; }
  if (s->page==CABLE) {
    s->failed=!field_cable_window(a,s->wave);
    if (s->failed) s->pipe.kind=FIELD_CABLE_NONE;
    else field_cable_find(s->wave,s->ys[1],&s->pipe);
    cable_page(false);
    return;
  }
  if (s->cal && !field_grid_ok(preset())) {
    s->cal=false;
    show(s->view);
    return;
  }
  if (s->page==SAMPLING) {
    // Use the identical acquisition on both sides, before connecting the
    // chart or allowing a pin. No antenna data survives a failed comparison.
    field_cal_effect_t *e=&s->effect;
    float before[2]={e->raw[0],e->raw[1]};
    if (e->previous)
      field_correct_s11(before,e->terms[0],e->terms[1],e->terms[2]);
    float old=field_swr(before), now=field_swr(a[FIELD_CENTER]);
    if (old<100 && now<100 && field_analyze(a,10,90,&s->summary)) {
      e->before[s->count]=old;
      s->recent[s->count]=now;
      if (++s->count<3) return;
      s->failed=!steady(e->before) || !steady(s->recent);
    } else s->failed=true;
    show(EFFECT);
    return;
  }
  if (s->page==ACQUIRE) {
    wire_frame(a);
    return;
  }
  if (s->page==METER) {
    // Only the target was acquired. Average eight readings per update and
    // never present the rest of the old sweep as current.
    const float *g=a[s->cursor];
    if (!(field_swr(g)<100)) {
      s->failed=true;
      s->valid=false;
      s->repeats=s->spots=0;
    } else {
      if (!s->spots) s->spot[0]=s->spot[1]=0;
      s->spot[0]+=g[0];
      s->spot[1]+=g[1];
      if (++s->spots<8) return;
      s->spots=0;
      s->frame[s->cursor][0]=s->spot[0]/8;
      s->frame[s->cursor][1]=s->spot[1]/8;
      s->valid=s->stale=true;
      s->failed=false;
      reading(field_swr(s->frame[s->cursor]));
    }
    view(false);
    return;
  }
  int first=field_fine();
  s->fine=0;
  if (first>=0) {
    int i;
    s->near_hz=field_best(a,0,100,&s->near_swr,&i) ? hz(first)+i*(preset()->step_hz/FIELD_FINE) : 0;
    view(false);
    return;
  }
  s->valid=field_analyze(a,10,90,&s->summary);
  s->failed=!s->valid;
  if (s->valid) {
    memcpy(s->frame,a,sizeof s->frame);
    s->stale=false;
    s->stable_edge=field_edge_stable(&s->history,&s->summary);
    s->best=0;
    for (int i=1;i<FIELD_POINTS;++i)
      if (a[i][0]*a[i][0]+a[i][1]*a[i][1] < a[s->best][0]*a[s->best][0]+a[s->best][1]*a[s->best][1])
        s->best=i;
    if (preset()->step_hz>=1000000)
      s->fine=1+(s->best<5?0:s->best>95?90:s->best-5);
    reading(field_swr(a[s->compare?s->target:s->cursor]));
  } else {
    memset(&s->history,0,sizeof s->history);
    s->repeats=0;
    s->near_hz=0;
  }
  view(false);
}

static void move_cursor(int index)
{
  if (index<0) index=0;
  if (index>100) index=100;
  if (index==s->cursor || !usable()) return;
  s->cursor=index;
  field_prefs()->cursor[s->band]=index;
  settle();
  if (!s->compare) {
    s->target=index;
    s->repeats=0;
  }
  s->spots=0;
  if (s->focus>=0) {
    s->focus=-1;
    live_keys();
  }
  // In the meter a new target has no reading until it is acquired.
  if (s->stale) s->valid=false;
  view(false);
}

static void start_cal(void)
{
  s->step=0;
  s->failed=false;
  show(CONFIRM);
}

static void live_action(int id)
{
  if (id==0) { show(MENU); return; }
  if (!usable()) {
    if (id==1) {
      // Remember the choice, so power-on resumes without asking again.
      s->raw=true;
      field_prefs()->skip|=1<<s->band;
      save_now();
      golive();
    } else start_cal();
    return;
  }
  if (id==1) {
    // A single-frequency reading says nothing about the rest of the sweep.
    if (s->stale) {
      s->valid=s->stale=false;
      s->repeats=0;
    }
    show(next_view[s->page]);
    return;
  }
  if (id==2) {
    if (s->compare) {
      s->compare=false;
      s->target=s->cursor;
      s->repeats=0;
      memset(s->ref,0,sizeof s->ref);
    } else if (s->valid && stable() && field_swr(s->frame[s->cursor])<100) {
      s->target=s->cursor;
      s->reference=field_swr(s->frame[s->target]);
      s->compare=true;
      for (int i=0;i<FIELD_POINTS && !s->stale;++i) {
        float v=field_swr(s->frame[i]);
        s->ref[i]=v<600?(uint16_t)(v*100):60000;
      }
      save_now();
    } else {
      sentence(s->page==TUNE||s->page==RLOSS?68:s->page==METER?95:170,s->page==METER?ALIGN_CENTER:ALIGN_LEFT,
               "Needs three steady readings",C_AMBER);
      return;
    }
  } else {
    s->running=!s->running;
    if (s->running) {
      s->repeats=s->spots=0;
      memset(&s->history,0,sizeof s->history);
      s->stable_edge=false;
    }
  }
  show(s->page);
}

static void activate(int id)
{
  s->focus=-1;
  switch (s->page) {
  case MENU:
    if (id==0) show(BANDS);
    else if (id==1) start_scan();
    else if (id==2) start_cal();
    else if (id==3) {
      if (!s->cal || !s->valid || s->cursor<10 || s->cursor>90) show(REJECT);
      else show(PROFILES);
    } else if (id==4) start_cable();
    else if (id==5) { s->step=0; show(SYSTEM); }
    else show(s->view);
    break;
  case CABLE: {
    static const uint8_t common[]={66,70,80,83,85,88};
    if (!id) { golive(); return; }
    if (id==2) { start_cal(); return; }
    int k=0;
    while (k<6 && common[k]<=velocity()) ++k;
    set_velocity(common[k%6]);
    break;
  }
  case SCAN:
    end_scan();
    golive();
    break;
  case SCANNED: {
    int rows=scan_rows();
    if (id<rows) {
      // Open the band on the frequency the scan found.
      field_prefs_t *p=field_prefs();
      int b=s->order[SCAN_ROWS*s->step+id];
      if (s->scan_swr[b]) p->cursor[b]=s->scan_at[b]&127;
      p->band=b;
      save_now();
      enter_band(b);
      golive();
    } else if (id==rows) golive();
    else if (id==rows+1) { s->step=(s->step+1)%SCAN_PAGES; show(SCANNED); }
    else start_scan();
    break;
  }
  case BANDS:
    if (id<GROUPS) { s->group=id; show(BANDSEL); }
    else show(s->view);
    break;
  case BANDSEL:
    if (id>=group_size(s->group)) show(BANDS);
    else if (band_groups[s->group][id]!=s->band) {
      id=band_groups[s->group][id];
      field_prefs()->band=id;
      save_now();
      enter_band(id);
      golive();
    } else show(s->view);
    break;
  case SYSTEM:
    if (id==0) { field_touch_setup(); show(SYSTEM); }
    else if (id==1) {
      field_prefs()->tight^=1;
      save_now();
      controls();
    } else if (id==2) {
      if (s->step) field_firmware_update();
      s->step=1;
      controls();
    } else if (id==3) field_close();
    else if (id==4) {
      // Another range has its own grid. A saved calibration of the previous
      // one stays in flash until the next calibration.
      field_prefs_t *p=field_prefs();
      p->uhf=(p->uhf+1)%FIELD_UHF_RANGES;
      p->cursor[FIELD_UHF]=FIELD_CENTER;
      p->skip&=~(1<<FIELD_UHF);
      save_now();
      if (s->band==FIELD_UHF) {
        enter_band(FIELD_UHF);
        fresh_start();
      }
      controls();
    } else show(MENU);
    break;
  case CONFIRM:
    // Cancel is on the right, where Calibrate was: a double tap is harmless.
    if (!id) show(STANDARDS);
    else if (s->cable) start_cable();
    else golive();
    break;
  case STANDARDS:
    if (s->cable) {
      s->failed=id && !field_capture_band(&field_cable_grid,FIELD_CABLE_SLOT,s->step);
      if (!id || (!s->failed && s->step==2)) { start_cable(); return; }
      s->step=s->failed?0:s->step+1;
      show(STANDARDS);
      return;
    }
    if (!id) {
      // Nothing is replaced before LOAD: go back to the saved calibration.
      if (s->step || s->failed) s->cal=field_select_grid(preset(),s->band);
      golive();
      return;
    }
    if (!s->step) s->effect.previous=field_center_terms(s->effect.terms);
    // Each standard is measured on every band, so it is fitted only once.
    s->failed=false;
    for (int b=0;b<FIELD_BAND_COUNT && !s->failed;++b) {
      char text[32];
      plot_printf(text,sizeof text,"Measuring %s   %d / %d",band_at(b)->label,b+1,FIELD_BAND_COUNT);
      gfx_field(12,150,300,ALIGN_LEFT,text,F_M,C_LIME,C_BG);
      s->count=b;
      s->failed=!field_capture_band(band_at(b),b,s->step);
    }
    if (s->failed) {
      s->cal=field_select_grid(preset(),s->band);
      s->step=0;
    } else ++s->step;
    if (s->step<3) { show(STANDARDS); return; }
    s->cal=field_select_grid(preset(),s->band);
    s->raw=false;
    if (field_prefs()->skip) { field_prefs()->skip=0; save_now(); }
    s->compare=false;
    memset(s->ref,0,sizeof s->ref);
    ++s->generation;
    if (!s->cal) { s->failed=true; s->count=s->band; s->step=0; show(STANDARDS); return; }
    show(CONNECT);
    break;
  case CONNECT:
    s->failed=false;
    s->count=0;
    s->running=true;
    show(SAMPLING);
    break;
  case SAMPLING: golive(); break;
  case EFFECT:
    s->failed=false;
    s->count=0;
    if (id) golive();
    else show(SAMPLING);
    break;
  case PROFILES:
    if (id==3) { show(s->view); return; }
    s->second=false;
    s->request=(field_wire_request_t){
      .generation=s->generation,.target_hz=hz(s->cursor),.step_hz=preset()->step_hz,
      .profile=id+1,.verified_cal=s->cal,.target_in_band=s->cursor>=10 && s->cursor<=90
    };
    show(LENGTH);
    break;
  case LENGTH:
    if (id==11) {
      if (s->request.length_cm>=10) show(SETUP);
      else gfx_field(12,5,180,ALIGN_LEFT,"Minimum 10 cm",F_M,C_AMBER,C_BG);
      return;
    }
    if (id==9) {
      if (!s->request.length_cm) { show(s->view); return; }
      s->request.length_cm/=10;
    } else if (s->request.length_cm<1000)
      s->request.length_cm=s->request.length_cm*10+(id==10?0:id+1);
    length_value();
    controls();
    break;
  case SETUP:
    if (!id) { golive(); return; }
    s->request.exact_grid=field_grid_ok(preset());
    s->request.plane_confirmed=s->request.setup_confirmed=true;
    // A second EFHW trial stays blocked without evidence for secondary bands.
    s->count=0;
    s->running=true;
    show(ACQUIRE);
    break;
  case ACQUIRE: golive(); break;
  case RESULT:
    if (!id) { golive(); return; }
    if (s->result.status!=WIRE_TRIAL) { show(PROFILES); return; }
    s->baseline=s->result;
    s->second=true;
    s->request.length_cm=0;
    show(LENGTH);
    break;
  case REJECT: show(s->view); break;
  case REMOTE: field_open(); break;
  default: live_action(id); break;
  }
}

void field_touch(int x, int y)
{
  if (x<0 || x>=320 || y<0 || y>=240) return;
  int n=buttons();
  switch (s->page) {
  case BANDS:
    if (y>=30) activate((y-30)/42>GROUPS?GROUPS:(y-30)/42);
    break;
  case BANDSEL:
    if (y>=KEY_Y-6) activate(n-1);
    else if (y>=30) {
      int id=2*((y-30)/83>1?1:(y-30)/83)+x/160;
      if (id<n-1) activate(id);
    }
    break;
  case MENU: case SYSTEM: case PROFILES:
    if (y>=30) {
      int id=2*((y-30)/(tile_h(n)+4))+x/160;
      if (s->page==MENU && id>6) id=6;         // Back takes the whole last row
      if (id<n) activate(id);
    }
    break;
  case SCANNED:
    if (y>=KEY_Y-6) activate(scan_rows()+(x<109?0:x<214?1:2));
    else if (y>=30 && (y-30)/41<scan_rows()) activate((y-30)/41);
    break;
  case LENGTH:
    if (y>=34) {
      int row=(y-34)/51, col=x<4?0:(x-4)/105;
      activate(3*(row>3?3:row)+(col>2?2:col));
    }
    break;
  default:
    if (y>=KEY_Y-6) {
      int id=(x-4)/((312-4*(n-1))/n+4);
      activate(id<n?id:n-1);
    } else if (live() && y<BODY_Y && x<80) show(BANDS);
    else if (live() && s->page!=METER && y>=50 && y<168)
      move_cursor(((x-30)*5+7)/14);
    break;
  }
}

void field_describe(char *t, int n)
{
  static const char *const names[] = {"Tune", "Band", "R,X", "Meter", "Return loss",
    "Menu", "Bands", "Band select", "System", "Standards", "Connect", "Sampling",
    "Calibration result", "Wire profiles", "Wire length", "Wire setup", "Wire trial",
    "Wire result", "Wire rejected", "USB control", "Band scan", "Scan list", "Cable test", "Confirm calibration"};
  _Static_assert(sizeof names / sizeof names[0] == CONFIRM+1, "one name per page");
  if (!s) { plot_printf(t, n, "not started"); return; }
  plot_printf(t, n, "%s, %s, %s", s->page < sizeof names / sizeof names[0] ? names[s->page] : "?",
              preset()->label, s->cal ? "calibrated" : s->raw ? "uncalibrated by choice" : "not calibrated");
}

void field_lever(int direction)
{
  if (direction==2) {
    // Long push steps back. It never accepts a pending choice.
    if (s->page==REMOTE) return;
    if (!live()) {
      if ((s->page==STANDARDS && (s->step || s->failed)) || s->page==SCAN)
        s->cal=field_select_grid(preset(),s->band);
      golive();
    } else if (s->focus>=0) {
      s->focus=-1;
      live_keys();
    } else show(MENU);
    return;
  }
  if (s->page==CABLE && s->focus<0 && direction) {
    set_velocity(velocity()+direction);
    return;
  }
  if (live() && s->focus<0 && direction) {
    move_cursor(s->cursor+direction);
    return;
  }
  if (!direction && s->focus>=0) { activate(s->focus); return; }
  int n=buttons(), step=direction<0?-1:1;
  s->focus=s->focus<0 ? (direction<0?n-1:0) : (s->focus+step+n)%n;
  controls();
}
