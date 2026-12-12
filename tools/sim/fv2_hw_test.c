// build: ../../NANOVNA_F_V2/dt_fonts_x15.c -DDT_HOST_TEST
// PC test of the F V2's own drawing code (NANOVNA_F_V2/hw.c) against a simulated panel: with the
// picture turned (Settings > Screen > Ports at bottom) every pixel of a fill, a text and a block
// of picture data must land on the opposite spot of the glass, and nothing outside the panel.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define PW 480
#define PH 800
static uint16_t glass[PH][PW];
static uint16_t reg[0x10000];            // the panel's registers, by command number
static uint16_t cmd_latch, par_latch, pix_latch;
static int par_for = -1;                 // a register value written but not yet taken in
static int pix_pending, cx, cy, started, outside, overrun;

static void panel_commit(void) {
  if (par_for >= 0) { reg[par_for] = par_latch; par_for = -1; }
  if (pix_pending) {
    int x0 = reg[0x2A00] << 8 | reg[0x2A01], x1 = reg[0x2A02] << 8 | reg[0x2A03];
    int y0 = reg[0x2B00] << 8 | reg[0x2B01], y1 = reg[0x2B02] << 8 | reg[0x2B03];
    if (!started) { cx = x0; cy = y0; started = 1; }
    if (cy > y1) overrun++;                                   // more pixels than the window holds
    else if (cx < 0 || cx >= PW || cy < 0 || cy >= PH || x1 >= PW || y1 >= PH || x0 > x1 || y0 > y1) outside++;
    else glass[cy][cx] = pix_latch;
    if (++cx > x1) { cx = x0; cy++; }
    pix_pending = 0;
  }
}
static uint16_t *panel_cmd(void) { panel_commit(); started = 0; return &cmd_latch; }
static uint16_t *panel_dat(void) {
  panel_commit();
  if (cmd_latch == 0x2C00) { pix_pending = 1; return &pix_latch; }
  par_for = cmd_latch; return &par_latch;
}
#define LCD_CMD (*panel_cmd())
#define LCD_DAT (*panel_dat())
#include "../../NANOVNA_F_V2/hw.c"

static int fails;
static void expect(const char *what, int ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

static uint16_t pic[64 * 40];
static void scene(void) {                 // a bit of everything, including drawing that runs off every edge
  fill(0, 0, LCD_W, LCD_H, 0x0841);
  fill(10, 20, 100, 50, 0xF800);
  fill(-30, -10, 60, 40, 0x07E0);         // off the top left corner
  fill(450, 780, 100, 100, 0x001F);       // off the bottom right corner
  fill(0, 799, 480, 1, 0xFFE0);           // the last line
  fill(479, 0, 1, 800, 0x07FF);           // the last column
  fill(200, 300, 0, 10, 0xFFFF);          // nothing
  fill(600, 900, 10, 10, 0xFFFF);         // all outside
  text(LCD_W / 2, 380, &dt_font_big, 0xFFFF, 0x0841, 1, "DipStick");
  text(4, 30, &dt_font_body, 0xFFE0, 0x0000, 0, "Left aligned gjpqy");
  text(LCD_W - 2, 700, &dt_font_body, 0xF81F, 0x0000, 2, "Right aligned 0123456789");
  text(-40, 500, &dt_font_big, 0xFFFF, 0x0000, 0, "Off the left edge");
  text(400, 795, &dt_font_big, 0xFFFF, 0x0000, 0, "Off the corner");
  text(100, -6, &dt_font_big, 0xFFFF, 0x0000, 0, "Off the top edge");
  for (int i = 0; i < 64 * 40; i++) pic[i] = (uint16_t)(i * 2654435761u >> 12);
  lcd_blit_swapped(100, 600, 64, 40, pic);
  lcd_blit_swapped(0, 0, 64, 1, pic);
  lcd_blit_swapped(416, 760, 64, 40, pic);  // into the bottom right corner
  panel_commit();
}

int main(void) {
  static uint16_t upright[PH][PW];
  printf("F V2 drawing code, picture turned\n");
  memset(glass, 0xAA, sizeof glass);
  lcd_flip_set(0); scene();
  expect("upright: nothing drawn outside the panel or past its window", !outside && !overrun);
  memcpy(upright, glass, sizeof glass);
  { int n = 0; for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) if (upright[y][x] == 0xAAAA) n++;
    expect("upright: the scene covers every pixel", n == 0); }
  { int n = 0, sw = 0;   // the block of picture data arrives byte-swapped and in reading order
    for (int i = 0; i < 64 * 40; i++) { uint16_t want = (uint16_t)(pic[i] >> 8 | pic[i] << 8); if (upright[600 + i / 64][100 + i % 64] != want) n++; if (want != pic[i]) sw++; }
    expect("upright: picture data lands in reading order, bytes swapped", n == 0 && sw > 1000); }
  expect("upright: the title really drew something", upright[380][240] != upright[381][10] || memcmp(upright[370], upright[5], sizeof upright[0]) != 0);

  memset(glass, 0xAA, sizeof glass);
  lcd_flip_set(1); scene();
  expect("turned: nothing drawn outside the panel or past its window", !outside && !overrun);
  { int bad = 0, fx = -1, fy = -1;
    for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++)
      if (glass[PH - 1 - y][PW - 1 - x] != upright[y][x]) { if (!bad) { fx = x; fy = y; } bad++; }
    if (bad) printf("       %d pixels differ, first at %d,%d\n", bad, fx, fy);
    expect("turned: every pixel is on the opposite spot of the glass", bad == 0); }
  expect("turned: the flag reads back", lcd_flip_get() == 1);

  memset(glass, 0xAA, sizeof glass);
  lcd_flip_set(0); scene();
  expect("and upright again is the first picture exactly", memcmp(glass, upright, sizeof glass) == 0 && lcd_flip_get() == 0);
  printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
  return fails != 0;
}
