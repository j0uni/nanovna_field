// SPDX-License-Identifier: GPL-3.0-or-later
#include "field_screen.h"
#include "field_mock.h"
#include <assert.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

// The controller, display layout, font and measurement code are the actual
// firmware. Replace only the board boundary and the source of complex samples.
static field_state_t workspace;
static field_prefs_t prefs;
static float samples[FIELD_POINTS][2];
static bool exact, slot[FIELD_SLOTS], bad_standard, save_fails;
static int grid = -1;
static const field_band_t *grid_band;
static unsigned standard_count, pref_saves, touch_setups, updates;
static char labels[8192];
static uint16_t lcd[240][320];
uint16_t spi_buffer[2048];
const char field_version[] = "Field-host";

field_state_t *field_workspace(void) { return &workspace; }
field_prefs_t *field_prefs(void) { return &prefs; }
static uint32_t clock_ms;
static field_prefs_t flash;        // what survives power off
void field_prefs_save(void) { ++pref_saves; flash=prefs; }
uint32_t field_now(void) { return clock_ms; }
static const field_band_t *right(int i) {
  return i==FIELD_CABLE_SLOT?&field_cable_grid:i==FIELD_UHF && prefs.uhf?&field_uhf[prefs.uhf-1]:&field_bands[i];
}
bool field_grid_ok(const field_band_t *b) { return exact && grid>=0 && b==grid_band; }
static int uhf_cal;                // range the 70 cm record was made for
bool field_slot_ok(const field_band_t *b, int i) { assert(b==right(i)); return slot[i] && (i!=FIELD_UHF || prefs.uhf==uhf_cal); }
bool field_select_grid(const field_band_t *b, int i) {
  grid=i;
  grid_band=b;
  standard_count=0;
  return exact=field_slot_ok(b,i);
}
bool field_center_terms(float terms[3][2]) {
  memset(terms,0,3*sizeof terms[0]);
  terms[2][0]=1;
  return exact;
}
void field_cancel_cal(void) { standard_count=0; exact=false; }
// Each slot counts the standards it holds. Three make a calibration.
static int stage[FIELD_SLOTS];
bool field_capture_band(const field_band_t *b, int i, unsigned step) {
  assert(b==right(i) && step<3);
  grid_band=b;
  if (!step) stage[i]=0;
  exact=false;
  grid=i;
  if (stage[i]!=(int)step) return false;
  if (bad_standard) return false;
  if (step==2 && save_fails) return slot[i]=false;
  ++standard_count;
  if (++stage[i]==3) {             // only a complete run replaces the old one
    slot[i]=true;
    if (i==FIELD_UHF) uhf_cal=prefs.uhf;
  }
  return true;
}
void field_touch_setup(void) { ++touch_setups; }
void field_firmware_update(void) { ++updates; }

static void bounds(int x,int y,int w,int h) {
  if (x<0 || y<0 || w<=0 || h<=0 || x+w>320 || y+h>240) {
    fprintf(stderr,"LCD overflow %d %d %d %d after %s\n",x,y,w,h,labels);
    abort();
  }
}
void ili9341_fill(int x,int y,int w,int h,int c) {
  bounds(x,y,w,h);
  if (w==320 && h==240) labels[0]=0;
  for (int j=0;j<h;++j) for (int i=0;i<w;++i) lcd[y+j][x+i]=c;
}
void ili9341_bulk(int x,int y,int w,int h) {
  bounds(x,y,w,h);
  assert(w*h<=2048);
  for (int j=0;j<h;++j) memcpy(&lcd[y+j][x],spi_buffer+j*w,2*w);
}
void field_note_label(const char *text) {
  if (strlen(labels)+strlen(text)+2>=sizeof labels) labels[0]=0;
  strcat(labels,text);
  strcat(labels,"|");
}

static void snapshot(const char *name) {
  const char *dir=getenv("FIELD_SNAPSHOTS");
  if (!dir) return;
  char path[512];
  snprintf(path,sizeof path,"%s/%s.rgb",dir,name);
  FILE *fp=fopen(path,"wb");
  assert(fp);
  for (int j=0;j<240;++j) for (int i=0;i<320;++i) {
    unsigned c=__builtin_bswap16(lcd[j][i]);
    fputc((c>>11)*255/31,fp);
    fputc(((c>>5)&63)*255/63,fp);
    fputc((c&31)*255/31,fp);
  }
  assert(fclose(fp)==0);
}
static void has(const char *str) {
  if (!strstr(labels,str)) {
    fprintf(stderr,"Expected '%s', saw %s\n",str,labels);
    abort();
  }
}
static void hasnt(const char *str) { assert(!strstr(labels,str)); }
static void forget(void) { labels[0]=0; }
static void key4(int i) { field_touch(40+79*i,216); }   // Menu, View, Pin A, Hold
static void next(void) { field_touch(240,216); }
static void back(void) { field_touch(50,216); }
static void tile6(int i) { field_touch(80+160*(i%2),62+70*(i/2)); }
// Two steps: the group, then the band inside it. Mirrors the menu order.
static void bandtile(int i) {
  int g=i<4?0:i<8?1:i<11?2:3, at=i<8?i%4:i==10?0:i<10?i-7:i-11;
  field_touch(160,49+42*g);
  field_touch(80+160*(at%2),70+83*(at/2));
}
static void menu(int i) { field_touch(80+160*(i%2),55+52*(i/2)); }
static void tile4(int i) { field_touch(80+160*(i%2),80+105*(i/2)); }
static void frame(void) { field_complete(samples); }
static void three(void) { frame();frame();frame(); }
static void antenna(int dip) {
  for (int i=0;i<101;++i) {
    double x=(i-dip)*2.65;
    double d=96*96+x*x;
    samples[i][0]=(46*46+x*x-2500)/d;
    samples[i][1]=100*x/d;
  }
}
static void yes(void) { has("Are you sure you want to calibrate?"); field_touch(50,216); }
static void calibrate(void) {
  has("OPEN");
  next();next();
  has("LOAD");
  next();
}
static void length(const char *digits) {
  while (*digits) {
    int k=*digits++-'1';
    if (k<0) k=10;
    field_touch(50+105*(k%3),55+51*(k/3));
  }
  field_touch(260,210);
  has("Confirmed");
  next();
  has("Measuring the wire");
}
static void wire(int id) {
  key4(0);
  menu(3);
  has("Dipole");
  tile4(id);
}

static void first_use(void) {
  field_open();
  assert(field_active && workspace.band==5 && prefs.tag==FIELD_PREFS_TAG);
  has("NO CAL");
  has("Not calibrated");
  assert(!field_running() && field_spot()<0);
  snapshot("cal-due");
  field_touch(160,120);            // no reading to point at
  assert(workspace.cursor==FIELD_CENTER);

  field_touch(160,216);            // Skip: measure without calibration
  assert(workspace.raw && !workspace.cal && field_running() && (prefs.skip & 32));
  antenna(50); three();
  has("UNCAL");
  has("1.09");
  snapshot("uncal");
  key4(0); menu(3);               // length advice still needs a calibration
  has("Calibrate this band first");
  next();
  memset(&workspace,0,sizeof workspace);   // power cycle: no question asked again
  prefs=flash;
  field_open();
  assert(workspace.raw && field_running());
  key4(0); menu(2);               // Menu, Calibrate
  has("Yes|"); has("Cancel|");
  snapshot("cal-confirm");
  next();                          // Cancel
  assert(workspace.page==0 && field_running());
  key4(0); menu(2); yes();
  has("Cancel keeps the old calibration");
  has("1 / 3");
  has("OPEN");
  snapshot("cal-open");
  next();
  has("2 / 3");
  has("SHORT");
  bad_standard=true;
  next();
  has("160 m did not work. Start again.");
  has("1 / 3");
  assert(!exact);
  bad_standard=false;
  next();next();
  has("3 / 3");
  has("Capture, save");
  snapshot("cal-load");
  next();
  for (int i=0;i<FIELD_BAND_COUNT;++i) assert(slot[i]);   // one pass covered every band
  assert(exact && grid==5 && workspace.cal && !workspace.raw && !prefs.skip);
  has("Saved");
  snapshot("cal-saved");

  next();
  has("Calibration effect");
  antenna(68);
  workspace.effect.raw[0]=0.2f;
  three();
  has("Uncorrected");
  has("1.50");
  has("2.61");
  has("Clear change");
  snapshot("cal-effect");
  next();
  assert(field_running() && !workspace.valid && !workspace.repeats);
  has("Measuring");
}

static void tuning(void) {
  three();
  assert(workspace.valid && workspace.best==68 && workspace.summary.min_index==68);
  has("2.61");
  has("14.175 MHz");
  has("Best 1.09 is 78 kHz higher");
  has("LIVE");
  snapshot("tune");
  key4(2);                         // Pin A
  assert(workspace.compare && workspace.target==50 && pref_saves);
  field_touch(219,120);
  assert(workspace.cursor==68 && workspace.target==50 && prefs.cursor[5]==68);
  antenna(62); three();
  assert(workspace.reference>2.6f);
  has("A 2.61 } 1.93");
  snapshot("tune-compare");
  key4(3);                         // Hold freezes the completed frame
  assert(!field_running());
  has("HOLD");
  antenna(15); frame();
  assert(workspace.best==62);
  key4(3);
  key4(2);                         // Clear A
  assert(!workspace.compare && workspace.target==68);
  field_touch(170,120);
  assert(workspace.cursor==50);
  forget();
  key4(2);
  has("Needs three steady readings");
  assert(!workspace.compare);

  antenna(50); three();
  has("Excellent * 100% of power accepted");
  snapshot("tune-matched");

  key4(1);                         // Band coverage
  assert(workspace.page==1);
  antenna(68); three();
  has("SWR 2.61");
  has("of band");
  snapshot("band");
  antenna(94); frame(); frame();
  assert(!workspace.stable_edge);
  frame();
  assert(workspace.stable_edge);
  has("Better match above the band");
  snapshot("band-edge");

  key4(1);                         // Return loss in dB
  assert(workspace.page==4);
  antenna(62); three();
  has("Same as SWR ");
  snapshot("rl");

  key4(1);                         // Resistance and reactance
  assert(workspace.page==2);
  antenna(62); three();
  has("Resonant (X = 0) at 14.2");
  snapshot("rx");

  key4(1);                         // Meter reads only the target
  assert(field_spot()==50);
  for (int i=0;i<7;++i) frame();
  assert(!workspace.stale);
  frame();
  assert(workspace.stale && workspace.valid);
  has("Good match");
  has("% accepted * ");
  snapshot("meter");
  field_lever(1);
  assert(workspace.cursor==51 && !workspace.valid && field_spot()==51);
  for (int i=0;i<8;++i) frame();
  assert(workspace.valid);
  for (int i=0;i<16;++i) frame();
  key4(2);
  assert(workspace.compare && !workspace.ref[10]);
  key4(2);
  key4(1);                         // back to Tune: the old sweep is not current
  assert(workspace.page==0 && !workspace.valid && field_spot()<0);
  three();
  assert(workspace.valid && !workspace.stale);

  samples[27][0]=NAN;
  frame();
  assert(!workspace.valid);
  has("No valid reading");
  has("NO SIGNAL");
  snapshot("no-signal");
  antenna(68); three();
  assert(workspace.valid);
  assert(lcd[100][9]==lcd[30][318]); // the card left nothing in the margin
}

static void navigation(void) {
  field_lever(-1);
  assert(workspace.cursor==50);
  field_lever(-5);
  assert(workspace.cursor==45);
  field_lever(5);
  field_lever(0);                  // focus the first key
  assert(workspace.focus==0);
  field_lever(1);
  assert(workspace.focus==1 && workspace.cursor==50);
  field_lever(2);                  // long push leaves the keys
  assert(workspace.focus<0 && workspace.page==0);
  field_lever(2);
  has("Wire|");
  snapshot("menu");
  has("Scan|"); has("Cable|");
  menu(5);
  has("Update");
  snapshot("system");
  unsigned saves=pref_saves;
  tile6(1);
  assert(prefs.tight==1 && pref_saves==saves+1);
  has("1.5");
  tile6(1);
  assert(!prefs.tight);
  tile6(0);
  assert(touch_setups==1);
  tile6(2);
  assert(!updates);
  has("Tap again");
  tile6(2);
  assert(updates==1);
  tile6(5);
  has("Cable|");
  field_lever(2);
  assert(workspace.page==0 && field_running());

  field_touch(30,12);              // band chip
  has("160 * 80 * 60 * 40 m");
  has("12 * 10 * 6 m");
  has("4 m * 2 m * 70 cm");
  snapshot("bands");
  field_touch(160,49+42);          // the 30-15 m group
  has("17 m");
  hasnt("40 m");
  snapshot("band-pick");
  field_touch(160,216);            // Back to the groups
  has("160 * 80 * 60 * 40 m");
  field_touch(160,49+168);         // Back changes nothing
  assert(workspace.band==5 && workspace.page==0);
  field_touch(30,12); bandtile(3);
  assert(workspace.band==3 && prefs.band==3 && workspace.cal && field_running());
  three();
  has("7.100 MHz");
  field_touch(30,12); bandtile(5);
  assert(workspace.band==5 && workspace.cal && field_running());
  three();

  field_close();                   // a USB command took the sweep
  assert(!field_active);
  has("USB control");
  snapshot("remote");
  exact=false; grid=-1;
  field_open();
  assert(field_active && workspace.band==5 && workspace.cal && exact && field_running());
  three();

  key4(0); menu(2); yes();        // recalibrate, then change your mind
  next();
  assert(!exact);
  has("Cancel keeps the old calibration");
  next();
  has("LOAD"); has("This replaces the old calibration");
  back();                          // even after SHORT the old one is intact
  assert(workspace.cal && exact && grid==5 && field_running());
  for (int i=0;i<FIELD_BAND_COUNT;++i) assert(slot[i]);
  key4(0); menu(2); yes(); next();
  field_lever(2);                  // long push
  assert(workspace.cal && exact && field_running());
  key4(0); menu(2); yes(); next();
  field_close(); field_open();     // USB command
  assert(workspace.cal && exact && field_running());
  key4(0); menu(2); yes(); next();
  bad_standard=true; next(); bad_standard=false;
  has("160 m did not work. Start again."); has("1 / 3");
  assert(workspace.cal && exact);
  back();
  assert(workspace.cal && exact && field_running());

  for (int i=0;i<FIELD_BAND_COUNT;++i) slot[i]=false;
  key4(0); menu(2); yes();
  save_fails=true;                 // a slot that does not read back is a failed run
  calibrate();
  has("160 m did not work. Start again.");
  has("1 / 3");
  assert(!workspace.cal);
  save_fails=false;
  calibrate();
  has("Saved");
  assert(workspace.cal && slot[0] && slot[9]);
  next(); next();
  three();
}

// Every point at one SWR, with a slightly better one at dip.
static void flat(float swr,int dip) {
  for (int i=0;i<101;++i) {
    float v=i==dip?swr:swr*1.2f;
    samples[i][0]=(v-1)/(v+1);
    samples[i][1]=0;
  }
}
static void scan_all(void) {
  for (int b=0;b<FIELD_BAND_COUNT;++b) {
    assert(workspace.page==20 && grid==b && field_running() && field_spot()<0);
    if (b==3) antenna(40);                 // resonant on 40 m
    else if (b==5) flat(2.6f,10);          // best at the lower edge of 20 m
    else if (b==7) flat(6,55);
    else if (b==0) flat(12.5f,90);        // widest row: 160 m, two-digit SWR at the upper edge
    else if (b==8) flat(-3,50);            // nothing valid on 10 m
    else flat(25,50);
    frame();
  }
}
static void scanning(void) {
  float keep[FIELD_POINTS][2];
  memcpy(keep,samples,sizeof keep);
  assert(workspace.band==5 && workspace.cal);
  slot[7]=false;                           // 15 m has no calibration
  key4(0); menu(1);
  has("Band scan");
  has("160 m");
  snapshot("scan-run");
  scan_all();
  // The sweep is back on the band in use, with its calibration.
  assert(workspace.page==21 && grid==5 && exact && workspace.cal);
  assert(workspace.order[0]==3 && workspace.order[1]==5 && workspace.order[2]==7);
  assert(workspace.order[FIELD_BAND_COUNT-1]==8);
  has("Tuned"); has("1.09"); has("7.075");
  has("Rig tuner"); has("2.60"); has("<14.000");
  has("Ext tuner"); has("~6.00"); has("21.253");
  has("No match"); has("1 / 4");
  snapshot("scan");
  field_touch(160,216);                    // More
  has("2 / 4"); hasnt("Tuned");
  field_touch(160,216); field_touch(160,216);
  has("4 / 4"); has("No reading"); has("10 m");
  field_lever(1); field_lever(1); field_lever(1);
  assert(workspace.focus==2);              // two rows, then Back
  field_lever(0);
  assert(workspace.page==0 && workspace.band==5 && field_running());

  // Cancel, a long push and a USB command all give the sweep back.
  key4(0); menu(1);
  antenna(40); frame(); frame();
  assert(grid==2);
  field_touch(160,216);
  assert(workspace.page==0 && grid==5 && exact && field_running());
  key4(0); menu(1); frame();
  field_lever(2);
  assert(workspace.page==0 && grid==5 && exact);
  key4(0); menu(1); frame();
  field_close();
  field_open();
  assert(workspace.page==0 && grid==5 && exact && workspace.band==5);

  // Rescan, then open the best band on the frequency that was found.
  key4(0); menu(1);
  scan_all();
  field_touch(260,216);                    // Rescan
  scan_all();
  unsigned saves=pref_saves;
  field_touch(160,45);
  assert(workspace.band==3 && prefs.band==3 && workspace.cursor==40 && prefs.cursor[3]==40);
  assert(pref_saves==saves+1 && workspace.page==0 && grid==3 && field_running());
  antenna(40); three();
  has("7.075 MHz");
  slot[7]=true;
  prefs.cursor[3]=50;
  field_touch(30,12); bandtile(5);
  memcpy(samples,keep,sizeof keep);
  three();
}

static void wires(void) {
  antenna(68); three();
  key4(0); menu(3);               // straight to the antenna types
  has("Dipole");
  snapshot("wire-types");
  tile4(3);
  antenna(68); three();

  wire(0); length("1006"); three();
  assert(workspace.result.trial_cm==1 && workspace.result.ends==2);
  has("EACH");
  snapshot("wire-dipole");
  next(); length("1008"); antenna(62); three();
  assert(workspace.result.learned);
  snapshot("wire-learned");
  back();
  assert(!workspace.valid);
  three();
  wire(1); length("2010"); three();
  has("Check fundamental");
  back();
  antenna(68); three();
  wire(1); length("1006"); three();
  assert(workspace.result.status==WIRE_TRIAL && workspace.result.ends==1);
  has("free end");
  snapshot("wire-efhw");
  next(); length("1007"); antenna(65); three();
  has("Check other bands");
  back();
  assert(!workspace.valid && workspace.repeats==0);
  three();
  wire(2); length("1280"); three();
  has("Check tuner range");
  assert(!workspace.result.trial_cm);
  snapshot("wire-random");
  back();
  three();
  field_touch(310,120);
  assert(workspace.cursor==100);
  three();
  key4(0); menu(3);
  has("inside the band");
  next();
  field_touch(170,120);
}

// One end reflection at cm, optionally a fault before it, at VF 0.66.
static void coax(double cm,double rho,double fault_cm,double fault) {
  for (int i=0;i<101;++i) {
    double k=-4*M_PI*(i+1)*1e6/(0.66*29979245800.0);
    samples[i][0]=rho*cos(k*cm)+fault*cos(k*fault_cm);
    samples[i][1]=rho*sin(k*cm)+fault*sin(k*fault_cm);
  }
}
static void cables(void) {
  float keep[FIELD_POINTS][2];
  memcpy(keep,samples,sizeof keep);
  int band=workspace.band;
  key4(0); menu(4);
  assert(workspace.page==22 && grid==FIELD_CABLE_SLOT && field_running() && !workspace.valid && field_fine()<0);
  has("UNCAL"); has("Measuring"); has("VF 0.66");
  coax(1234,0.9,0,0); frame();
  has("1234"); has("rough reading"); hasnt("Open");
  field_touch(260,216); field_touch(260,216);   // a double tap cancels
  assert(workspace.page==22 && grid==FIELD_CABLE_SLOT);
  field_touch(260,216); yes();             // Calibrate: only the cable grid
  has("Calibrate cable test"); has("OPEN");   snapshot("cable-cal");
  bad_standard=true; next(); has("That did not work"); bad_standard=false;
  calibrate();
  assert(workspace.page==22 && slot[FIELD_CABLE_SLOT] && workspace.cal);
  frame();
  has("LIVE"); has("1234"); has("Open"); has("End of the cable, or a break"); has("2000 cm");
  snapshot("cable");
  coax(2510,0.7,870,0.22); frame();
  has("2510"); has("before the end");
  assert(strstr(labels,"Problem at 86") || strstr(labels,"Problem at 87"));
  snapshot("cable-fault");
  coax(430,-0.95,0,0); frame();
  has("Shorted end"); has("430");
  coax(0,1,0,0); frame();
  has("Nothing connected");
  coax(3000,0.01,0,0); frame();
  has("No reflection");
  samples[5][0]=NAN; frame();
  has("NO SIGNAL"); has("No valid reading");
  coax(1234,0.9,0,0); frame();
  forget();
  field_touch(160,216);                    // next common velocity factor
  assert(prefs.vf==70); has("VF 0.70"); has("1309");
  field_lever(-1);
  assert(prefs.vf==69); has("VF 0.69");
  field_lever(-100); assert(prefs.vf==50);
  field_lever(100); assert(prefs.vf==99);
  field_touch(160,216); assert(prefs.vf==66);
  field_touch(50,216);                     // Back returns the sweep to the band
  assert(workspace.page==0 && grid==band && workspace.cal && !workspace.valid && field_running());
  key4(0); menu(4); field_lever(2);        // so does a long push
  assert(workspace.page==0 && grid==band);
  key4(0); menu(4); field_touch(260,216); yes(); back();
  assert(workspace.page==22 && grid==FIELD_CABLE_SLOT && workspace.cal);
  field_close(); field_open();             // and a USB command
  assert(workspace.page==0 && grid==band && workspace.cal && !workspace.cable);
  memcpy(samples,keep,sizeof keep);
  three();
}

static void ranges(void) {
  int band=workspace.band;
  field_touch(30,12); bandtile(13);
  assert(workspace.cal && field_fine()<0);
  antenna(60); three();
  assert(field_fine()<0);                  // narrow steps need no close sweep
  key4(0); menu(5); has("430_440 MHz");
  tile6(4); has("435_438 MHz"); assert(prefs.uhf==1 && !workspace.cal && !workspace.valid);
  tile6(4); has("400_406 MHz");
  tile6(4); has("400_480 MHz"); assert(flash.uhf==3);
  snapshot("system-uhf");
  tile6(5); menu(6);
  has("UHF"); has("Not calibrated");
  next(); yes(); calibrate(); next(); next();
  assert(workspace.cal);
  antenna(36); frame();
  assert(workspace.valid && workspace.best==36 && field_fine()==31);
  flat(1.05f,47); frame();                 // the close sweep: 390 + 31 + 4.7 MHz
  assert(field_fine()<0 && workspace.near_hz==425700000 && workspace.best==36);
  antenna(36); frame();
  has("Best 1.05 at 425.700 MHz");
  has("440.000 MHz");
  snapshot("uhf");
  flat(1.05f,47); frame();
  antenna(2); frame();
  assert(field_fine()==0);
  key4(1); assert(field_fine()==0);        // Band
  frame();
  antenna(99); frame(); assert(field_fine()==90);
  key4(1); key4(1); key4(1);
  assert(workspace.page==3 && field_fine()<0 && field_spot()>=0);
  key4(1);
  key4(0); menu(5); tile6(4); has("430_440 MHz");
  assert(!workspace.cal);
  uhf_cal=0;
  tile6(5); menu(6);
  field_touch(30,12); bandtile(band);
  antenna(68); three();
}

// A second calibration is compared with the one it replaces.
static void comparison(void) {
  key4(0); menu(2); yes();
  calibrate();
  next();                          // antenna connected
  memset(samples,0,sizeof samples);
  // Raw 0.30 with old directivity 0.10 gives 0.20, SWR 1.50.
  workspace.effect.terms[0][0]=0.1f;
  workspace.effect.raw[0]=0.30f;
  samples[FIELD_CENTER][0]=0.1f;
  frame();frame();
  assert(field_running());
  frame();
  assert(!field_running());
  has("14.175 MHz");
  has("Previous");
  has("1.50");
  has("1.22");
  has("Clear change   _0.28");
  snapshot("cal-previous");
  back();                          // retry with equal corrections
  samples[FIELD_CENTER][0]=0.20f;
  three();
  has("No clear change   +0.00");
  back();
  samples[FIELD_CENTER][0]=0.217f;
  frame();frame();
  samples[FIELD_CENTER][0]=0.215f;
  frame();
  has("No clear change");
  back();
  workspace.effect.raw[0]=NAN;
  frame();
  has("No comparison");
  hasnt("Previous");
  back();
  workspace.effect.raw[0]=0.30f;
  frame();frame();
  samples[FIELD_CENTER][0]=0.6f;
  frame();
  has("No comparison");
  back();
  field_touch(160,216);            // skip
  assert(field_running() && !workspace.valid && !workspace.repeats);
}

int main(void) {
  first_use();
  tuning();
  navigation();
  scanning();
  cables();
  ranges();
  wires();
  comparison();

  // Each band keeps its own calibration and operating frequency.
  for (int i=0;i<FIELD_BAND_COUNT;++i) {
    field_touch(30,12);
    bandtile(i);
    if (!workspace.cal) {
      next(); yes();
      calibrate();
      next(); next();
    }
    assert(workspace.band==i && workspace.cal && slot[i]);
    antenna(60); three();
    field_touch(310,120);
    assert(workspace.cursor==100 && prefs.cursor[i]==100);
    three();
    key4(2);
    assert(workspace.compare);
  }
  // Leave it in Meter on another frequency. Nothing is written per step.
  key4(1); key4(1); key4(1); key4(1);
  assert(workspace.page==3 && field_spot()==100);
  unsigned before=pref_saves;
  for (int i=0;i<12;++i) { field_lever(-1); clock_ms+=300; field_idle(); }
  assert(workspace.cursor==88 && pref_saves==before);
  clock_ms+=4699; field_idle();
  assert(pref_saves==before);
  clock_ms+=1; field_idle(); field_idle();
  assert(pref_saves==before+1);
  // Power cycle: only flash survives. Band, calibration, view and frequency come back.
  memset(&workspace,0,sizeof workspace);
  prefs=flash;
  field_open();
  assert(workspace.band==13 && workspace.cursor==88 && workspace.cal && field_running());
  assert(workspace.page==3 && field_spot()==88 && !workspace.compare);
  for (int i=0;i<8;++i) frame();
  has("439.750 MHz");
  field_idle();
  assert(pref_saves==before+1);
  printf("PASS: first use, calibration, five views, pin, hold, meter, bands, band scan, cable test, 70 cm ranges, USB handover, wire trials and power-on resume (%zu bytes of state)\n",sizeof workspace);
  return 0;
}
