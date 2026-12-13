/*
 * Dude Tested UI screens, landscape layout (DT_LAND): #included at the end of dt_screens.c, beside
 * the portrait builders, and used while dt_land is set (Settings > Screen > Ports left / right).
 * 533 x 320 layout pixels, drawn 799 x 480 on the NanoVNA-F V2 held on its side. dt_screens.c gives
 * the names this file shares with the portrait builders an l_ prefix while it is compiled.
 *
 * Every screen is the same two columns under the status bar, with the keys along the bottom:
 *   left   the number that matters and its detail rows (or the list)
 *   right  the picture or the words that go with it (graph, meter, chart, keypad, instructions)
 * The model (dt_model_t) and the key layout are the portrait ones; only the drawing and the touch
 * geometry differ, and the touch geometry lives in the functions and constants dt_ui.c already asks
 * (dt_list_hit, dt_key_at, dt_chart_hit, dt_coax_hit, dt_kp_key_at, dt_vf_key_at, DT_CHECK_*...).
 *
 * The look ("HUD"): chamfered keys, bracketed panels, and the owner's call sign (callsign.txt on the
 * update drive) as the badge at the top left of every screen, where the portrait layout says "DT".
 *
 * Landscape layout and HUD theme: slagathor34.
 * GPL v3 or later, same as NanoVNA-D.
 */
const char *dt_land_call;                     // the owner's line (callsign.txt), or NULL: set by dt_ui.c

#undef CW

#define CW   DT_COL_W                         // left column: x 0 .. CW-1
#define RX   (DT_COL_W + 1)                   // right column starts here (one line of divider between them)
#define RW   (DT_W - RX)
#define CY0  DT_STATUS_H                      // content: y CY0 .. CY1-1
#define CY1  DT_KEYS_Y
#define LPAD 12                               // text inset in a column
#define TXTW (CW - 2 * LPAD)                  // wrapped text width in a column

//------------------------------------------------------------------------------
// Shared pieces
//------------------------------------------------------------------------------
// A box with its top left and bottom right corners cut off
static void l_cham(int x, int y, int w, int h, int c, dt_color_t col) {
  int16_t p[12] = {(int16_t)(x + c), (int16_t)y, (int16_t)(x + w), (int16_t)y, (int16_t)(x + w), (int16_t)(y + h - c),
                   (int16_t)(x + w - c), (int16_t)(y + h), (int16_t)x, (int16_t)(y + h), (int16_t)x, (int16_t)(y + c)};
  dt_poly(p, 6, col);
}
static void l_cham_line(int x, int y, int w, int h, int c, dt_color_t col) {
  w--; h--;
  int16_t p[14] = {(int16_t)(x + c), (int16_t)y, (int16_t)(x + w), (int16_t)y, (int16_t)(x + w), (int16_t)(y + h - c),
                   (int16_t)(x + w - c), (int16_t)(y + h), (int16_t)x, (int16_t)(y + h), (int16_t)x, (int16_t)(y + c),
                   (int16_t)(x + c), (int16_t)y};
  dt_polyline(p, 7, 1, col);
}
// Corner brackets round a box
static void l_brackets(int x, int y, int w, int h, int n, dt_color_t c) {
  dt_rect(x, y, n, 2, c);                 dt_rect(x, y, 2, n, c);
  dt_rect(x + w - n, y, n, 2, c);         dt_rect(x + w - 2, y, 2, n, c);
  dt_rect(x, y + h - 2, n, 2, c);         dt_rect(x, y + h - n, 2, n, c);
  dt_rect(x + w - n, y + h - 2, n, 2, c); dt_rect(x + w - 2, y + h - n, 2, n, c);
}
// The panel behind a screen's main number
static void l_hero(int x, int y, int w, int h) {
  dt_rect(x, y, w, h - 1, T->panel);
  l_brackets(x + 3, y + 3, w - 6, h - 7, 9, T->accent);
}
// The selected row of a list
static void l_sel(int x, int y, int w, int h, dt_color_t bar) {
  dt_rect(x, y, w, h - 1, T->panel);
  dt_rect(x, y, 4, h - 1, bar);
  dt_rect(x + 4, y, 8, 2, bar);
  dt_rect(x + 4, y + h - 3, 8, 2, bar);
}
// Label on the left, value on the right, inside the column that starts at x0 and is w wide
// A value too long to clear its label ("1250 ohm -88.5 deg Q 150.2") is drawn in the small font.
static void l_row(int x0, int w, int y, int h, const char *label, const char *value, dt_color_t vc) {
  dt_text(x0 + LPAD, y + (h - dt_font_body.height) / 2, &dt_font_body, T->muted, DT_LEFT, label);
  if (value) {
    int room = w - LPAD - 10 - 10 - dt_text_width(&dt_font_body, label);
    const dt_font_t *f = dt_text_width(&dt_font_body, value) <= room ? &dt_font_body : &dt_font_small;
    dt_text(x0 + w - 10, y + (h - f->height) / 2, f, vc, DT_RIGHT, value);
  }
  dt_hline(x0 + 8, y + h - 1, w - 16, 1, T->rule);
}
static void l_divider(void) { dt_vline(CW, CY0 + 6, CY1 - CY0 - 12, 1, T->rule); }

// The badge: the call sign up to its first space (eight characters at most), in capitals, or "DT"
static const char *l_badge(void) {
  char b[9];
  int n = 0;
  // In capitals: the badge's bold font has no small letters, and a call sign is written that way
  if (dt_land_call) while (n < 8 && dt_land_call[n] && dt_land_call[n] != ' ') {
    char c = dt_land_call[n];
    b[n++] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
  }
  if (!n) return "DT";
  b[n] = 0;
  return dt_strdup(b);
}

static void l_status(const dt_model_t *m) {
  char buf[8];
  int h = DT_STATUS_H;
  const char *bd = l_badge();
  int bw = dt_text_width(&dt_font_bodyb, bd) + 24;
  { int16_t p[8] = {0, 0, (int16_t)bw, 0, (int16_t)(bw - 9), (int16_t)(h - 1), 0, (int16_t)(h - 1)};
    dt_poly(p, 4, T->accent); }
  { int16_t p[8] = {(int16_t)(bw + 3), 0, (int16_t)(bw + 7), 0, (int16_t)(bw - 2), (int16_t)(h - 1), (int16_t)(bw - 6), (int16_t)(h - 1)};
    dt_poly(p, 4, T->border); }
  dt_text(8, 3, &dt_font_bodyb, T->on_accent, DT_LEFT, bd);
  int x = bw + 12;
  int w = dt_text_width(&dt_font_small, m->title) + 10;
  dt_text(x, 5, &dt_font_small, T->accent_text, DT_LEFT, m->title);
  if (m->help) {                                      // "?" in a box: tap the title for help
    int hx = x + w;
    dt_frame(hx, 3, 15, 15, 1, T->muted);
    dt_text(hx + 8, 4, &dt_font_small, T->muted, DT_CENTER, "?");
  }
  // right side cells, laid out from the right edge
  int r = DT_W;
  if (m->battery >= 0) {
    char *e = dt_fmt_uint(buf, m->battery); e[0] = '%'; e[1] = 0;
    w = dt_text_width(&dt_font_small, buf) + 14;
    r -= w;
    dt_text(r + 7, 5, &dt_font_small, T->text, DT_LEFT, dt_strdup(buf));
    dt_vline(r, 5, h - 11, 1, T->border);
  }
  if (m->z75) {
    w = dt_text_width(&dt_font_small, "75 " OHM) + 14;
    r -= w;
    dt_text(r + 7, 5, &dt_font_small, T->accent_text, DT_LEFT, "75 " OHM);
    dt_vline(r, 5, h - 11, 1, T->border);
  }
  if (m->cal >= 0) {
    const char *s = m->cal == 2 ? "STARTER" : m->cal ? "CAL OK" : "NO CAL";
    w = dt_text_width(&dt_font_small, s) + 14;
    r -= w;
    dt_text(r + 7, 5, &dt_font_small, m->cal == 1 ? T->text : T->warn, DT_LEFT, s);
    dt_vline(r, 5, h - 11, 1, T->border);
  }
  if (m->band) {
    w = dt_text_width(&dt_font_small, m->band) + 14;
    r -= w;
    dt_text(r + 7, 5, &dt_font_small, T->text, DT_LEFT, m->band);
    dt_vline(r, 5, h - 11, 1, T->border);
  }
  dt_hline(0, h - 1, DT_W, 1, T->border);
  dt_hline(0, h - 1, bw - 9, 1, T->accent);
}

// The keys keep the portrait order and geometry (key_geometry, dt_key_at): a row along the bottom
static void l_keys(const dt_model_t *m) {
  int n = key_count(m);
  if (!n) return;
  dt_hline(0, DT_KEYS_Y, DT_W, 1, T->border);
  for (int pos = 0; pos < n; pos++) {
    int x, w, k = key_index(n, pos);
    key_geometry(m, pos, &x, &w);
    bool main = (k == n - 1);
    int bx = x + 3, bw = w - 6, by = DT_KEYS_Y + 5, bh = DT_KEYS_H - 9;
    if (main) l_cham(bx, by, bw, bh, 9, T->accent);
    else { l_cham(bx, by, bw, bh, 9, T->panel); l_cham_line(bx, by, bw, bh, 9, T->border); dt_rect(bx + 12, by + bh - 4, 16, 2, T->accent); }
    dt_color_t c = main ? T->on_accent : T->accent_text;
    if (m->keys[k][0] == DT_KEY_DOWN[0])    tri_down(x + w / 2, by + bh / 2, 9, c);
    else if (m->keys[k][0] == DT_KEY_UP[0]) tri_up(x + w / 2, by + bh / 2, 9, c);
    else dt_text(x + w / 2, by + (bh - dt_font_bodyb.height) / 2, &dt_font_bodyb, c, DT_CENTER, m->keys[k]);
  }
}

//------------------------------------------------------------------------------
// Lists: one column of up to six rows on the left, or two columns
//------------------------------------------------------------------------------
// Where row i of an n-row list is drawn. base_h: the row height when there is room.
void dt_list_cell(int n, int base_h, int i, int *x, int *y, int *w, int *h) {
  int cols = n > 6 ? 2 : 1, rows = (n + cols - 1) / cols;
  int rh = base_h;
  if (rows * rh > CY1 - CY0) rh = (CY1 - CY0) / rows;
  int col = i / rows;
  *x = col ? RX : 0; *w = col ? RW : CW;
  *y = CY0 + (i % rows) * rh; *h = rh;
}
int dt_list_hit(int n, int base_h, int x, int y) {
  for (int i = 0; i < n; i++) {
    int cx, cy, cw, ch;
    dt_list_cell(n, base_h, i, &cx, &cy, &cw, &ch);
    if (x >= cx && x < cx + cw && y >= cy && y < cy + ch) return i;
  }
  return -1;
}

// Room for row i's label, between its number and its value. *stars: the rating fits as well.
// The selected row's arrow is allowed for on every row, so the list's font does not change as the
// selection moves over its tightest row.
static int list_room(const dt_model_t *m, int i, int w, bool *stars) {
  const dt_item_t *it = &m->items[i];
  int room = w - (LPAD + 2) - (m->numbered ? 22 : 0) - 10 - 16;
  if (it->value) room -= dt_text_width(&dt_font_small, it->value) + 10;
  // The rating only where the smallest label still fits beside it ("#10  ADS-B 1090" does not)
  *stars = it->value && it->stars && dt_text_width(&dt_font_small, it->label) <= room - (5 * 12 + 6);
  if (*stars) room -= 5 * 12 + 6;
  return room;
}

static void build_list(const dt_model_t *m, int row_h) {
  char num[4];
  int n = m->n_items, bottom = CY0;
  // One font for every label of the list: the largest that the tightest row has room for
  // (never the bold body font: it only has the capitals the key labels need)
  static const dt_font_t *const fonts[3] = {&dt_font_big, &dt_font_body, &dt_font_small};
  int level = 0;
  for (int i = 0; i < n; i++) {
    int x, y, w, h; bool st;
    dt_list_cell(n, row_h, i, &x, &y, &w, &h);
    int room = list_room(m, i, w, &st);
    while (level < 2 && dt_text_width(fonts[level], m->items[i].label) > room) level++;
  }
  const dt_font_t *f = fonts[level];
  for (int i = 0; i < n; i++) {
    int x, y, w, h;
    dt_list_cell(n, row_h, i, &x, &y, &w, &h);
    if (y + h > bottom) bottom = y + h;
    const dt_item_t *it = &m->items[i];
    bool sel = (i == m->sel);
    if (sel) l_sel(x, y, w, h, T->accent);
    else dt_hline(x + 8, y + h - 1, w - 16, 1, T->rule);
    int tx = x + LPAD + 2;
    if (m->numbered) {
      char *e = dt_fmt_uint(num, i + 1);
      if (i + 1 < 10) { num[1] = num[0]; num[0] = '0'; num[2] = 0; (void)e; }
      dt_text(tx, y + (h - dt_font_small.height) / 2, &dt_font_small, T->muted, DT_LEFT, dt_strdup(num));
      tx += 22;
    }
    int r = x + w - 10;
    if (sel) { tri_right(r - 4, y + h / 2, 6, T->accent_text); r -= 16; }
    if (it->value) {
      bool st;
      list_room(m, i, w, &st);
      dt_color_t vc = it->value_good ? T->good : it->value_warn ? T->warn : (sel ? T->accent_text : T->muted);
      dt_text(r, y + (h - dt_font_small.height) / 2, &dt_font_small, vc, DT_RIGHT, it->value);
      if (st) rating(r - dt_text_width(&dt_font_small, it->value) - 10, y + (h - 9) / 2, 9, it->stars);
    }
    dt_text(tx, y + (h - f->height) / 2, f, sel ? T->accent_text : T->text, DT_LEFT, it->label);
  }
  if (n > 6) dt_vline(CW, CY0 + 6, bottom - CY0 - 12, 1, T->rule);
  if (!m->note) return;
  if (n <= 6) {                                  // one column: the note has the right column to itself
    l_divider();
    wrap(RX + LPAD, CY0 + 12, RW - 2 * LPAD, &dt_font_body, T->para, m->note, 18);
  } else if (bottom + 12 + 18 * wrap_lines(DT_W - 2 * LPAD - 8, &dt_font_body, m->note) <= CY1 - 2) {
    wrap(LPAD + 4, bottom + 10, DT_W - 2 * LPAD - 8, &dt_font_body, T->para, m->note, 18);   // two columns: under them, if it fits
  }
}

// The owner's line. A two-column menu with an odd number of rows has one cell free, bottom right:
// it goes there. Otherwise on the last line above the keys, if the note has not taken it.
static void build_owner(const dt_model_t *m) {
  int x, y, w, h, n = m->n_items;
  if (!m->owner || n < 1) return;
  bool cell = n > 6 && (n & 1);
  dt_list_cell(n, DT_MENU_ROW_H, n > 6 ? (n + 1) / 2 - 1 : n - 1, &x, &y, &w, &h);
  if (!cell && (m->note || CY1 - (y + h) < dt_font_body.height + 8)) return;
  const dt_font_t *f = &dt_font_body;
  const char *s = m->owner;
  int room = cell ? RW - 24 : DT_W - 40;
  if (dt_text_width(f, s) > room) f = &dt_font_small;
  if (dt_text_width(f, s) > room) {             // still too wide: cut the end
    char cut[72];
    int n = (int)strlen(s);
    if (n > (int)sizeof cut - 3) n = sizeof cut - 3;
    memcpy(cut, s, n);
    do { strcpy(cut + n, ".."); } while (dt_text_width(f, cut) > room && --n > 0);
    s = dt_strdup(cut);
  }
  if (cell) {
    l_brackets(RX + 8, y + 5, RW - 16, h - 11, 8, T->border);
    dt_text(RX + RW / 2, y + (h - f->height) / 2, f, T->accent_text, DT_CENTER, s);
    return;
  }
  dt_text(DT_W / 2, CY1 - f->height - 8, f, T->accent_text, DT_CENTER, s);
}

//------------------------------------------------------------------------------
// Antenna check: SWR and its rows on the left, what to do and the graph on the right
//------------------------------------------------------------------------------
#define G_X (RX + 10)
#define G_Y (CY0 + 66)
#define G_W (RW - 20)
#define G_H (CY1 - G_Y - 22)

static int graph_x(const dt_model_t *m, uint32_t f) {
  if (m->f1 <= m->f0) return G_X;
  if (f < m->f0) f = m->f0;
  if (f > m->f1) f = m->f1;
  return G_X + (int)((float)(f - m->f0) * G_W / (float)(m->f1 - m->f0));
}
static int graph_y(float swr) {
  if (!(swr < 4.0f)) swr = 4.0f;                    // scale 1..4
  if (swr < 1.0f) swr = 1.0f;
  return G_Y + G_H - (int)((swr - 1.0f) * G_H / 3.0f);
}

// "50.2 + j1.3 ohm"
static char *l_fmt_z(char *p, float r, float x) {
  p = dt_fmt_fixed(p, r, 1);
  p = cat(p, x < 0 ? " " MINUS " j" : " + j");
  p = dt_fmt_fixed(p, x < 0 ? -x : x, 1);
  return cat(p, " " OHM);
}

static void build_check(const dt_model_t *m) {
  char b1[40], b2[40];   // the longest: "dip is 3000.00 MHz above target", 31 characters
  int y = CY0, h = DT_HERO_H;
  bool ok = (m->flags & DTM_VALID) && !(m->flags & DTM_OPEN);
  l_hero(0, y, CW, h);
  dt_text(LPAD + 2, y + 7, &dt_font_small, T->muted, DT_LEFT, "SWR AT TARGET");
  if (!(m->flags & DTM_VALID)) {
    dt_text(LPAD + 2, y + 38, &dt_font_big, T->muted, DT_LEFT, "Sweeping...");
  } else if (m->flags & DTM_OPEN) {
    dt_text(LPAD + 2, y + 24, &dt_font_title, T->warn, DT_LEFT, "No load");
    dt_text(LPAD + 2, y + 62, &dt_font_body, T->para, DT_LEFT, "Check coax and connector");
  } else {
    float ts = m->t_swr;                             // the big number: SWR where you'll operate
    if (ts < 9.995f) dt_fmt_fixed(b1, ts, 2); else strcpy(b1, "HI");
    dt_text(LPAD - 2, y + 2, &dt_font_huge, T->strong, DT_LEFT, dt_strdup(b1));
    const char *tag; dt_color_t tc;
    if (m->flags & DTM_FLAT)   { tag = "FLAT"; tc = T->warn; }
    else if (ts <= 1.5f)       { tag = "GOOD"; tc = T->good; }
    else if (ts <= 2.0f)       { tag = "OK";   tc = T->text; }
    else                       { tag = "HIGH"; tc = T->warn; }
    dt_text(CW - 12, y + 22, &dt_font_big, tc, DT_RIGHT, tag);
    if (m->ref_label) dt_text(CW - 12, y + 7, &dt_font_small, T->muted, DT_RIGHT, m->ref_label);
    else dt_text(CW - 12, y + 50, &dt_font_small, T->muted, DT_RIGHT, ts <= 1.5f ? "under 1.5 : 1" : ts <= 2.0f ? "under 2 : 1" : "over 2 : 1");
    if (m->stars && !(m->flags & DTM_FLAT)) rating(CW - 12, y + 70, 12, m->stars);
  }
  y += h;
  int rh = DT_CHECK_ROW_H;
  // Best SWR in the sweep and where it is; at the sweep edge the real dip is further out
  dt_color_t bc = T->text;
  if (ok) {
    char *p = m->swr < 9.995f ? dt_fmt_fixed(b1, m->swr, 2) : cat(b1, "HI");
    if (m->flags & DTM_DIP_BELOW)      { cat(p, " at low edge");  bc = T->warn; }
    else if (m->flags & DTM_DIP_ABOVE) { cat(p, " at high edge"); bc = T->warn; }
    else { p = cat(p, " at "); dt_fmt_freq(p, m->f_dip); }
  }
  l_row(0, CW, y, rh, "BEST SWR", ok ? dt_strdup(b1) : "-", bc); y += rh;
  if (ok) l_fmt_z(b1, m->t_r, m->t_x);
  l_row(0, CW, y, rh, "Z AT TARGET", ok ? dt_strdup(b1) : "-", T->text); y += rh;
  if (m->flags & DTM_BW_VALID) {
    char *p = b1;
    if (m->flags & (DTM_BW_EDGE_LO | DTM_BW_EDGE_HI)) *p++ = '>';
    dt_fmt_freq(p, m->bw);
  } else strcpy(b1, "none");
  l_row(0, CW, y, rh, "2:1 WIDTH", ok ? dt_strdup(b1) : "-", T->text); y += rh;
  if (ok && m->band_hi > m->band_lo) {
    char *p = dt_fmt_fixed(b1, m->swr_edge_lo, 2);
    p = cat(p, "  " MDOT "  ");
    dt_fmt_fixed(p, m->swr_edge_hi, 2);
    l_row(0, CW, y, rh, "BAND EDGES", dt_strdup(b1), T->text);
  } else l_row(0, CW, y, rh, "BAND EDGES", "-", T->text);
  y += rh;
  dt_fmt_freq(b2, m->target);
  { // drawn as a field, so it reads as something to tap (y is DT_CHECK_TARGET_Y)
    const char *tv = dt_strdup(b2);
    int tw = dt_text_width(&dt_font_body, tv) + 16;
    dt_frame(CW - 2 - tw, y + 2, tw, rh - 5, 1, T->accent);
    l_row(0, CW, y, rh, "TARGET (TAP)", tv, T->accent_text); y += rh;
  }
  l_row(0, CW, y, DT_CHECK_MODE_H, "MODE (TAP OR PUSH)", m->mode ? m->mode : "-", T->accent_text);
  l_divider();
  // Right column, top: what to do
  int ax = RX + LPAD, ay = CY0 + 6;
  if (m->uncal) {
    dt_text(ax, ay, &dt_font_bodyb, T->warn, DT_LEFT, "NOT CALIBRATED");
    wrap(ax, ay + 20, RW - 2 * LPAD, &dt_font_small, T->muted, "Readings are rough. Press CAL to calibrate.", 15);
  } else if (ok && !(m->flags & DTM_FLAT)) {
    float ratio = (float)m->f_dip / (float)m->target;
    float pct = (ratio < 1.0f ? 1.0f - ratio : ratio - 1.0f) * 100.0f;
    const char *what; int dir = 0;
    if (m->flags & DTM_DIP_BELOW)      { what = "SHORTEN"; dir = -1; b1[0] = 0; }
    else if (m->flags & DTM_DIP_ABOVE) { what = "LENGTHEN"; dir = 1; b1[0] = 0; }
    else if (pct < 0.3f)               { what = "ON TARGET"; b1[0] = 0; }
    else { what = ratio < 1.0f ? "SHORTEN " : "LENGTHEN "; dir = ratio < 1.0f ? -1 : 1;
           char *p = dt_fmt_fixed(b1, pct, 1); cat(p, "%"); }
    char line[24]; strcpy(line, what); strcat(line, b1);
    if (dir < 0) tri_down(ax + 8, ay + 13, 8, T->accent_text);
    if (dir > 0) tri_up(ax + 8, ay + 13, 8, T->accent_text);
    if (!dir)    check_mark(ax, ay + 6, 14, 3, T->good);
    dt_text(ax + 24, ay, &dt_font_big, dir ? T->accent_text : T->good, DT_LEFT, dt_strdup(line));
    if (m->flags & (DTM_DIP_BELOW | DTM_DIP_ABOVE))
      dt_text(ax + 24, ay + 30, &dt_font_small, T->muted, DT_LEFT, "the dip is outside the sweep");
    else if (dir) {
      uint32_t diff = m->f_dip > m->target ? m->f_dip - m->target : m->target - m->f_dip;
      char *p = cat(b2, "dip is "); p = dt_fmt_freq(p, diff); cat(p, dir < 0 ? " below target" : " above target");
      dt_text(ax + 24, ay + 30, &dt_font_small, T->muted, DT_LEFT, dt_strdup(b2));
    }
  } else if (ok) {
    dt_text(ax, ay, &dt_font_bodyb, T->para, DT_LEFT, "NO DIP");
    wrap(ax, ay + 20, RW - 2 * LPAD, &dt_font_small, T->muted, "Broadband antenna, dummy load or lossy coax.", 15);
  }
  // Graph
  if (m->band_hi > m->band_lo) {
    int bx0 = graph_x(m, m->band_lo), bx1 = graph_x(m, m->band_hi);
    dt_rect(bx0, G_Y, bx1 - bx0, G_H, T->band_fill);
  }
  dt_hdash(G_X, graph_y(2.0f), G_W, 1, 4, 3, T->two_line);
  dt_hline(G_X, graph_y(3.0f), G_W, 1, T->rule);
  dt_frame(G_X, G_Y, G_W, G_H, 1, T->border);
  l_brackets(G_X - 3, G_Y - 3, G_W + 6, G_H + 6, 8, T->border);
  if (m->band_hi > m->band_lo) {
    dt_vline(graph_x(m, m->band_lo), G_Y, G_H, 1, T->accent);
    dt_vline(graph_x(m, m->band_hi), G_Y, G_H, 1, T->accent);
    if (m->band) dt_text(graph_x(m, m->band_lo) + 4, G_Y + 3, &dt_font_small, T->accent_text, DT_LEFT, m->band);
  }
  dt_vdash(graph_x(m, m->target), G_Y, G_H, 1, 2, 3, T->accent);
  dt_text(G_X + 4, graph_y(2.0f) - 13, &dt_font_small, T->two_line, DT_LEFT, "2:1");
  if (m->ref_curve && m->ref_n >= 2) {             // saved result, thin and muted under the live curve
    int16_t *pts = dt_pts;
    for (int i = 0; i < m->ref_n; i++) {
      pts[2 * i] = graph_x(m, m->ref_f0 + (uint32_t)((uint64_t)(m->ref_f1 - m->ref_f0) * i / (m->ref_n - 1)));
      pts[2 * i + 1] = graph_y(m->ref_curve[i] / 100.0f);
    }
    dt_polyline(pts, m->ref_n, 1, T->text);
  }
  if (m->curve_n >= 2) {
    int16_t *pts = dt_pts;
    for (int i = 0; i < m->curve_n; i++) {
      pts[2 * i] = G_X + i * (G_W - 1) / (m->curve_n - 1);
      pts[2 * i + 1] = graph_y(m->curve[i]);
    }
    dt_polyline(pts, m->curve_n, 2, T->trace_color);
  }
  if (ok) dt_vline(graph_x(m, m->f_dip) - 1, G_Y, G_H, 2, T->strong);
  dt_fmt_fixed(b1, m->f0 / 1e6f, 3);
  dt_fmt_fixed(b2, m->f1 / 1e6f, 3);
  dt_text(G_X, G_Y + G_H + 4, &dt_font_small, T->muted, DT_LEFT, dt_strdup(b1));
  dt_text(G_X + G_W / 2, G_Y + G_H + 4, &dt_font_small, T->muted, DT_CENTER, "MHz");
  dt_text(G_X + G_W, G_Y + G_H + 4, &dt_font_small, T->muted, DT_RIGHT, dt_strdup(b2));
}

//------------------------------------------------------------------------------
// Tune: one frequency, live
//------------------------------------------------------------------------------
// SWR meter position for swr (1 at the left, 3 and up at the right)
static int meter_x(float swr, int x0, int w) {
  float v = swr <= 1.0f ? 0.0f : (swr >= 3.0f ? 1.0f : (swr - 1.0f) / (swr + 1.0f) * 2.0f);   // |gamma| scaled: 3:1 -> 1
  return x0 + (int)(v * (w - 1));
}

static void build_tune(const dt_model_t *m) {
  char b1[40];
  int y = CY0, h = DT_HERO_H;
  bool ok = (m->flags & DTM_VALID) && !(m->flags & DTM_OPEN);
  l_hero(0, y, CW, h);
  dt_text(LPAD + 2, y + 7, &dt_font_small, T->muted, DT_LEFT, "SWR");
  if (!(m->flags & DTM_VALID)) dt_text(LPAD + 2, y + 38, &dt_font_big, T->muted, DT_LEFT, "Measuring...");
  else if (m->flags & DTM_OPEN) {
    dt_text(LPAD + 2, y + 24, &dt_font_title, T->warn, DT_LEFT, "No load");
    dt_text(LPAD + 2, y + 62, &dt_font_body, T->para, DT_LEFT, "Check coax and connector");
  } else {
    if (m->swr < 9.995f) dt_fmt_fixed(b1, m->swr, 2); else strcpy(b1, "HI");
    dt_text(LPAD - 2, y + 2, &dt_font_huge, T->strong, DT_LEFT, dt_strdup(b1));
    const char *tag = m->swr <= 1.5f ? "GOOD" : m->swr <= 2.0f ? "OK" : "HIGH";
    dt_text(CW - 12, y + 22, &dt_font_big, m->swr <= 1.5f ? T->good : m->swr <= 2.0f ? T->text : T->warn, DT_RIGHT, tag);
    if (m->tune_best > 0.0f && m->tune_best < 9.995f) {
      char *p = cat(b1, "best "); dt_fmt_fixed(p, m->tune_best, 2);
      dt_text(CW - 12, y + 50, &dt_font_small, T->muted, DT_RIGHT, dt_strdup(b1));
    }
    if (m->stars) rating(CW - 12, y + 70, 12, m->stars);
  }
  y += h;
  int rh = DT_CHECK_ROW_H;
  dt_fmt_freq(b1, m->tune_f);
  { const char *fv = dt_strdup(b1);                  // a field: tap it to type a frequency
    int tw = dt_text_width(&dt_font_body, fv) + 16;
    dt_frame(CW - 2 - tw, y + 2, tw, rh - 5, 1, T->accent);
    l_row(0, CW, y, rh, "FREQUENCY (TAP)", fv, T->accent_text); y += rh; }
  dt_fmt_freq(b1, m->tune_step);
  l_row(0, CW, y, rh, "STEP", dt_strdup(b1), T->text); y += rh;
  if (ok) l_fmt_z(b1, m->r, m->x);
  l_row(0, CW, y, rh, "IMPEDANCE", ok ? dt_strdup(b1) : "-", T->text); y += rh;
  const char *lc_label = "SERIES L / C";
  if (ok) {
    float w = 6.2831853f * (float)m->tune_f, ax = m->x < 0 ? -m->x : m->x;
    if (ax < 0.5f) strcpy(b1, "resonant");
    else if (m->x > 0) {                               // inductive
      float l = m->x / w * 1e9f; lc_label = "SERIES L";
      char *p = dt_fmt_fixed(b1, l >= 1000.0f ? l / 1000.0f : l, l >= 1000.0f ? 2 : 0); cat(p, l >= 1000.0f ? " uH" : " nH");
    } else {                                           // capacitive
      float c = 1e12f / (w * ax); lc_label = "SERIES C";
      char *p = dt_fmt_fixed(b1, c >= 1000.0f ? c / 1000.0f : c, c >= 1000.0f ? 2 : 0); cat(p, c >= 1000.0f ? " nF" : " pF");
    }
  }
  l_row(0, CW, y, rh, lc_label, ok ? dt_strdup(b1) : "-", T->text); y += rh;
  if (ok) {
    float g = (m->swr - 1.0f) / (m->swr + 1.0f);
    if (g > 0.0001f) { char *p = dt_fmt_fixed(b1, -20.0f * log10f(g), 1); cat(p, " dB"); } else strcpy(b1, "> 80 dB");
  }
  l_row(0, CW, y, rh, "RETURN LOSS", ok ? dt_strdup(b1) : "-", T->text); y += rh;
  if (ok) {                                           // |Z|, phase and Q of the impedance
    float z = sqrtf(m->r * m->r + m->x * m->x), ph = atan2f(m->x, m->r) * 57.29578f;
    char *p = dt_fmt_fixed(b1, z, z < 100 ? 1 : 0); p = cat(p, " " OHM "  ");
    if (ph < 0) { p = cat(p, MINUS); ph = -ph; }
    p = dt_fmt_fixed(p, ph, 1); p = cat(p, "\x82  Q ");
    float q = m->r > 0.01f ? (m->x < 0 ? -m->x : m->x) / m->r : 999;
    dt_fmt_fixed(p, q > 999 ? 999 : q, q < 10 ? 2 : 1);
  }
  l_row(0, CW, y, rh, "|Z| PHASE Q", ok ? dt_strdup(b1) : "-", T->text);
  l_divider();
  // Right column: the meter, then the words
  int x0 = RX + LPAD, w = RW - 2 * LPAD, bh = 30;
  y = CY0 + 10;
  dt_text(x0, y, &dt_font_small, T->muted, DT_LEFT, "SWR METER");
  y += 22;
  dt_rect(x0, y, w, bh, T->panel);
  l_brackets(x0 - 3, y - 3, w + 6, bh + 6, 8, T->border);
  if (ok) {
    int xe = meter_x(m->swr, x0, w);
    dt_rect(x0, y, xe - x0 + 1, bh, m->swr <= 1.5f ? T->good : m->swr <= 2.0f ? T->accent : T->warn);
    if (m->tune_best > 0.0f) dt_vline(meter_x(m->tune_best, x0, w), y - 5, bh + 10, 2, T->strong);
  }
  static const float ticks[] = {1.0f, 1.5f, 2.0f, 3.0f};
  static const char *const tick_txt[] = {"1", "1.5", "2", "3+"};
  for (int i = 0; i < 4; i++) {
    int tx = meter_x(ticks[i], x0, w);
    dt_vline(tx, y + bh + 3, 5, 1, T->muted);
    dt_text(tx, y + bh + 10, &dt_font_small, T->muted, i == 0 ? DT_LEFT : i == 3 ? DT_RIGHT : DT_CENTER, tick_txt[i]);
  }
  y += bh + 40;
  if (m->uncal) {
    dt_text(x0, y, &dt_font_bodyb, T->warn, DT_LEFT, "NOT CALIBRATED HERE");
    wrap(x0, y + 20, w, &dt_font_small, T->muted, "No calibration covers this frequency.", 15);
  } else
    wrap(x0, y, w, &dt_font_small, T->para, "FREQ or tap the frequency to type one. Jog or " MINUS " / + moves it, STEP sets the step. White line: best SWR seen.", 16);
}

//------------------------------------------------------------------------------
// Calibration wizard
//------------------------------------------------------------------------------
static const char *const cal_part[3] = {"OPEN", "SHORT", "LOAD"};
#define DT_PORT1_HINT "Screw the OPEN onto PORT 1. Finger-tight is enough."

static void cal_header(const dt_model_t *m, int y, const char *right) {
  char b[48], *p;
  p = cat(b, "CALIBRATE " MDOT " ");
  p = cat(p, m->cal_name ? m->cal_name : "");
  dt_text(LPAD + 2, y + 5, &dt_font_small, T->accent_text, DT_LEFT, dt_strdup(b));
  dt_text(DT_W - 12, y + 5, &dt_font_small, T->muted, DT_RIGHT, right);
  dt_hline(0, y + DT_STATUS_H - 1, DT_W, 1, T->border);
  dt_hline(0, y + DT_STATUS_H - 1, 60, 1, T->accent);
}

static void build_cal_step(const dt_model_t *m) {
  char b[80], step[16];   // longest line: "Step 2 needs the SHORT. Check the part on PORT 1 and measure again." (68 with the NUL)
  char *p = cat(step, "STEP "); p = dt_fmt_uint(p, m->cal_step + 1); cat(p, " OF 3");
  cal_header(m, 0, dt_strdup(step));
  // Left: what to do now, or what went wrong
  if (m->cal_warn) {
    int bx = 8, by = CY0 + 8, bw = CW - 16, bh = CY1 - CY0 - 16;
    dt_frame(bx, by, bw, bh, 2, T->warn);
    int16_t t[6] = {(int16_t)(bx + 24), (int16_t)(by + 12), (int16_t)(bx + 36), (int16_t)(by + 34), (int16_t)(bx + 12), (int16_t)(by + 34)};
    dt_poly(t, 3, T->warn);
    dt_rect(bx + 23, by + 19, 2, 8, T->bg);
    dt_rect(bx + 23, by + 29, 2, 2, T->bg);
    const char *msg = NULL, *head;
    if (m->cal_warn == 4) {
      bool alike = m->cal_step == 2;                 // found at the LOAD step: which of the two was wrong is not known
      head = alike ? "OPEN and LOAD match" : "OPEN read like a LOAD";
      msg = alike ? "One of them was the wrong part. Put the OPEN on PORT 1 and press REDO OPEN."
                  : "Put the OPEN back on PORT 1 and press REDO OPEN.";
    } else {
      p = cat(b, "That reads like ");
      cat(p, m->cal_warn == 1 ? "an OPEN" : m->cal_warn == 2 ? "a SHORT" : "a LOAD");
      head = dt_strdup(b);
      p = cat(b, "Step "); p = dt_fmt_uint(p, m->cal_step + 1); p = cat(p, " needs the ");
      p = cat(p, cal_part[m->cal_step]); cat(p, ". Check the part on PORT 1 and measure again.");
    }
    int hy = by + 44;
    hy += wrap(bx + 14, hy, bw - 28, &dt_font_big, T->warn, head, 26) + 8;
    wrap(bx + 14, hy, bw - 28, &dt_font_body, T->para, msg ? msg : dt_strdup(b), 18);
  } else {
    p = cat(b, "Attach the "); cat(p, cal_part[m->cal_step]);
    dt_text(LPAD + 2, CY0 + 14, &dt_font_title, T->strong, DT_LEFT, dt_strdup(b));
    int y = CY0 + 62;
    if (m->cal_step == 0) y += wrap(LPAD + 2, y, TXTW, &dt_font_body, T->para, DT_PORT1_HINT, 18);
    else {
      p = cat(b, "Swap in the "); p = cat(p, cal_part[m->cal_step]); cat(p, " on PORT 1, then press MEASURE.");
      y += wrap(LPAD + 2, y, TXTW, &dt_font_body, T->para, dt_strdup(b), 18);
    }
    y += 22;
    dt_frame(LPAD + 2, y + 2, 20, 20, 2, T->muted);
    dt_rect(LPAD + 11, y + 6, 2, 2, T->muted);
    dt_rect(LPAD + 11, y + 10, 2, 8, T->muted);
    wrap(LPAD + 34, y, TXTW - 34, &dt_font_body, T->muted,
         "The parts are usually stamped O, S and L. A wrong part is caught at the next step.", 18);
  }
  l_divider();
  // Right: which port, and the three steps
  dt_text(RX + LPAD, CY0 + 12, &dt_font_big, T->accent_text, DT_LEFT, "PORT 1");
  dt_text(RX + RW - 12, CY0 + 18, &dt_font_small, T->muted, DT_RIGHT, "S11 " MDOT " PORT 2 is not used");
  int y = CY0 + 56, rh = 44;
  for (int i = 0; i < 3; i++, y += rh) {
    char n[2] = {(char)('1' + i), 0};
    bool cur = (i == m->cal_step), done = (m->cal_done_mask >> i) & 1;
    if (cur) l_sel(RX, y, RW, rh, m->cal_warn ? T->warn : T->accent);
    else dt_hline(RX + 8, y + rh - 1, RW - 16, 1, T->rule);
    dt_text(RX + LPAD + 2, y + (rh - dt_font_body.height) / 2, &dt_font_body, T->muted, DT_LEFT, dt_strdup(n));
    dt_text(RX + LPAD + 24, y + (rh - dt_font_big.height) / 2, &dt_font_big, cur ? T->accent_text : done ? T->muted : T->text, DT_LEFT, cal_part[i]);
    int r = RX + RW - 12, sy = y + (rh - dt_font_small.height) / 2;
    if (cur && m->cal_busy) dt_text(r, sy, &dt_font_small, T->accent_text, DT_RIGHT, "measuring...");
    else if (cur && m->cal_warn) dt_text(r, sy, &dt_font_small, T->warn, DT_RIGHT, "check part");
    else if (cur) {
      dt_text(r, sy, &dt_font_small, T->accent_text, DT_RIGHT, "now");
      tri_right(r - 34, y + rh / 2, 5, T->accent_text);
    } else if (done) {
      dt_text(r, sy, &dt_font_small, T->good, DT_RIGHT, "done");
      check_mark(r - 46, y + rh / 2 - 5, 10, 2, T->good);
    } else if (i == 2) dt_text(r, sy, &dt_font_small, T->muted, DT_RIGHT, "50 " OHM);
  }
  l_keys(m);
}

static void build_cal_done(const dt_model_t *m) {
  char b[48], *p;
  l_status(m);
  l_divider();
  if (m->cal_save_bad) {                      // flash did not hold it: say so plainly
    dt_frame(LPAD + 2, CY0 + 12, 44, 44, 3, T->warn);
    dt_rect(LPAD + 21, CY0 + 21, 6, 16, T->warn);   // drawn "!" (the title font has no '!')
    dt_rect(LPAD + 21, CY0 + 41, 6, 6, T->warn);
    dt_text(LPAD + 58, CY0 + 10, &dt_font_title, T->warn, DT_LEFT, "Not saved");
    wrap(LPAD + 2, CY0 + 70, TXTW, &dt_font_body, T->para, "Measured, but the flash memory did not keep it.", 18);
    wrap(RX + LPAD, CY0 + 12, RW - 2 * LPAD, &dt_font_body, T->para,
         "The calibration works until you switch off, but it did not save. Try once more; if it fails again, please open an issue on GitHub.", 18);
    l_keys(m);
    return;
  }
  dt_frame(LPAD + 2, CY0 + 12, 44, 44, 3, T->good);
  check_mark(LPAD + 11, CY0 + 23, 26, 5, T->good);
  dt_text(LPAD + 58, CY0 + 8, &dt_font_title, T->strong, DT_LEFT, "Calibrated");
  dt_text(LPAD + 58, CY0 + 44, &dt_font_small, T->muted, DT_LEFT, "PORT 1 " MDOT " open, short, load");
  int y = CY0 + 70, rh = 28;
  dt_hline(8, y - 1, CW - 16, 1, T->border);
  p = dt_fmt_freq(b, m->cal_lo); p = cat(p, " " NDASH " "); dt_fmt_freq(p, m->cal_hi);
  l_row(0, CW, y, rh, "RANGE", dt_strdup(b), T->text); y += rh;
  dt_fmt_uint(b, m->cal_points);
  l_row(0, CW, y, rh, "POINTS", dt_strdup(b), T->text); y += rh;
  l_sel(0, y, CW, rh, T->accent);
  dt_text(LPAD + 4, y + (rh - dt_font_body.height) / 2, &dt_font_body, T->muted, DT_LEFT, "SAVED AS");
  dt_text(CW - 10, y + (rh - dt_font_body.height) / 2, &dt_font_body, T->accent_text, DT_RIGHT, m->cal_name);
  y += rh;
  l_row(0, CW, y, rh, "READY BANDS", m->cal_bands, T->text);
  // Right: the bands, a wider box for a long name ("GMRS/FRS"), wrapping when the row is full
  int cw = 52, ch = 26, gap = 4, x0 = RX + LPAD, cx = x0, cy = CY0 + 12;
  for (int i = 0; i < m->cal_band_n; i++) {
    int w = dt_text_width(&dt_font_body, m->cal_band_list[i]) + 12;
    if (w < cw) w = cw;
    if (cx + w > DT_W - 8 && cx > x0) { cx = x0; cy += ch + gap; }
    dt_frame(cx, cy, w, ch, 1, T->good);
    dt_text(cx + w / 2, cy + (ch - dt_font_body.height) / 2, &dt_font_body, T->good, DT_CENTER, m->cal_band_list[i]);
    cx += w + gap;
  }
  y = cy + (m->cal_band_n ? ch + gap : 0) + 10;
  if (y + 4 * 18 <= CY1)
    wrap(x0, y, RW - 2 * LPAD, &dt_font_body, T->para,
         "Every band preset in this range now uses this calibration. Redo it only if you change cables or adapters.", 18);
  l_keys(m);
}

//------------------------------------------------------------------------------
// About
//------------------------------------------------------------------------------
// A QR code, always dark on white with a 2-module quiet zone, so phones can
// scan it on any theme; label centred underneath
static void qr_block(int x, int y, const dt_qr_t *q, int scale, const char *label) {
  int side = (q->n + 4) * scale;
  dt_rect(x, y, side, side, DT_RGB(255, 255, 255));
  dt_bits(x + 2 * scale, y + 2 * scale, q->bits, q->n, q->stride, scale, DT_RGB(0, 0, 0));
  dt_text(x + side / 2, y + side + 4, &dt_font_small, T->muted, DT_CENTER, label);
}

static void build_about(const dt_model_t *m) {
  l_status(m);
  l_divider();
  l_cham(LPAD + 2, CY0 + 10, 46, 46, 10, T->accent);
  dt_text(LPAD + 25, CY0 + 20, &dt_font_big, T->on_accent, DT_CENTER, "DT");
  dt_text(LPAD + 60, CY0 + 6, &dt_font_title, T->strong, DT_LEFT, "DipStick");
  dt_text(LPAD + 60, CY0 + 40, &dt_font_body, T->text, DT_LEFT, "by Dude Tested");
  dt_text(LPAD + 2, CY0 + 64, &dt_font_small, T->muted, DT_LEFT, m->version ? m->version : "");
  int y = CY0 + 84;
  dt_hline(8, y, CW - 16, 1, T->border);
  y += 8;
  y += wrap(LPAD + 2, y, TXTW, &dt_font_small, T->para,
#if defined(DT_FV3)
            "Free and open source (GPL). Experimental build of the NanoVNA-F V2 port for the NanoVNA-F V3; DipStick was built on NanoVNA-D by DiSlord, from the original NanoVNA by edy555.", 15) + 6;
#else
            "Free and open source (GPL). This port is its own firmware for the NanoVNA-F V2; DipStick was built on NanoVNA-D by DiSlord, from the original NanoVNA by edy555.", 15) + 6;
#endif
  wrap(LPAD + 2, y, TXTW, &dt_font_small, T->muted,
       "Text: Atkinson Hyperlegible, Braille Institute (SIL OFL). Presets: ideas from NanoAnalyzer by pcpackrat.", 15);
  dt_text(RX + RW / 2, CY0 + 10, &dt_font_body, T->strong, DT_CENTER, "Enjoying DipStick?");
  dt_text(RX + RW / 2, CY0 + 28, &dt_font_body, T->text, DT_CENTER, "Scan to say thanks:");
  const int scale = 3, side = (dt_qr_coffee.n + 4) * scale, gap = (RW - 2 * side) / 3;
  qr_block(RX + gap, CY0 + 58, &dt_qr_coffee, scale, "Buy me a coffee");
  qr_block(RX + RW - gap - side, CY0 + 58, &dt_qr_youtube, scale, "Dude Tested");
  if (m->stamp) {                              // easter egg: 5 taps on this screen
    int sw = CW - 16, sh = 64, sx = 8, sy = CY0 + 100;   // over the credits text
    dt_rect(sx, sy, sw, sh, T->bg);
    dt_frame(sx, sy, sw, sh, 3, T->accent);
    dt_frame(sx + 6, sy + 6, sw - 12, sh - 12, 1, T->accent);
    dt_text(sx + sw / 2, sy + (sh - dt_font_big.height) / 2, &dt_font_big, T->accent_text, DT_CENTER, "DUDE APPROVED");
  }
  l_keys(m);
}

//------------------------------------------------------------------------------
// Charts: the marker's numbers in a narrow panel on the left, the chart on the rest
//------------------------------------------------------------------------------
#define CH_PANEL_W (DT_CHART_PX - 10)         // the marker panel: x 0 .. CH_PANEL_W-1
#define SM_CX  (DT_CHART_PX + DT_CHART_PW / 2)
#define SM_CY  (DT_CHART_Y + DT_CHART_H / 2)
#define SM_R   116

static int smith_px(float gr) { return SM_CX + (int)(gr * SM_R + (gr < 0 ? -0.5f : 0.5f)); }
static int smith_py(float gi) { return SM_CY - (int)(gi * SM_R + (gi < 0 ? -0.5f : 0.5f)); }

// Point of the Smith chart for normalised impedance r + jx
static void smith_z(float r, float x, int16_t *p) {
  float dr = (r + 1) * (r + 1) + x * x;              // gamma = (z - 1) / (z + 1)
  float gr = (r * r + x * x - 1) / dr, gi = 2 * x / dr;
  p[0] = (int16_t)smith_px(gr); p[1] = (int16_t)smith_py(gi);
}

// Circle by rotation (no trig in the firmware): n points, closed
static void smith_circle(float cx, float cy, float rad, int n, dt_color_t c) {
  const float cs = 0.99144486f, sn = 0.13052619f;    // cos, sin of 7.5 degrees: n = 48 is a full circle
  float x = rad, y = 0;
  int16_t *p = dt_pts;
  int k = 0;
  for (int i = 0; i <= n; i++) {
    p[2 * k] = (int16_t)smith_px(cx + x); p[2 * k + 1] = (int16_t)smith_py(cy + y); k++;
    float nx = x * cs - y * sn; y = x * sn + y * cs; x = nx;
    if (k > DT_CHART_MAX) break;
  }
  dt_polyline(p, k, 1, c);
}

static void build_smith(const dt_model_t *m) {
  // Grid: outer circle, R = 0.5, 1, 2 circles, X = +-0.5, 1, 2 arcs, real axis
  smith_circle(0, 0, 1, 48, T->border);
  static const float rs[3] = {0.5f, 1, 2};
  for (int i = 0; i < 3; i++) smith_circle(rs[i] / (rs[i] + 1), 0, 1 / (rs[i] + 1), 48, T->rule);
  static const float xs[3] = {0.5f, 1, 2};
  static const float rr[12] = {0, 0.1f, 0.25f, 0.45f, 0.7f, 1, 1.5f, 2.3f, 3.5f, 6, 12, 40};
  for (int i = 0; i < 3; i++)
    for (int sgn = -1; sgn <= 1; sgn += 2) {
      for (int k = 0; k < 12; k++) smith_z(rr[k], sgn * xs[i], &dt_pts[2 * k]);
      dt_polyline(dt_pts, 12, 1, T->rule);
    }
  dt_hline(SM_CX - SM_R, SM_CY, 2 * SM_R, 1, T->rule);
  // 2:1 SWR circle
  smith_circle(0, 0, 1.0f / 3, 48, T->two_line);
  dt_text(smith_px(0.33f) + 3, SM_CY - 15, &dt_font_small, T->two_line, DT_LEFT, "2:1");
  dt_text(SM_CX - SM_R - 4, SM_CY + 3, &dt_font_small, T->muted, DT_RIGHT, "short");
  dt_text(SM_CX + SM_R + 4, SM_CY + 3, &dt_font_small, T->muted, DT_LEFT, "open");
  // Trace and marker
  if (m->chart_n >= 2) {
    for (int i = 0; i < m->chart_n; i++) { dt_pts[2 * i] = (int16_t)smith_px(m->ca[i]); dt_pts[2 * i + 1] = (int16_t)smith_py(m->cb[i]); }
    dt_polyline(dt_pts, m->chart_n, 2, T->trace_color);
    int mx = smith_px(m->ca[m->mk]), my = smith_py(m->cb[m->mk]);
    dt_rect(mx - 4, my - 4, 9, 9, T->strong);
    dt_rect(mx - 2, my - 2, 5, 5, T->bg);
  }
}

static int chart_x(const dt_model_t *m, int i) {
  return DT_CHART_PX + (m->chart_n > 1 ? i * (DT_CHART_PW - 1) / (m->chart_n - 1) : 0);
}
static int chart_fx(const dt_model_t *m, uint32_t f) {     // a frequency on the chart's own width
  if (m->f1 <= m->f0) return DT_CHART_PX;
  if (f < m->f0) f = m->f0;
  if (f > m->f1) f = m->f1;
  return DT_CHART_PX + (int)((float)(f - m->f0) * DT_CHART_PW / (float)(m->f1 - m->f0));
}

// Frame, band shading, band edges and frequency labels shared by SWR and R/X
static void chart_frame(const dt_model_t *m) {
  int x0 = DT_CHART_PX, y0 = DT_CHART_PY, w = DT_CHART_PW, h = DT_CHART_PH;
  if (m->band_hi > m->band_lo) {
    int bx0 = chart_fx(m, m->band_lo), bx1 = chart_fx(m, m->band_hi);
    dt_rect(bx0, y0, bx1 - bx0, h, T->band_fill);
    dt_vline(bx0, y0, h, 1, T->accent);
    dt_vline(bx1, y0, h, 1, T->accent);
    if (m->band) dt_text(bx0 + 4, y0 + 3, &dt_font_small, T->accent_text, DT_LEFT, m->band);
  }
  dt_frame(x0, y0, w, h, 1, T->border);
  l_brackets(x0 - 3, y0 - 3, w + 6, h + 6, 8, T->border);
  char b[16];
  dt_fmt_fixed(b, m->f0 / 1e6f, 3); dt_text(x0, y0 + h + 5, &dt_font_small, T->muted, DT_LEFT, dt_strdup(b));
  dt_text(x0 + w / 2, y0 + h + 5, &dt_font_small, T->muted, DT_CENTER, "MHz");
  dt_fmt_fixed(b, m->f1 / 1e6f, 3); dt_text(x0 + w, y0 + h + 5, &dt_font_small, T->muted, DT_RIGHT, dt_strdup(b));
}

static void chart_marker(const dt_model_t *m) {
  if (m->chart_n < 2) return;
  dt_vline(chart_x(m, m->mk), DT_CHART_PY, DT_CHART_PH, 1, T->strong);
}

static int swr_chart_y(float v, float top) {
  if (!(v < top)) v = top;                            // also catches NaN
  if (v < 1) v = 1;
  return DT_CHART_PY + DT_CHART_PH - 1 - (int)((v - 1) * (DT_CHART_PH - 1) / (top - 1));
}
static int rx_chart_y(float v, float s) {
  if (!(v < s)) v = s;
  if (v < -s) v = -s;
  return DT_CHART_PY + DT_CHART_PH / 2 - (int)(v * (DT_CHART_PH / 2 - 1) / s);
}

static void build_swr_chart(const dt_model_t *m) {
  chart_frame(m);
  float top = 2;                                      // scale 1..top
  for (int i = 0; i < m->chart_n; i++) if (m->ca[i] > top) top = m->ca[i];
  top = top <= 2 ? 2 : top <= 3 ? 3 : top <= 5 ? 5 : 10;
  int y0 = DT_CHART_PY;
  #define SY(v) swr_chart_y(v, top)
  for (int g = 2; g < top; g += top > 5 ? 2 : 1) {
    if (g != 2) dt_hline(DT_CHART_PX, SY(g), DT_CHART_PW, 1, T->rule);
    char b[4] = {(char)('0' + g), 0};
    dt_text(DT_CHART_PX + 4, SY(g) - 13, &dt_font_small, T->muted, DT_LEFT, dt_strdup(b));
  }
  dt_hdash(DT_CHART_PX, SY(2), DT_CHART_PW, 1, 4, 3, T->two_line);
  dt_text(DT_CHART_PX + 4, SY(2) - 13, &dt_font_small, T->two_line, DT_LEFT, "2:1");
  char b[6]; dt_fmt_uint(b, (uint32_t)top);
  dt_text(DT_CHART_PX + 4, y0 + 3, &dt_font_small, T->muted, DT_LEFT, dt_strdup(b));
  if (m->chart_n >= 2) {
    for (int i = 0; i < m->chart_n; i++) { dt_pts[2 * i] = (int16_t)chart_x(m, i); dt_pts[2 * i + 1] = (int16_t)SY(m->ca[i]); }
    dt_polyline(dt_pts, m->chart_n, 2, T->trace_color);
  }
  #undef SY
  chart_marker(m);
}

static void build_rx_chart(const dt_model_t *m) {
  chart_frame(m);
  float mx = 10;
  for (int i = 0; i < m->chart_n; i++) {
    float a = m->ca[i] < 0 ? -m->ca[i] : m->ca[i], c = m->cb[i] < 0 ? -m->cb[i] : m->cb[i];
    if (a > mx) mx = a;
    if (c > mx) mx = c;
  }
  static const uint16_t scales[] = {25, 50, 100, 200, 500, 1000, 2000, 5000};
  float s = 5000;
  for (unsigned i = 0; i < sizeof scales / sizeof scales[0]; i++) if (mx <= scales[i]) { s = scales[i]; break; }
  int y0 = DT_CHART_PY, h = DT_CHART_PH, mid = y0 + h / 2;
  #define RY(v) rx_chart_y(v, s)
  dt_hline(DT_CHART_PX, mid, DT_CHART_PW, 1, T->border);
  dt_hline(DT_CHART_PX, RY(s / 2), DT_CHART_PW, 1, T->rule);
  dt_hline(DT_CHART_PX, RY(-s / 2), DT_CHART_PW, 1, T->rule);
  char b[12], *p = b;
  *p++ = '+'; p = dt_fmt_uint(p, (uint32_t)s); cat(p, " " OHM);
  dt_text(DT_CHART_PX + DT_CHART_PW - 4, y0 + 3, &dt_font_small, T->muted, DT_RIGHT, dt_strdup(b));
  b[0] = '-'; dt_text(DT_CHART_PX + DT_CHART_PW - 4, y0 + h - 16, &dt_font_small, T->muted, DT_RIGHT, dt_strdup(b));
  dt_text(DT_CHART_PX + DT_CHART_PW - 4, mid - 14, &dt_font_small, T->muted, DT_RIGHT, "0");
  int ly = y0 + h - 16;                               // legend, bottom left
  dt_rect(DT_CHART_PX + 6, ly + 6, 14, 3, T->trace_color);
  dt_text(DT_CHART_PX + 24, ly, &dt_font_small, T->trace_color, DT_LEFT, "R");
  dt_rect(DT_CHART_PX + 42, ly + 6, 14, 3, T->text);
  dt_text(DT_CHART_PX + 60, ly, &dt_font_small, T->text, DT_LEFT, "X");
  if (m->chart_n >= 2) {
    for (int i = 0; i < m->chart_n; i++) { dt_pts[2 * i] = (int16_t)chart_x(m, i); dt_pts[2 * i + 1] = (int16_t)RY(m->cb[i]); }
    dt_polyline(dt_pts, m->chart_n, 2, T->text);
    for (int i = 0; i < m->chart_n; i++) { dt_pts[2 * i] = (int16_t)chart_x(m, i); dt_pts[2 * i + 1] = (int16_t)RY(m->ca[i]); }
    dt_polyline(dt_pts, m->chart_n, 2, T->trace_color);
  }
  #undef RY
  chart_marker(m);
}

int dt_chart_hit(const dt_model_t *m, int x, int y) {
  if (m->chart_n < 2 || y < DT_CHART_Y || y >= DT_CHART_Y + DT_CHART_H) return -1;
  if (m->chart != DT_CHART_SMITH) {
    if (x < DT_CHART_PX || x >= DT_CHART_PX + DT_CHART_PW) return -1;
    return (x - DT_CHART_PX) * (m->chart_n - 1) / (DT_CHART_PW - 1);
  }
  int best = -1; int32_t bd = 30 * 30;                // within 30 px of the trace
  for (int i = 0; i < m->chart_n; i++) {
    int32_t dx = smith_px(m->ca[i]) - x, dy = smith_py(m->cb[i]) - y, d = dx * dx + dy * dy;
    if (d < bd) { bd = d; best = i; }
  }
  return best;
}

#include "dt_chart_s21.inc"

static void build_chart(const dt_model_t *m) {
  char b1[24], b2[24];
  int y = CY0, pw = CH_PANEL_W;
  bool ok = m->chart_n >= 2;
  l_hero(0, y, pw, CY1 - CY0);
  dt_text(LPAD, y + 8, &dt_font_small, T->muted, DT_LEFT, "MARKER");
  if (ok) {
    char *p = dt_fmt_fixed(b1, m->mk_f / 1e6f, m->mk_f < 100000000U ? 4 : 3);
    dt_text(LPAD, y + 24, &dt_font_big, T->strong, DT_LEFT, dt_strdup(b1));
    (void)p;
    dt_text(LPAD, y + 50, &dt_font_small, T->muted, DT_LEFT, "MHz");
    if (m->chart == DT_CHART_S21) {                    // through: gain and phase at the marker
      dt_text(LPAD, y + 76, &dt_font_small, T->muted, DT_LEFT, "GAIN, dB");
      dt_fmt_fixed(b2, m->s21_db, 1);                  // (a plain "-": the title font has no proper minus sign)
      dt_text(LPAD, y + 90, &dt_font_title, T->strong, DT_LEFT, dt_strdup(b2));
      dt_text(LPAD, y + 134, &dt_font_small, T->muted, DT_LEFT, "PHASE");
      p = b1; if (m->s21_ph < 0) p = cat(p, MINUS);
      p = dt_fmt_fixed(p, m->s21_ph < 0 ? -m->s21_ph : m->s21_ph, 1); cat(p, "\x82");
      dt_text(LPAD, y + 150, &dt_font_body, T->text, DT_LEFT, dt_strdup(b1));
      dt_text(LPAD, y + 176, &dt_font_body, m->s21_norm ? T->good : T->warn, DT_LEFT, m->s21_norm ? "normalized" : "raw");
    } else {
    dt_text(LPAD, y + 76, &dt_font_small, T->muted, DT_LEFT, "SWR");
    if (m->swr < 9.995f) dt_fmt_fixed(b2, m->swr, 2); else strcpy(b2, "HI");
    dt_text(LPAD, y + 90, &dt_font_title, m->swr <= 1.5f ? T->good : m->swr <= 2 ? T->text : T->warn, DT_LEFT, dt_strdup(b2));
    dt_text(LPAD, y + 134, &dt_font_small, T->muted, DT_LEFT, "IMPEDANCE");
    p = dt_fmt_fixed(b1, m->r, 1); cat(p, " " OHM);
    dt_text(LPAD, y + 150, &dt_font_body, T->text, DT_LEFT, dt_strdup(b1));
    p = cat(b1, m->x < 0 ? MINUS " j" : "+ j"); p = dt_fmt_fixed(p, m->x < 0 ? -m->x : m->x, 1); cat(p, " " OHM);
    dt_text(LPAD, y + 168, &dt_font_body, T->text, DT_LEFT, dt_strdup(b1));
    if (m->swr > 1.0005f && m->swr < 99) {             // return loss from SWR
      float g = (m->swr - 1) / (m->swr + 1);
      p = cat(b2, "RL "); p = dt_fmt_fixed(p, -20.0f * log10f(g), 1); cat(p, " dB");
      dt_text(LPAD, y + 192, &dt_font_body, T->muted, DT_LEFT, dt_strdup(b2));
    }
    }
  } else
    dt_text(LPAD, y + 30, &dt_font_body, T->para, DT_LEFT, "Sweeping...");
  if (m->note) wrap(LPAD, CY1 - 42, pw - 2 * LPAD, &dt_font_small, T->muted, m->note, 14);   // clear of the corner bracket
  switch (m->chart) {
    case DT_CHART_SMITH: build_smith(m); break;
    case DT_CHART_RX:    build_rx_chart(m); break;
    case DT_CHART_S21:   build_s21_chart(m); break;
    default:             build_swr_chart(m); break;
  }
  l_keys(m);
}

//------------------------------------------------------------------------------
// Cable Check
//------------------------------------------------------------------------------
static char *fmt_len(char *p, float m, bool feet) {
  float v = feet ? m * 3.28084f : m;
  p = dt_fmt_fixed(p, v, v < 10 ? 2 : 1);
  return cat(p, feet ? " ft" : " m");
}

// The list of coax types: a box over both columns, two columns of rows. Same geometry as dt_coax_hit.
#define CXB_X 8
#define CXB_Y (CY0 + 6)
#define CXB_W (DT_W - 16)
#define CXB_HEAD 26
static int coax_rows(const dt_model_t *m, int *rh) {
  int n = m->coax_n < 1 ? 1 : m->coax_n, rows = (n + 1) / 2;
  int h = (CY1 - 6 - CXB_Y - CXB_HEAD) / rows;
  *rh = h > 36 ? 36 : h;
  return rows;
}
static void build_coax_sheet(const dt_model_t *m) {
  int rh, rows = coax_rows(m, &rh), n = m->coax_n;
  int box_h = CXB_HEAD + rh * rows, cw = CXB_W / 2;
  dt_rect(CXB_X, CXB_Y, CXB_W, box_h, T->panel);
  dt_rect(CXB_X, CXB_Y, CXB_W, 3, T->accent);
  dt_frame(CXB_X, CXB_Y, CXB_W, box_h, 1, T->border);
  dt_text(CXB_X + 14, CXB_Y + (CXB_HEAD - dt_font_bodyb.height) / 2 + 1, &dt_font_bodyb, T->accent_text, DT_LEFT, "COAX TYPE");
  dt_text(CXB_X + CXB_W - 14, CXB_Y + (CXB_HEAD - dt_font_small.height) / 2 + 1, &dt_font_small, T->muted, DT_RIGHT, "VF");
  dt_hline(CXB_X + 1, CXB_Y + CXB_HEAD - 1, CXB_W - 2, 1, T->rule);
  dt_vline(CXB_X + cw, CXB_Y + CXB_HEAD + 4, rh * rows - 8, 1, T->rule);
  const dt_font_t *nf = rh >= dt_font_big.height + 2 ? &dt_font_big : &dt_font_body;
  for (int i = 0; i < n; i++) {
    int x = CXB_X + (i / rows) * cw, y = CXB_Y + CXB_HEAD + (i % rows) * rh;
    bool sel = (i == m->coax_sel);
    if (sel) {
      dt_rect(x + 1, y, cw - 2, rh - 1, T->bg);
      dt_rect(x + 1, y, 5, rh - 1, T->accent);
    }
    dt_text(x + 16, y + (rh - nf->height) / 2, nf, sel ? T->accent_text : T->text, DT_LEFT, m->coax_name[i]);
    char b[8];
    dt_fmt_fixed(b, m->coax_vf[i], 2);
    dt_text(x + cw - 14, y + (rh - dt_font_body.height) / 2, &dt_font_body, sel ? T->accent_text : T->muted, DT_RIGHT, dt_strdup(b));
  }
}

int dt_coax_hit(const dt_model_t *m, int x, int y) {
  if (!m->coax_open || m->coax_n < 1) return -2;
  int rh, rows = coax_rows(m, &rh);
  int bot = CXB_Y + CXB_HEAD + rh * rows;
  if (x < CXB_X || x >= CXB_X + CXB_W || y < CXB_Y || y >= bot) return -2;
  if (y < CXB_Y + CXB_HEAD) return -1;
  int i = ((x - CXB_X) * 2 / CXB_W) * rows + (y - CXB_Y - CXB_HEAD) / rh;
  return i < m->coax_n ? i : -1;
}

// The two keypads: a 3 x 4 grid that fills the right column
static void kp_cell(int i, int *x, int *y, int *w) {
  int c = i % 3;
  *x = RX + c * RW / 3; *w = RX + (c + 1) * RW / 3 - *x; *y = DT_KP_Y + (i / 3) * DT_KP_ROW_H;
}
static int kp_at(int x, int y) {
  if (y < DT_KP_Y || y >= DT_KP_Y + 4 * DT_KP_ROW_H || x < RX || x >= DT_W) return -1;
  return (y - DT_KP_Y) / DT_KP_ROW_H * 3 + (x - RX) * 3 / RW;
}
static void kp_backspace(int cx, int cy, dt_color_t c) {
  int16_t p[6] = {(int16_t)(cx - 14), (int16_t)cy, (int16_t)(cx + 2), (int16_t)(cy - 12), (int16_t)(cx + 2), (int16_t)(cy + 12)};
  dt_poly(p, 3, c);
  dt_rect(cx + 2, cy - 5, 14, 10, c);
}

// 1 2 3 / 4 5 6 / 7 8 9 / backspace 0 OK. The "0." in the box cannot be edited.
int dt_vf_key_at(int x, int y) { return kp_at(x, y); }

static void build_vf(const dt_model_t *m) {
  int y = CY0 + 8, h = 110;
  l_hero(4, y, CW - 8, h);
  dt_text(LPAD + 4, y + 8, &dt_font_small, T->muted, DT_LEFT, "VELOCITY FACTOR");
  const dt_font_t *f = &dt_font_title;
  char pfx[] = "0.";
  char dig[2] = {0, 0};
  int dw = dt_text_width(f, "0");
  int x = (CW - (dt_text_width(f, pfx) + dw + dw)) / 2;
  int ty = y + 34;
  dt_text(x, ty, f, T->muted, DT_LEFT, dt_strdup(pfx));
  x += dt_text_width(f, pfx);
  for (int i = 0; i < 2; i++) {                 // empty slots are lines: this font has no underscore
    if (m->vf_n > i) {
      dig[0] = (char)('0' + (i ? m->vf_d1 : m->vf_d0));
      dt_text(x, ty, f, T->strong, DT_LEFT, dt_strdup(dig));
    } else
      dt_rect(x + 2, ty + f->ascent - 4, dw - 4, 3, T->muted);
    x += dw;
  }
  wrap(LPAD + 4, y + h + 10, TXTW - 8, &dt_font_small, m->vf_err ? T->warn : T->muted,
       m->vf_err == 2 ? "0.30 or more: check the coax's spec" : m->vf_err ? "Enter both digits" : "The 0. stays. Type two digits, then OK.", 15);
  static const char *lbl[12] = {"1","2","3","4","5","6","7","8","9","<","0","OK"};
  for (int i = 0; i < 12; i++) {
    int kx, ky, kw;
    kp_cell(i, &kx, &ky, &kw);
    bool sel = (i == m->vf_key);
    if (sel) l_cham(kx + 3, ky + 3, kw - 6, DT_KP_ROW_H - 6, 8, T->accent);
    else l_cham_line(kx + 3, ky + 3, kw - 6, DT_KP_ROW_H - 6, 8, T->border);
    if (lbl[i][0] == '<') kp_backspace(kx + kw / 2, ky + DT_KP_ROW_H / 2, sel ? T->on_accent : T->accent_text);
    else dt_text(kx + kw / 2, ky + (DT_KP_ROW_H - dt_font_title.height) / 2, &dt_font_title,
                 sel ? T->on_accent : T->text, DT_CENTER, lbl[i]);
  }
  l_keys(m);
}

static void build_cable(const dt_model_t *m) {
  if (m->vf_edit) { build_vf(m); return; }
  if (m->coax_open) { build_coax_sheet(m); l_keys(m); return; }
  char b1[32], b2[24];
  int y = CY0, h = DT_CABLE_LEN_H;
  bool ok = (m->cab_flags & 0x01) && !(m->cab_flags & 0x04) && !m->cab_busy;   // valid, not loaded
  bool alias = m->cab_flags & 0x08, shorted = m->cab_flags & 0x02;
  l_hero(0, y, CW, h);
  dt_text(LPAD + 2, y + 7, &dt_font_small, T->muted, DT_LEFT, shorted ? "DISTANCE TO SHORT" : "LENGTH");
  if (m->cab_busy) dt_text(LPAD + 2, y + 36, &dt_font_big, T->accent_text, DT_LEFT, "Measuring...");
  else if (ok && !alias) {
    float v = m->cab_feet ? m->cab_len * 3.28084f : m->cab_len;
    dt_fmt_fixed(b1, v, v < 10 ? 2 : v < 100 ? 1 : 0);   // three figures at most: a fourth would run under OPEN END
    int w = dt_text_width(&dt_font_huge, b1);
    dt_text(LPAD - 2, y + 2, &dt_font_huge, T->strong, DT_LEFT, dt_strdup(b1));
    dt_text(LPAD + w + 4, y + 46, &dt_font_big, T->text, DT_LEFT, m->cab_feet ? "ft" : "m");
    fmt_len(b2, m->cab_len, !m->cab_feet);
    dt_text(CW - 12, y + 70, &dt_font_small, T->muted, DT_RIGHT, dt_strdup(b2));
    dt_text(CW - 12, y + 7, &dt_font_bodyb, shorted ? T->warn : T->good, DT_RIGHT, shorted ? "SHORT" : "OPEN END");
  } else
    dt_text(LPAD + 2, y + 38, &dt_font_big, T->muted, DT_LEFT, m->cab_flags ? (alias ? "Too long" : "Far end loaded") : "-");
  y += h;
  int rh = DT_CHECK_ROW_H;
  char *p = cat(b1, m->cab_coax); p = cat(p, "  VF "); dt_fmt_fixed(p, m->cab_vf, 2);
  l_row(0, CW, y, rh, "COAX (TAP)", dt_strdup(b1), T->accent_text); y += rh;      // y is DT_CABLE_COAX_Y
  l_row(0, CW, y, rh, "FAR END", !ok ? "-" : shorted ? "short: a fault?" : "open", shorted ? T->warn : T->text); y += rh;
  // Loss on the band in use, then the other side (146 MHz for an HF band, 28 MHz
  // for a VHF/UHF one); TABLE lists every band
  bool loss_ok = m->cab_flags && !(m->cab_flags & 0x04);
  bool want_hf = true, want_vhf = true;
  if (m->cab_band) {
    p = cat(b2, "LOSS ON "); cat(p, m->cab_band);
    p = dt_fmt_fixed(b1, m->cab_loss_band, 2); cat(p, " dB");
    l_row(0, CW, y, rh, dt_strdup(b2), loss_ok ? dt_strdup(b1) : "-", T->accent_text); y += rh;
    if (m->cab_band_hf) want_hf = false; else want_vhf = false;
  }
  if (want_hf) {
    if (m->cab_loss_hf >= 0) { p = dt_fmt_fixed(b1, m->cab_loss_hf, 2); cat(p, " dB"); }
    l_row(0, CW, y, rh, "LOSS AT 28 MHz", m->cab_loss_hf >= 0 && loss_ok ? dt_strdup(b1) : "-", T->text); y += rh;
  }
  if (want_vhf) {
    if (m->cab_loss_vhf >= 0) { p = dt_fmt_fixed(b1, m->cab_loss_vhf, 2); cat(p, " dB"); }
    l_row(0, CW, y, rh, "LOSS AT 146 MHz", m->cab_loss_vhf >= 0 && loss_ok ? dt_strdup(b1) : "-", T->text);
  }
  l_divider();
  const char *msg =
      m->cab_nocal ? "Needs a calibration first: Calibrate > HF all bands (and VHF/UHF for short cables and 146 MHz loss)." :
      (m->cab_flags & 0x04) ? "Most of the signal is soaked up at the far end: an antenna or load is still connected. Disconnect it and measure again." :
      alias ? "Longer than this sweep can follow. Try again: very long runs may need to be checked in sections." :
      !m->cab_flags ? "Connect the cable to PORT 1 and leave the far end open (nothing on it). Press COAX, tap a cable or press CUSTOM, then press MEASURE." :
      shorted ? "The far end reads as a short. If it should be open, there is a short (or crushed spot) at this distance." :
      "Length uses the coax type's velocity factor. Loss is one way, through the whole cable. TABLE: loss on every band.";
  wrap(RX + LPAD, CY0 + 12, RW - 2 * LPAD, &dt_font_body, T->para, msg, 18);
  l_keys(m);
}

//------------------------------------------------------------------------------
// Help: paragraphs of m->note, split at '\n', across the whole width
//------------------------------------------------------------------------------
// wrap(), with the first line starting `indent` further right (room for a heading before it)
static int l_wrap_in(int x, int y, int w, int indent, const dt_font_t *f, dt_color_t c, const char *s, int line_h) {
  char line[DT_WRAP_MAX];
  int lines = 0;
  while (*s) {
    int len = 0, fit = 0, room = lines ? w : w - indent;
    while (s[len] && len < DT_WRAP_MAX - 1) {
      if (s[len] == ' ') {
        memcpy(line, s, len); line[len] = 0;
        if (dt_text_width(f, line) > room) break;
        fit = len;
      }
      len++;
    }
    if (!s[len]) {                                   // rest of the string
      memcpy(line, s, len); line[len] = 0;
      if (dt_text_width(f, line) <= room || !fit) fit = len;
    }
    if (!fit) fit = len;
    memcpy(line, s, fit); line[fit] = 0;
    dt_text(lines ? x : x + indent, y + lines * line_h, f, c, DT_LEFT, dt_strdup(line));
    lines++;
    s += fit;
    while (*s == ' ') s++;
  }
  return lines * line_h;
}

static void build_help(const dt_model_t *m) {
  int y = CY0 + 8, indent = 0;
  const char *s = m->note ? m->note : "";
  static char para[200];                            // static: the UI thread stack is small
  dt_help_clipped = 0;
  while (*s && y < CY1 - 18) {
    int n = 0;
    while (s[n] && s[n] != '\n' && n < (int)sizeof para - 1) n++;
    if (s[n] && s[n] != '\n') {                       // longer than the buffer: stop at a space, never inside a word
      dt_help_clipped = 1;
      int k = n;
      while (k > 0 && s[k] != ' ') k--;
      if (k > 0) n = k;
    }
    memcpy(para, s, n); para[n] = 0;
    if (para[0] == '#') {                             // "#TITLE": a heading, run in at the start of the paragraph under it
      const char *t = dt_strdup(para + 1);
      dt_text(LPAD + 4, y, &dt_font_bodyb, T->accent_text, DT_LEFT, t);
      indent = dt_text_width(&dt_font_bodyb, t) + 12;
    } else {
      y += l_wrap_in(LPAD + 4, y, DT_W - 2 * LPAD - 8, indent, &dt_font_body, T->para, para, 17) + 5;
      indent = 0;
    }
    s += n;
    while (*s == ' ') s++;
    if (*s == '\n') s++;
  }
  if (indent) y += 17 + 5;                           // a heading with nothing under it still took its line
  if (*s || y > CY1 + 5) dt_help_clipped = 1;        // text left over, or the last paragraph ran under the keys
  l_keys(m);
}

//------------------------------------------------------------------------------
// Frequency keypad: what is typed on the left, the keys on the right
//------------------------------------------------------------------------------
static const char dt_kp_keys[12] = {'1','2','3','4','5','6','7','8','9','.','0','<'};

char dt_kp_key_at(int x, int y) {
  int i = kp_at(x, y);
  return i < 0 ? 0 : dt_kp_keys[i];
}

static void build_keypad(const dt_model_t *m) {
  int y = CY0 + 8, h = 110;
  l_hero(4, y, CW - 8, h);
  dt_text(LPAD + 4, y + 8, &dt_font_small, T->muted, DT_LEFT, "FREQUENCY");
  const char *t = m->kp_text && *m->kp_text ? m->kp_text : NULL;
  dt_text(CW - 18, y + 36, &dt_font_title, t ? T->strong : T->muted, DT_RIGHT, t ? t : "0");
  if (m->kp_err) wrap(LPAD + 4, y + h + 10, TXTW - 8, &dt_font_body, T->warn, m->kp_err, 18);
  else wrap(LPAD + 4, y + h + 10, TXTW - 8, &dt_font_small, T->muted, "Type it, then press kHz or MHz", 15);
  for (int i = 0; i < 12; i++) {
    int kx, ky, kw;
    kp_cell(i, &kx, &ky, &kw);
    l_cham_line(kx + 3, ky + 3, kw - 6, DT_KP_ROW_H - 6, 8, T->border);
    char s[2] = {dt_kp_keys[i], 0};
    if (s[0] == '<') kp_backspace(kx + kw / 2, ky + DT_KP_ROW_H / 2, T->accent_text);   // backspace: arrow pointing left
    else dt_text(kx + kw / 2, ky + (DT_KP_ROW_H - dt_font_title.height) / 2, &dt_font_title, T->text, DT_CENTER, dt_strdup(s));
  }
}

//------------------------------------------------------------------------------
// Coax Test: the real length (optional), then the far end open, then shorted;
// the results show Z0 big, with VF and delay under it
//------------------------------------------------------------------------------
static void build_coaxt(const dt_model_t *m) {
  char b1[32];
  int y = CY0, h = DT_HERO_H, tx = RX + LPAD, tw = RW - 2 * LPAD;
  l_hero(0, y, CW, h);
  l_divider();
  if (m->cx_step == 0) {
    dt_text(LPAD + 2, y + 7, &dt_font_small, T->muted, DT_LEFT, "REAL LENGTH (OPTIONAL)");
    if (m->cx_len) {                                   // "100.0" and longer: the title font, to stay inside the panel
      bool wide = dt_text_width(&dt_font_huge, m->cx_len) > CW - 70;
      const dt_font_t *f = wide ? &dt_font_title : &dt_font_huge;
      int w = dt_text_width(f, m->cx_len);
      dt_text(wide ? LPAD + 2 : LPAD - 2, wide ? y + 34 : y + 2, f, T->strong, DT_LEFT, m->cx_len);
      dt_text(LPAD + w + 6, y + 46, &dt_font_big, T->text, DT_LEFT, m->cx_unit);
    } else dt_text(LPAD + 2, y + 38, &dt_font_big, T->muted, DT_LEFT, "Not given");
    y += h;
    l_row(0, CW, y, DT_CHECK_ROW_H, "STEP", m->cx_stepv, T->accent_text);
    int ty = CY0 + 10;
    ty += wrap(tx, ty, tw, &dt_font_small, T->para,
               "Coax Test measures a cable with its far end open, then shorted, and works out its impedance (Z0): no length or velocity factor needed.", 16) + 10;
    wrap(tx, ty, tw, &dt_font_small, T->para,
         "Know the cable's real length? Enter it with the jog or - and +, and it works out the velocity factor (VF) too. Leave it at 0 to skip. Then press NEXT.", 16);
    l_keys(m);
    return;
  }
  if (m->cx_step == 1 || m->cx_step == 2) {
    dt_text(LPAD + 2, y + 7, &dt_font_small, T->muted, DT_LEFT, m->cx_step == 1 ? "STEP 1 OF 2" : "STEP 2 OF 2");
    if (m->cx_busy) dt_text(LPAD + 2, y + 38, &dt_font_big, T->accent_text, DT_LEFT, "Measuring...");
    else {
      dt_text(LPAD + 2, y + 28, &dt_font_body, T->text, DT_LEFT, m->cx_step == 1 ? "Far end of the cable:" : "Now put on the far end:");
      dt_text(LPAD + 2, y + 48, &dt_font_title, T->accent_text, DT_LEFT, m->cx_step == 1 ? "OPEN" : "A SHORT");
    }
    int ty = CY0 + 12;
    ty += wrap(tx, ty, tw, &dt_font_body, T->para, m->cx_step == 1
               ? "Connect the cable to PORT 1 (CH0) and leave the far end open, with nothing on it. Then press MEASURE."
               : "Put a short on the far end: a shorting plug, or the centre pin tied to the shield. Then press MEASURE.", 18) + 12;
    if (m->cx_msg && !m->cx_busy) wrap(tx, ty, tw, &dt_font_body, T->warn, m->cx_msg, 18);
    l_keys(m);
    return;
  }
  // Results
  dt_text(LPAD + 2, y + 7, &dt_font_small, T->muted, DT_LEFT, "IMPEDANCE (Z0)");
  if (m->cx_z0 > 0) {
    dt_fmt_fixed(b1, m->cx_z0, m->cx_z0 < 100 ? 1 : 0);
    int w = dt_text_width(&dt_font_huge, b1);
    dt_text(LPAD - 2, y + 2, &dt_font_huge, T->strong, DT_LEFT, dt_strdup(b1));
    dt_text(LPAD + w + 4, y + 46, &dt_font_big, T->text, DT_LEFT, OHM);
  } else {
    dt_text(LPAD + 2, y + 30, &dt_font_big, T->warn, DT_LEFT, "Couldn't tell");
    dt_text(LPAD + 2, y + 62, &dt_font_small, T->para, DT_LEFT, "Try a longer cable, or check both ends.");
  }
  y += h;
  int rh = DT_CHECK_ROW_H;
  bool vf_odd = m->cx_vf > 0 && (m->cx_vf < 0.3f || m->cx_vf > 1.0f);
  if (m->cx_vf > 0) dt_fmt_fixed(b1, m->cx_vf, 2);
  l_row(0, CW, y, rh, "VELOCITY FACTOR", m->cx_vf > 0 ? dt_strdup(b1) : "enter a length", m->cx_vf > 0 ? (vf_odd ? T->warn : T->accent_text) : T->muted); y += rh;
  if (m->cx_len) { char *p = cat(b1, m->cx_len); p = cat(p, " "); cat(p, m->cx_unit); }
  l_row(0, CW, y, rh, "LENGTH (YOURS)", m->cx_len ? dt_strdup(b1) : "-", T->text); y += rh;
  { char *p = dt_fmt_fixed(b1, m->cx_delay * 1e9f, 1); cat(p, " ns"); }
  l_row(0, CW, y, rh, "DELAY (ONE WAY)", dt_strdup(b1), T->text);
  wrap(tx, CY0 + 12, tw, &dt_font_body, vf_odd ? T->warn : T->para,
       vf_odd ? "That velocity factor is unlikely (real coax is about 0.60 to 0.95): check the length you entered."
              : m->cx_vf > 0 ? "Z0 comes from the open and short readings, so it needs no VF. USE VF saves this velocity factor for Cable Check."
                             : "Z0 comes from the open and short readings, so it needs no VF. Most coax is 50 or 75 " OHM "; twin-lead and ladder line are higher.", 18);
  l_keys(m);
}

//------------------------------------------------------------------------------
void dt_screen_build(const dt_model_t *m) {
  T = &dt_themes[m->theme < DT_THEME_COUNT ? m->theme : 0];
  dt_gfx_begin(T->bg);
  switch (m->screen) {
    case DT_SCR_MENU:     l_status(m); build_list(m, DT_MENU_ROW_H); build_owner(m); l_keys(m); break;
    case DT_SCR_LIST:     l_status(m); build_list(m, DT_LIST_ROW_H); l_keys(m); break;
    case DT_SCR_CHECK:    l_status(m); build_check(m); l_keys(m); break;
    case DT_SCR_CAL_STEP: build_cal_step(m); break;
    case DT_SCR_CAL_DONE: build_cal_done(m); break;
    case DT_SCR_ABOUT:    build_about(m); break;
    case DT_SCR_TUNE:     l_status(m); build_tune(m); l_keys(m); break;
    case DT_SCR_KEYPAD:   l_status(m); build_keypad(m); l_keys(m); break;
    case DT_SCR_CHART:    l_status(m); build_chart(m); break;
    case DT_SCR_CABLE:    l_status(m); build_cable(m); break;
    case DT_SCR_HELP:     l_status(m); build_help(m); break;
    case DT_SCR_COAXT:    l_status(m); build_coaxt(m); break;
  }
}
