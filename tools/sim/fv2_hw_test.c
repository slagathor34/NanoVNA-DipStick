// build: ../../NANOVNA_F_V2/dt_fonts_x15.c -DDT_HOST_TEST -DDT_LAND
// PC test of the F V2's own drawing code (NANOVNA_F_V2/hw.c) against a simulated panel.
//   - Every pixel of a fill, a text and a block of picture data lands where lcd_to_panel() says that
//     drawing position is on the glass, upright and turned over (Settings > Screen).
//   - Turned over, the whole picture is the upright one on the opposite spots of the glass.
//   - Nothing is ever written outside the panel or past the window it was sent to.
// Written by slagathor34 with the F V2 brightness, flip and landscape work.
// All of it runs twice: the panel upright (480 x 800 to draw on) and on its side (800 x 480), as
// Settings > Screen sets it on Rev.D.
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
#define BX 100                            // where the scene puts its block of picture data
#define BY (LCD_H - 200)
// The pixel on the glass under drawing position (x, y)
static uint16_t at(int x, int y) { int px, py; lcd_to_panel(x, y, &px, &py); return glass[py][px]; }

// Checks made once upright and once turned over
static void placed(const char *way) {
  char what[96];
  int bad = 0;
  for (int i = 0; i < 64 * 40; i++) if (at(BX + i % 64, BY + i / 64) != (uint16_t)(pic[i] >> 8 | pic[i] << 8)) bad++;
  snprintf(what, sizeof what, "%s: picture data is where it was drawn, in reading order, bytes swapped", way); expect(what, bad == 0);
  // A box drawn now, on top of the scene: exactly its own pixels change, none beside it
  fill(199, 219, 39, 25, 0x0000);
  fill(200, 220, 37, 23, 0x1234);
  panel_commit();
  bad = 0;
  for (int y = 219; y < 244; y++) for (int x = 199; x < 238; x++) {
    int in = x >= 200 && x < 237 && y >= 220 && y < 243;
    if (at(x, y) != (in ? 0x1234 : 0x0000)) bad++;
  }
  snprintf(what, sizeof what, "%s: a filled box is where it was drawn, to the pixel", way); expect(what, bad == 0);
  fill(0, LCD_H - 1, LCD_W, 1, 0xFFE0);
  fill(LCD_W - 1, 0, 1, LCD_H - 1, 0x07FF);
  fill(0, 0, 1, 1, 0xF81F);
  panel_commit();
  bad = at(0, 0) != 0xF81F;
  for (int x = 0; x < LCD_W; x++) if (at(x, LCD_H - 1) != 0xFFE0) bad++;
  for (int y = 0; y < LCD_H - 1; y++) if (at(LCD_W - 1, y) != 0x07FF) bad++;
  snprintf(what, sizeof what, "%s: the last line and the last column are the picture's bottom and right edges", way); expect(what, bad == 0);
  // A letter L, alone on a cleared patch: its ink is a stem down the left and a foot along the bottom
  fill(300, 100, 60, 60, 0x0000);
  text(310, 110, &dt_font_big, 0xFFFF, 0x0000, 0, "L");
  panel_commit();
  int l = 0, r = 0, t = 0, b = 0, x0 = 999, x1 = -1, y0 = 999, y1 = -1;
  for (int y = 100; y < 160; y++) for (int x = 300; x < 360; x++) if (at(x, y) != 0x0000) {
    if (x < x0) x0 = x;
    if (x > x1) x1 = x;
    if (y < y0) y0 = y;
    if (y > y1) y1 = y;
  }
  for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) if (at(x, y) != 0x0000) {
    if (x - x0 < (x1 - x0 + 1) / 3) l++;
    if (x1 - x < (x1 - x0 + 1) / 3) r++;
    if (y - y0 < (y1 - y0 + 1) / 3) t++;
    if (y1 - y < (y1 - y0 + 1) / 3) b++;
  }
  snprintf(what, sizeof what, "%s: text reads the right way round (an L has its stem on the left, its foot at the bottom)", way);
  expect(what, x1 > x0 && y1 > y0 && x0 >= 310 && y0 >= 110 && l > 2 * r && b > 2 * t && y1 - y0 > x1 - x0);
  bad = 0;
  for (int y = 0; y < LCD_H; y += 7) for (int x = 0; x < LCD_W; x += 5) {
    int px, py, bx, by;
    lcd_to_panel(x, y, &px, &py); lcd_to_logical(px, py, &bx, &by);
    if (bx != x || by != y || px < 0 || px >= PW || py < 0 || py >= PH) bad++;
  }
  snprintf(what, sizeof what, "%s: glass and drawing positions convert both ways, always on the panel", way); expect(what, bad == 0);
}
static void scene(void) {                 // a bit of everything, including drawing that runs off every edge
  fill(0, 0, LCD_W, LCD_H, 0x0841);
  fill(10, 20, 100, 50, 0xF800);
  fill(-30, -10, 60, 40, 0x07E0);         // off the top left corner
  fill(LCD_W - 30, LCD_H - 20, 100, 100, 0x001F);   // off the bottom right corner
  fill(0, LCD_H - 1, LCD_W, 1, 0xFFE0);   // the last line
  fill(LCD_W - 1, 0, 1, LCD_H, 0x07FF);   // the last column
  fill(200, 300, 0, 10, 0xFFFF);          // nothing
  fill(LCD_W + 120, LCD_H + 100, 10, 10, 0xFFFF);   // all outside
  text(LCD_W / 2, LCD_H / 2, &dt_font_big, 0xFFFF, 0x0841, 1, "DipStick");
  text(4, 30, &dt_font_body, 0xFFE0, 0x0000, 0, "Left aligned gjpqy");
  text(LCD_W - 2, LCD_H - 100, &dt_font_body, 0xF81F, 0x0000, 2, "Right aligned 0123456789");
  text(-40, LCD_H / 2 + 60, &dt_font_big, 0xFFFF, 0x0000, 0, "Off the left edge");
  text(LCD_W - 80, LCD_H - 5, &dt_font_big, 0xFFFF, 0x0000, 0, "Off the corner");
  text(100, -6, &dt_font_big, 0xFFFF, 0x0000, 0, "Off the top edge");
  for (int i = 0; i < 64 * 40; i++) pic[i] = (uint16_t)(i * 2654435761u >> 12);
  lcd_blit_swapped(BX, BY, 64, 40, pic);
  lcd_blit_swapped(0, 0, 64, 1, pic);
  lcd_blit_swapped(LCD_W - 64, LCD_H - 40, 64, 40, pic);  // into the bottom right corner
  panel_commit();
}

// One whole run with the panel upright (land 0) or on its side (land 1)
static void run(int land) {
  static uint16_t upright[PH][PW];
  lcd_land_set(land);
  printf("F V2 drawing code, panel %s\n", land ? "on its side" : "upright");
  outside = overrun = 0;
  memset(glass, 0xAA, sizeof glass);
  lcd_flip_set(0); scene();
  expect("not turned: nothing drawn outside the panel or past its window", !outside && !overrun);
  memcpy(upright, glass, sizeof glass);
  { int n = 0; for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) if (upright[y][x] == 0xAAAA) n++;
    expect("not turned: the scene covers every pixel", n == 0); }
  { int px, py, ok;      // the corners of the picture, as fixed points on the glass
    if (land) {
      lcd_to_panel(0, 0, &px, &py); ok = px == PW - 1 && py == 0;
      lcd_to_panel(LCD_W - 1, LCD_H - 1, &px, &py); ok = ok && px == 0 && py == PH - 1;
      expect("on its side: the picture's top left is the panel's top right, its bottom right the panel's bottom left", ok && LCD_W == 800 && LCD_H == 480);
    } else {
      lcd_to_panel(0, 0, &px, &py); ok = px == 0 && py == 0;
      lcd_to_panel(LCD_W - 1, LCD_H - 1, &px, &py); ok = ok && px == PW - 1 && py == PH - 1;
      expect("upright: the picture is the panel, corner for corner", ok && LCD_W == 480 && LCD_H == 800);
    }
  }
  placed("not turned");
  memset(glass, 0xAA, sizeof glass); scene(); memcpy(upright, glass, sizeof glass);   // (placed() drew its own letter)

  memset(glass, 0xAA, sizeof glass);
  lcd_flip_set(1); scene();
  expect("turned: nothing drawn outside the panel or past its window", !outside && !overrun);
  { int bad = 0, fx = -1, fy = -1;
    for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++)
      if (glass[PH - 1 - y][PW - 1 - x] != upright[y][x]) { if (!bad) { fx = x; fy = y; } bad++; }
    if (bad) printf("       %d pixels differ, first at %d,%d\n", bad, fx, fy);
    expect("turned: every pixel is on the opposite spot of the glass", bad == 0); }
  expect("turned: the flag reads back", lcd_flip_get() == 1);
  { static uint16_t keep[PH][PW]; memcpy(keep, glass, sizeof glass); placed("turned"); memcpy(glass, keep, sizeof glass); }

  memset(glass, 0xAA, sizeof glass);
  lcd_flip_set(0); scene();
  expect("and not turned again is the first picture exactly", memcmp(glass, upright, sizeof glass) == 0 && lcd_flip_get() == 0);
}

int main(void) {
  run(0);
  run(1);
  run(0);   // and upright again after being on its side: nothing of that state is left behind
  printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
  return fails != 0;
}
