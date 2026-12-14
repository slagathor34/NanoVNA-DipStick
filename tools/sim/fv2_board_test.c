// build: ../../NANOVNA_F_V2/dt_fonts_x15.c ../../vna_modules/dt_screens.c ../../vna_modules/dt_gfx.c -DDT_HOST_TEST -DDT_LAND
// PC test of the F V2 Rev.D firmware's own main file (NANOVNA_F_V2/dipstick.c), compiled whole,
// with the board under it played by this file: a 44 KB piece of flash in an array, the keys, the
// touch panel, the signal path and the USB port. Written by slagathor34.
//   - Settings in flash: the four ways the screen can be turned are saved and read back, the saved
//     bytes always look "upright" to the released V0.17, and a damaged record is ignored.
//   - The call sign: saved with the settings, read back, lost (and only it) when an older version
//     saves, never read from a damaged record.
//   - Flash discipline: nothing is ever programmed over bytes that were not erased first, nothing
//     outside its own sector, and one calibration slot does not disturb its neighbours.
//   - Touch: a tap on the glass where a layout position is drawn comes back as that position,
//     upright, turned over, and on its side both ways.
//   - Calibration applied to a console reading: inside the calibrated range only, between its
//     frequency points by interpolation.
//   - Start-up (main): a normal start, a safe start (left key held), a dead crystal, and the crash screen.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>

// ---- the processor's registers: a small table (hw.c is compiled in for its coordinate code) ----
static struct { uint32_t addr; volatile uint32_t val; } regs[128];
static int n_regs;
static volatile uint32_t *reg_at(uint32_t a) {
  for (int i = 0; i < n_regs; i++) if (regs[i].addr == a) return &regs[i].val;
  if (n_regs == 128) { printf("  FAIL more registers used than the test holds\n"); exit(1); }
  regs[n_regs].addr = a; regs[n_regs].val = 0;
  return &regs[n_regs++].val;
}
#define REG(a) (*reg_at(a))
static uint16_t lcd_sink;
#define LCD_CMD lcd_sink
#define LCD_DAT lcd_sink

// hw.c's coordinate and text-format code is the real one; what touches the board is renamed out of
// the way here and played by this file below
#define hw_clock_init real_hw_clock_init
#define hw_gpio_init real_hw_gpio_init
#define delay_ms real_delay_ms
#define udelay real_udelay
#define wdt_feed real_wdt_feed
#define lcd_init real_lcd_init
#define backlight_set real_backlight_set
#define fill real_fill
#define text real_text
#define buttons real_buttons
#define time_init real_time_init
#define now_ms real_now_ms
#define touch_init real_touch_init
#define touch_raw real_touch_raw
#define spi_flash_read real_spi_flash_read
#define lcd_blit_swapped real_lcd_blit_swapped
#define flash2_erase real_flash2_erase
#define flash2_write real_flash2_write
#define bat_init real_bat_init
#define bat_pin_mv real_bat_pin_mv
#include "../../NANOVNA_F_V2/hw.c"
#undef hw_clock_init
#undef hw_gpio_init
#undef delay_ms
#undef udelay
#undef wdt_feed
#undef lcd_init
#undef backlight_set
#undef fill
#undef text
#undef buttons
#undef time_init
#undef now_ms
#undef touch_init
#undef touch_raw
#undef spi_flash_read
#undef lcd_blit_swapped
#undef flash2_erase
#undef flash2_write
#undef bat_init
#undef bat_pin_mv

static int fails;
static void expect(const char *what, int ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

// ---- the board, played ----
#define FL_SIZE 0xB000u                             // settings, saved results and five calibrations
static uint8_t fl[FL_SIZE];
static int fl_erases, fl_writes, fl_dirty, fl_range;   // dirty: programmed over bytes not erased; range: outside the area or off a sector
#define FLASH_PTR(a) ((const void *)(fl + ((a) - FLASH2_BASE)))
int flash2_erase(uint32_t addr, uint32_t len) {
  if (addr < FLASH2_BASE || addr - FLASH2_BASE + len > FL_SIZE || (addr - FLASH2_BASE) % FLASH2_SECTOR || len % FLASH2_SECTOR || !len) { fl_range++; return 0; }
  memset(fl + (addr - FLASH2_BASE), 0xFF, len); fl_erases++;
  return 1;
}
int flash2_write(uint32_t addr, const void *data, uint32_t len) {
  if (addr < FLASH2_BASE || addr - FLASH2_BASE + len > FL_SIZE) { fl_range++; return 0; }
  uint8_t *d = fl + (addr - FLASH2_BASE);
  for (uint32_t i = 0; i < len; i++) { if (d[i] != 0xFF) fl_dirty++; d[i] &= ((const uint8_t *)data)[i]; }   // flash only clears bits
  fl_writes++;
  return memcmp(d, data, len) == 0;
}
static jmp_buf out;                                 // the way out of the firmware's endless loops
static int crystal = 1, keys_held, keys_for;        // keys_for: how many more times buttons() still reports keys_held
static int bl_last = -1, bl_calls, irqs = -1, irq_ons, halted, usb_starts, usb_started_with_irqs_off;
static int clock_ms, stopped, sweeping;
static char drawn[64][96];
static int n_drawn;
static int saw(const char *s) { for (int i = 0; i < n_drawn; i++) if (strstr(drawn[i], s)) return 1; return 0; }
static void host_irqs(int on) { irqs = on; if (on) irq_ons++; }
int  hw_clock_init(void) { cpu_hz = crystal ? 168000000u : 64000000u; return crystal; }
void hw_gpio_init(void) {}
void delay_ms(uint32_t ms) { clock_ms += (int)ms; if (stopped && ms == 100) longjmp(out, 2); }   // stop() waits like this for ever
void udelay(uint32_t us) { (void)us; }
void wdt_feed(void) {}
void lcd_init(void) { lcd_id[0] = 0x00; lcd_id[1] = 0x40; lcd_id[2] = 0x00; }
void backlight_set(int percent) { bl_last = percent; bl_calls++; }
void fill(int x, int y, int w, int h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
void text(int x, int y, const dt_font_t *f, uint16_t fg, uint16_t bg, int align, const char *s) {
  (void)x; (void)y; (void)f; (void)fg; (void)bg; (void)align;
  if (n_drawn < 64) snprintf(drawn[n_drawn++], sizeof drawn[0], "%s", s);
}
int  buttons(void) { if (keys_for > 0) { keys_for--; return keys_held; } return 0; }
void time_init(void) {}
uint32_t now_ms(void) { return (uint32_t)clock_ms++; }
void touch_init(void) {}
static int t_down, t_rx, t_ry;
int  touch_raw(int *x, int *y) { *x = t_rx; *y = t_ry; return t_down; }
void spi_flash_read(uint32_t addr, uint8_t *buf, uint32_t len) { (void)addr; memset(buf, 0, len); }   // an empty update drive
void lcd_blit_swapped(int x, int y, int w, int h, const uint16_t *px) { (void)x; (void)y; (void)w; (void)h; (void)px; }
void bat_init(void) {}
static int bat_mv = 2050, bat_reads;
int  bat_pin_mv(void) { bat_reads++; return bat_mv; }

// the signal path: a made-up reflection that depends on the frequency, so a reading can be told from another
#include "../../NANOVNA_F_V2/rf.h"
static uint32_t rf_hz;
static int rf_gain, rf_ok = 1;
int  rf_init(void) { return RF_SI5351_FOUND | RF_ADC_RUNNING; }
void rf_set_freq(uint32_t hz) { rf_hz = hz; }
static cf_t made_up(uint32_t hz) { cf_t g = {0.25f + (float)(hz / 1000000u) * 0.001f, -0.5f + (float)(hz / 1000000u) * 0.002f}; return g; }
void rf_measure(rf_meas_t *m, uint32_t n) { (void)n; memset(m, 0, sizeof *m); m->ok = rf_ok; }
int  rf_measure_s11(cf_t *g, uint32_t n) { (void)n; if (sweeping) longjmp(out, 1); *g = made_up(rf_hz); return rf_ok; }
int  rf_measure_s21(cf_t *t, uint32_t n) { (void)n; t->re = 3.0f; t->im = -1.0f; return rf_ok; }
void rf_s21_gain(int g) { rf_gain = g; }
void rf_probe(rf_probe_t *p, uint32_t n) {
  (void)n;
  p->db[0] = -19.46f; p->db[1] = -54.04f; p->db[2] = 0.26f;
  for (int i = 0; i < 3; i++) { p->lo[i] = 1800 + i; p->hi[i] = 2300 + i; }
  p->ok = rf_ok;
}
float rf_level_db(const cf_t *z, uint32_t n) { (void)z; (void)n; return -20.0f; }

// the USB port
#include "../../NANOVNA_F_V2/usb.h"
static char usb_out[4096];
static unsigned usb_n;
void usb_start(void) { usb_starts++; if (irqs == 1) usb_started_with_irqs_off = -1; else usb_started_with_irqs_off = 1; }
void usb_poll(void) {}
int  usb_connected(void) { return 1; }
int  usb_read(void) { return -1; }
void usb_write(const void *d, unsigned n) { if (usb_n + n < sizeof usb_out) { memcpy(usb_out + usb_n, d, n); usb_n += n; usb_out[usb_n] = 0; } }
void usb_irq_handler(void) {}
void usb_hold(void) {}
void usb_release(void) {}
void usb_halt(void) { halted++; stopped = 1; }
void usb_flush(void) {}

#define main fw_main
#include "../../NANOVNA_F_V2/dipstick.c"
#undef main

// ---- helpers ----
static const config_t *fl_config(void) { return (const config_t *)fl; }
static void forget(void) {                          // what a power cycle forgets
  memset(&config, 0, sizeof config); config.magic = FV2_MAGIC; config._brightness = 100;
  dt_land = 0; dt_call[0] = 0; dt_call_host[0] = 0;
}
static void good_touch(void) {                      // a touch calibration under which the raw reading is the spot on the glass
  config.touch_ok = 1; config.touch[0] = 0;
  config.touch[1] = TC_X0; config.touch[2] = TC_X1 - TC_X0;
  config.touch[3] = TC_Y0; config.touch[4] = TC_Y1 - TC_Y0;
}
static void turn(int land, int flip) {              // as Settings > Screen leaves things
  dt_land = (uint8_t)land;
  DT_CFG_FLAGS_RAW = (uint8_t)((DT_CFG_FLAGS_RAW & ~FV2_FLAG_ROT_ALT) | (flip ? FV2_FLAG_ROT_ALT : 0));
  lcd_set_rotation(flip ? DT_ROT_PORTRAIT_ALT : DT_ROT_PORTRAIT);
}

static void settings(void) {
  printf("Settings in flash, the four ways round\n");
  static const struct { int land, flip; uint8_t mark; const char *name; } way[4] = {
    {0, 0, 0x00, "ports on top"}, {0, 1, 0xA5, "ports at bottom"}, {1, 0, 0xA6, "ports left"}, {1, 1, 0xA7, "ports right"} };
  memset(fl, 0xFF, sizeof fl);
  for (int w = 0; w < 4; w++) {
    char what[128];
    forget(); good_touch(); config._brightness = (uint8_t)(25 + 25 * w); DT_CFG_THEME = (uint8_t)(w + 1);
    turn(way[w].land, way[w].flip);
    int rc = config_save();
    const config_t *c = fl_config();
    snprintf(what, sizeof what, "%s: saved, and still that way round in memory afterwards", way[w].name);
    expect(what, rc == 0 && dt_land == way[w].land && !!(DT_CFG_FLAGS_RAW & FV2_FLAG_ROT_ALT) == way[w].flip);
    snprintf(what, sizeof what, "%s: flash holds its own mark, and the flag V0.17 reads says upright", way[w].name);
    expect(what, c->magic == FV2_MAGIC && c->_spare == way[w].mark && !(c->_reserved[1] & FV2_FLAG_ROT_ALT));
    snprintf(what, sizeof what, "%s: the record's checksum is the one V0.17 checks", way[w].name);
    expect(what, c->checksum == checksum(c, 32) && sizeof(config_t) == 36);
    forget(); config_load();
    snprintf(what, sizeof what, "%s: read back after a power cycle, with brightness, theme and touch calibration", way[w].name);
    expect(what, dt_land == way[w].land && !!(DT_CFG_FLAGS_RAW & FV2_FLAG_ROT_ALT) == way[w].flip && config._brightness == 25 + 25 * w &&
                 DT_CFG_THEME == w + 1 && config.touch_ok == 1 && config.touch[2] == TC_X1 - TC_X0);
  }
  expect("saving erased one sector each time and never programmed over old bytes", fl_erases == 4 && fl_dirty == 0 && fl_range == 0);
  { config_t v17; forget(); good_touch(); v17 = config;                 // as the released V0.17 writes it: no mark, its own flag set
    v17._reserved[1] |= FV2_FLAG_ROT_ALT; v17._spare = 0; v17.checksum = checksum(&v17, offsetof(config_t, checksum));
    flash2_erase(CONFIG_ADDR, FLASH2_SECTOR); flash2_write(CONFIG_ADDR, &v17, sizeof v17);
    forget(); config_load();
    expect("settings written by V0.17 with its own turn flag set: taken, and the screen starts upright", config.touch_ok == 1 && !dt_land && !(DT_CFG_FLAGS_RAW & FV2_FLAG_ROT_ALT)); }
  { forget(); good_touch(); turn(1, 1); config._brightness = 50; config_save();
    fl[5] ^= 0x10;                                                       // one bit of the record gone
    forget(); config_load();
    expect("a damaged record is ignored: defaults, upright, touch not calibrated", !dt_land && !(DT_CFG_FLAGS_RAW & FV2_FLAG_ROT_ALT) && config._brightness == 100 && !config.touch_ok);
    fl[5] ^= 0x10; }
  turn(0, 0);
}

static void callsign(void) {
  printf("The call sign in flash\n");
  const call_rec_t *r = (const call_rec_t *)(fl + 0x100);
  memset(fl, 0xFF, sizeof fl);
  forget(); good_touch(); strcpy(dt_call, "N0CALL/P"); config_save();
  expect("saved after the settings, in their sector, with its own mark and checksum", r->magic == CALL_MAGIC && !strcmp(r->text, "N0CALL/P") && r->checksum == checksum(r, offsetof(call_rec_t, checksum)));
  forget(); config_load();
  expect("read back after a power cycle", !strcmp(dt_call_host, "N0CALL/P") && config.touch_ok == 1);
  forget(); good_touch(); strcpy(dt_call, "AB1CDE/MM123"); config_save(); forget(); config_load();
  expect("the longest there can be, 12 characters, whole", strlen("AB1CDE/MM123") == CALL_LEN && CALL_LEN == DT_CALL_MAX && !strcmp(dt_call_host, "AB1CDE/MM123"));
  forget(); good_touch(); dt_call[0] = 0; config_save();
  expect("not set: nothing is written there, the sector stays erased", r->magic == 0xFFFFFFFFu);
  forget(); config_load();
  expect("and none is read back", dt_call_host[0] == 0 && config.touch_ok == 1);
  forget(); good_touch(); strcpy(dt_call, "N0CALL"); config_save();
  { config_t older = *fl_config();                                       // an older version saves: it erases the sector and writes only its settings
    flash2_erase(CONFIG_ADDR, FLASH2_SECTOR); flash2_write(CONFIG_ADDR, &older, sizeof older); }
  forget(); config_load();
  expect("after an older version saved: the settings are there, the call sign is not set", config.touch_ok == 1 && dt_call_host[0] == 0);
  forget(); good_touch(); strcpy(dt_call, "N0CALL"); config_save();
  fl[0x100 + 6] ^= 0x01;
  forget(); config_load();
  expect("a damaged call sign record is not shown at all", dt_call_host[0] == 0 && config.touch_ok == 1);
  { call_rec_t bad; memset(&bad, 0, sizeof bad); bad.magic = CALL_MAGIC; memcpy(bad.text, "N0\x01" "CALL", 7);
    bad.checksum = checksum(&bad, offsetof(call_rec_t, checksum));
    flash2_erase(CONFIG_ADDR, FLASH2_SECTOR); flash2_write(CALL_ADDR, &bad, sizeof bad);
    forget(); config_load();
    expect("a record with a character that cannot be drawn stops there", !strcmp(dt_call_host, "N0")); }
  expect("none of this programmed over old bytes or outside the settings sector", fl_dirty == 0 && fl_range == 0);
  { int clean = 1; for (unsigned i = FLASH2_SECTOR; i < FL_SIZE; i++) if (fl[i] != 0xFF) clean = 0;
    expect("and the saved results and calibrations beside it were never touched", clean); }
}

static void calibrations(void) {
  printf("Calibration slots and saved results in flash\n");
  memset(fl, 0xFF, sizeof fl);
  forget(); good_touch(); config_save();
  for (int id = 0; id < SAVEAREA_MAX; id++) {
    memset(&current_props, 0, sizeof current_props);
    frequency0 = 1000000u * (uint32_t)(id + 1); frequency1 = 2000000u * (uint32_t)(id + 1); sweep_points = 101;
    cal_frequency0 = frequency0; cal_frequency1 = frequency1; cal_sweep_points = 101; cal_status = CALSTAT_APPLY;
    for (int k = 0; k < 5; k++) for (int i = 0; i < SWEEP_POINTS_MAX; i++) { cal_data[k][i][0] = (float)(id * 1000 + k * 300 + i); cal_data[k][i][1] = -(float)i; }
    if (caldata_save(id)) fails++;
  }
  int ok = 1;
  for (int id = 0; id < SAVEAREA_MAX; id++) {
    memset(&current_props, 0, sizeof current_props);
    if (load_properties(id) || frequency0 != 1000000u * (uint32_t)(id + 1) || cal_data[4][200][0] != (float)(id * 1000 + 4 * 300 + 200) || cal_data[0][0][0] != (float)(id * 1000)) ok = 0;
  }
  expect("five calibrations saved, each read back as its own", ok && caldata_verify(0) && caldata_verify(4));
  expect("a slot number outside the five is refused", caldata_save(5) == -1 && caldata_save(-1) == -1 && load_properties(5) == -1 && !caldata_verify(-1));
  { uint8_t page[DT_RESULTS_SIZE]; for (unsigned i = 0; i < sizeof page; i++) page[i] = (uint8_t)(i * 7);
    dt_results_write(page);
    expect("the saved results page goes to its own sector", !memcmp(fl + 0x800, page, sizeof page)); }
  load_properties(2); current_props._cal_data[1][7][0] = 42.5f; caldata_save(2);
  ok = load_properties(1) == 0 && cal_data[4][200][0] == 1000.0f + 1200 + 200 && load_properties(3) == 0 && cal_data[0][0][0] == 3000.0f &&
       load_properties(2) == 0 && cal_data[1][7][0] == 42.5f;
  forget(); config_load();
  expect("saving one slot again leaves its neighbours, the results and the settings as they were", ok && config.touch_ok == 1 && fl[0x800 + 3] == 21);
  fl[0x1000 + 2 * 0x2000 + 100] ^= 0x40;
  expect("a damaged slot reads as empty, the others still as saved", !caldata_verify(2) && load_properties(2) == -1 && caldata_verify(1) && caldata_verify(3));
  expect("nothing was programmed over old bytes or outside its sectors", fl_dirty == 0 && fl_range == 0);
}

static void touch(void) {
  printf("Touch: a tap where a layout position is drawn comes back as that position\n");
  static const struct { int land, flip; const char *name; } way[4] = { {0, 0, "ports on top"}, {0, 1, "ports at bottom"}, {1, 0, "ports left"}, {1, 1, "ports right"} };
  forget(); good_touch();
  for (int w = 0; w < 4; w++) {
    turn(way[w].land, way[w].flip);
    int bad = 0, n = 0, worst = 0, corners = 1;
    for (int ly = 0; ly < DT_H; ly += 13) for (int lx = 0; lx < DT_W; lx += 11) {
      int gx, gy, a, b, x, y;
      lcd_to_panel(DT_PX(lx), (dt_land ? 0 : UI_Y0) + DT_PX(ly), &gx, &gy);   // where lcd_bulk() puts that layout pixel on the glass
      t_down = 1; t_rx = gx; t_ry = gy;
      if (!touch_sample()) { bad++; continue; }
      touch_position(&a, &b);
      dt_touch_to_portrait(a, b, &x, &y);
      int e = abs(x - lx) > abs(y - ly) ? abs(x - lx) : abs(y - ly);
      if (e > worst) worst = e;
      if (e > 1) bad++;
      if (gx < 0 || gx >= PANEL_W || gy < 0 || gy >= PANEL_H) corners = 0;
      n++;
    }
    char what[128];
    snprintf(what, sizeof what, "%s: %d positions over the whole layout, none off by more than one layout pixel (worst %d)", way[w].name, n, worst);
    expect(what, bad == 0 && n > 500 && corners);
  }
  { int a, b;                                        // a reading off the edge of the layout is brought to its edge
    turn(1, 0); t_rx = -50; t_ry = 900; touch_sample(); touch_position(&a, &b);
    int in1 = a >= 0 && a < DT_W && b >= 0 && b < DT_H;
    turn(0, 0); t_rx = 600; t_ry = -40; touch_sample(); touch_position(&a, &b);
    expect("a reading beyond the panel's edge is brought to the layout's edge, never outside", in1 && a >= 0 && a < DT_H && b >= 0 && b < LCD_HEIGHT); }
  { config.touch[0] = 1;                             // a panel whose axes are swapped: the calibration says so
    int a, b, x, y, gx, gy;
    turn(0, 0); lcd_to_panel(DT_PX(100), UI_Y0 + DT_PX(200), &gx, &gy);
    t_rx = gy; t_ry = gx;                            // raw axes swapped; scaled by the same numbers
    config.touch[1] = TC_X0; config.touch[2] = TC_X1 - TC_X0; config.touch[3] = TC_Y0; config.touch[4] = TC_Y1 - TC_Y0;
    touch_sample(); touch_position(&a, &b); dt_touch_to_portrait(a, b, &x, &y);
    expect("a panel with its axes swapped reads right once calibrated so", abs(x - 100) <= 1 && abs(y - 200) <= 1); }
  config.touch_ok = 0; t_down = 1;
  expect("without a touch calibration no tap is reported", touch_sample() == 0);
  t_down = 0; turn(0, 0);
}

static void console_readings(void) {
  printf("A console reading and the calibration\n");
  memset(&current_props, 0, sizeof current_props);
  cal_frequency0 = 100000000u; cal_frequency1 = 200000000u; cal_sweep_points = 101; cal_status = CALSTAT_APPLY;
  for (int i = 0; i < 101; i++) {                     // error terms that change along the range: directivity grows, tracking is 2
    cal_data[ETERM_ED][i][0] = 0.01f * (float)i; cal_data[ETERM_ED][i][1] = 0;
    cal_data[ETERM_ES][i][0] = 0; cal_data[ETERM_ES][i][1] = 0;
    cal_data[ETERM_ER][i][0] = 2.0f; cal_data[ETERM_ER][i][1] = 0;
  }
  float s11[2], s21[2];
  cf_t raw;
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-4f)
  raw = made_up(150000000u); sh_measure(150000000u, 2, s11, s21);
  expect("on a calibration point: (raw - directivity) / tracking", rf_hz == 150000000u && NEAR(s11[0], (raw.re - 0.50f) / 2) && NEAR(s11[1], raw.im / 2));
  raw = made_up(150500000u); sh_measure(150500000u, 2, s11, s21);
  expect("half way between two points: the terms half way between theirs", NEAR(s11[0], (raw.re - 0.505f) / 2) && NEAR(s11[1], raw.im / 2));
  raw = made_up(100000000u); sh_measure(100000000u, 2, s11, s21);
  int lo = NEAR(s11[0], raw.re / 2);
  raw = made_up(200000000u); sh_measure(200000000u, 2, s11, s21);
  expect("the first and the last point of the range use the first and the last terms", lo && NEAR(s11[0], (raw.re - 1.0f) / 2));
  raw = made_up(99000000u); sh_measure(99000000u, 2, s11, s21);
  lo = NEAR(s11[0], raw.re) && NEAR(s11[1], raw.im);
  raw = made_up(201000000u); sh_measure(201000000u, 2, s11, s21);
  expect("outside the calibrated range the reading is raw, not stretched to fit", lo && NEAR(s11[0], raw.re) && NEAR(s11[1], raw.im));
  cal_status = 0; raw = made_up(150000000u); sh_measure(150000000u, 2, s11, s21);
  expect("with no calibration in use it is raw everywhere", NEAR(s11[0], raw.re) && NEAR(s11[1], raw.im));
  s11[0] = s11[1] = 9; sh_measure(150000000u, 4, s11, s21);
  expect("a through-only reading leaves the reflection alone and is never calibrated", s11[0] == 9 && s21[0] == 3.0f && s21[1] == -1.0f);
  rf_ok = 0; expect("a receiver that gives nothing is reported, not passed on as a reading", sh_measure(150000000u, 6, s11, s21) == 0); rf_ok = 1;
  { int db10[3], l[3], h[3];
    int ok = sh_raw(915000000u, db10, l, h);
    expect("raw levels come in tenths of a dB, rounded to the nearest either side of zero", ok && rf_hz == 915000000u && db10[0] == -195 && db10[1] == -540 && db10[2] == 3 && l[2] == 1802 && h[0] == 2300); }
  { bat_mv = 2050; clock_ms += 5000; int r0 = bat_reads;
    int a = adc_vbat_read(), b = adc_vbat_read();
    expect("the battery is twice the pin, read once and kept for two seconds", a == 4100 && b == 4100 && bat_reads == r0 + 1);
    bat_mv = 1900; clock_ms += 2100;
    expect("then read again", adc_vbat_read() == 3800 && bat_reads == r0 + 2); }
#undef NEAR
}

// One start of the firmware, up to its first sweep point (or its last screen)
static int start(void) {
  n_drawn = 0; bl_last = -1; bl_calls = 0; irqs = -1; irq_ons = 0; halted = 0; stopped = 0; usb_starts = 0; usb_started_with_irqs_off = 0;
  fl_erases = fl_writes = 0;
  sweeping = 1;
  int why = setjmp(out);
  if (!why) fw_main();
  sweeping = 0;
  return why;
}
static void startup(void) {
  printf("Start-up\n");
  memset(fl, 0xFF, sizeof fl);
  forget(); good_touch(); turn(1, 1); config._brightness = 50; strcpy(dt_call, "N0CALL");
  DT_CFG_FLAGS_RAW |= DT_FLAG_IMPORTED;               // a unit that has been started before (the first start ever saves that mark)
  config_save();
  uint8_t before[FLASH2_SECTOR]; memcpy(before, fl, sizeof before);

  forget(); crystal = 1; keys_held = 0; keys_for = 0;
  int why = start();
  expect("a normal start reaches the first sweep", why == 1);
  expect("the screen is the saved way round (on its side, ports right) before anything is drawn", dt_land == 1 && lcd_land == 1 && lcd_flip_get() == 1);
  expect("brightness is the saved 50 %, and the call sign is the saved one", bl_last == 50 && !strcmp(dt_call, "N0CALL"));
  expect("interrupts were off from the first instruction and let in once, after the USB port was started", usb_starts == 1 && usb_started_with_irqs_off == 1 && irq_ons == 1 && irqs == 1);
  expect("no safe-start notice, no error screen", !saw("Safe start") && !halted);
  expect("starting wrote nothing to flash", fl_erases == 0 && fl_writes == 0 && !memcmp(before, fl, sizeof before));

  forget(); keys_held = BTN_LEFT; keys_for = 40;      // the left key held through power-on, let go a little later
  why = start();
  expect("a safe start reaches the first sweep too", why == 1);
  expect("safe start: upright and not turned, whatever is saved", dt_land == 0 && lcd_land == 0 && lcd_flip_get() == 0 && !(DT_CFG_FLAGS_RAW & FV2_FLAG_ROT_ALT));
  expect("safe start: full brightness, and the backlight was never set to anything else", bl_last == 100 && config._brightness == 100);
  expect("safe start: the USB port is not started and no interrupt is ever let in", usb_starts == 0 && irq_ons == 0 && irqs == 0);
  expect("safe start: it says so on the screen", saw("Safe start") && saw("Let go of the key"));
  expect("safe start: nothing is written, the saved settings are still on its side at 50 %", fl_erases == 0 && fl_writes == 0 && !memcmp(before, fl, sizeof before) &&
         fl_config()->_spare == FV2_LAND_FLIP_MARK && fl_config()->_brightness == 50);
  forget(); keys_held = BTN_LEFT; keys_for = 100000;  // a key that never lets go (stuck)
  why = start();
  expect("a left key that stays down does not stop the start for ever", why == 1 && saw("Safe start"));
  keys_for = 0;

  forget(); keys_held = BTN_RIGHT; keys_for = 40;
  why = start();
  expect("another key held at power-on is not a safe start", why == 1 && !saw("Safe start") && usb_starts == 1 && dt_land == 1);
  keys_for = 0;

  forget(); crystal = 0;
  why = start();
  expect("a crystal that does not run: the firmware stops on a screen that says so", why == 2 && saw("Clock crystal not running"));
  expect("on that screen: interrupts off, the USB port halted, the backlight at full", irqs == 0 && halted == 1 && bl_last == 100 && usb_starts == 0);
  expect("and the way back to stock is on it", saw("power on holding the middle button"));
  crystal = 1;

  forget(); n_drawn = 0; halted = 0; stopped = 0; bl_last = -1; irqs = 1;
  REG(0xE000ED28) = 0x00008200u;
  if (!setjmp(out)) fault_show_pc(0x08012344u, 1);
  expect("the crash screen names the address and the cause, for a photograph", saw("DipStick crashed") && saw("at 08012344  cause 00008200"));
  expect("with interrupts off, the USB port halted and the backlight at full", irqs == 0 && halted == 1 && bl_last == 100);
  forget(); n_drawn = 0; stopped = 0;
  if (!setjmp(out)) fault_show_pc(0, 0);
  expect("a crash whose address could not be read still shows the cause", saw("DipStick crashed") && saw("at   cause 00008200"));
  stopped = 0;
}

int main(void) {
  settings();
  callsign();
  calibrations();
  touch();
  console_readings();
  startup();
  printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
  return fails != 0;
}
