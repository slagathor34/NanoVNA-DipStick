/*
 * DipStick for NanoVNA-F V2 (Rev.D): the console on the USB serial port, in the form PC programs
 * for the NanoVNA family expect (a "ch> " prompt, typed characters echoed, lines ending CR LF).
 * Written by slagathor34. GPL v3 or later, like DipStick.
 *
 * #included by dipstick.c after the measuring code, and by the PC test (tools/sim/fv2_shell_test.c),
 * each of which supplies what is declared under "from the includer" below.
 *
 * A command is only ever run from the top of the main loop (shell_run), never from inside a sweep
 * or a screen's own wait: shell_poll collects the line, and while one is waiting
 * shell_line_waiting() makes the screens give way, as a key press does.
 *
 *   help                          the commands
 *   info, version                 what this is ("NanoVNA-F_V2"; a version number programs can compare)
 *   scan <start> <stop> [points [mask]]
 *                                 measure that range now, 2 to 1024 points. mask: 1 frequency,
 *                                 2 reflection (S11), 4 through (S21), as columns of each line.
 *                                 Up to 201 points are also kept for frequencies and data.
 *   sweep [<start> <stop> [points]]   show, or set, the range scan uses when given no numbers
 *   frequencies                   the frequencies of the last scan, or of the sweep on the screen
 *   data [0|1]                    its S11 (0) or S21 (1), real and imaginary part a line
 *   pause, resume                 stop and restart the screen's own sweeping
 *   vbat                          battery, mV
 *   gain [0-3]                    receiver gain used for the through reading (experimental)
 *   raw <frequency>               what the receiver sees on its three inputs there: level in dB
 *                                 below full scale, and the smallest and largest sample (0..4095)
 *   dump <address> <bytes>        flash contents in hex, 32 bytes a line, then a checksum
 */

/* ---- from the includer ---- */
static void sh_out(const char *s, unsigned n);                  /* to the PC */
static int  sh_in(void);                                        /* next byte from the PC, or -1 */
static int  sh_measure(uint32_t hz, int mask, float s11[2], float s21[2]);   /* one point; 0: the receiver gave nothing */
static int  sh_ui_points(void);                                 /* the sweep on the screen: points, */
static uint32_t sh_ui_freq(int i);                              /* the frequency of point i, */
static void sh_ui_data(int ch, int i, float v[2]);              /* and its S11 (ch 0) or S21 (ch 1) */
static int  sh_vbat_mv(void);
static void sh_gain(int g);                                     /* receiver gain for the through reading, 0..3 */
/* raw levels at hz: tenths of a dB below full scale, smallest and largest sample, for reference, test port, PORT 2. 0: no data */
static int  sh_raw(uint32_t hz, int db10[3], int lo[3], int hi[3]);
static void sh_busy(void);                                      /* called between points: serve USB, feed the watchdog */
static uint8_t sh_peek(uint32_t addr);                          /* a byte of flash */
#ifndef SH_VERSION_TEXT
#define SH_VERSION_TEXT "DipStick"
#endif
#define SH_VERSION_NUM "0.17.3"          /* what "version" answers: a number PC programs can compare */

#define SH_LINE   64
#define SH_KEEP   201                    /* scan points kept for frequencies and data */
#define SH_POINTS_MAX 1024
#define SH_F_MIN  50000u
#define SH_F_MAX  3000000000u
#define SH_FLASH0 0x08000000u            /* dump: only inside the 1 MB of flash */
#define SH_FLASH1 0x08100000u

static char    sh_line[SH_LINE];
static uint8_t sh_len, sh_ready;         /* sh_ready: a whole line is waiting for shell_run */
static uint8_t sh_skip_lf;               /* the last line ended CR: a LF straight after belongs to it */
static uint8_t shell_paused;             /* the screen's own sweeping is stopped */
static uint8_t sh_gain_now;
static uint32_t sh_f0 = 1000000u, sh_f1 = 30000000u;
static uint16_t sh_n = 101;
static float   sh_kept[2][SH_KEEP][2];   /* the last scan of up to SH_KEEP points */
static uint16_t sh_kept_n;               /* 0: none, frequencies and data are the screen's sweep */
static uint32_t sh_kept_f0, sh_kept_f1;

static void sh_puts(const char *s) { sh_out(s, (unsigned)strlen(s)); }
static void sh_nl(void) { sh_out("\r\n", 2); }
static char *sh_u32(char *p, uint32_t v) {
  char t[11]; int n = 0;
  do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
  while (n) *p++ = t[--n];
  *p = 0;
  return p;
}
/* A reading as PC programs read it: nine decimals, so that -80 dB still has five figures */
static char *sh_float(char *p, float v) {
  if (v != v) v = 0;                                   /* never "nan" on the line */
  if (v < 0) { *p++ = '-'; v = -v; }
  if (v > 9999.0f) v = 9999.0f;
  uint32_t whole = (uint32_t)v;
  uint32_t frac = (uint32_t)((v - (float)whole) * 1e9f + 0.5f);   /* single precision throughout: no double arithmetic in the firmware */
  if (frac >= 1000000000u) { frac -= 1000000000u; whole++; }
  p = sh_u32(p, whole);
  *p++ = '.';
  for (uint32_t d = 100000000u; d; d /= 10) *p++ = (char)('0' + frac / d % 10);
  *p = 0;
  return p;
}
static const char sh_hex[] = "0123456789ABCDEF";
static char *sh_cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }

/* The next number on the line: decimal, 0x hex or 0b binary. 0 when there is none (*ok says which). */
static uint32_t sh_num(const char **pp, int *ok) {
  const char *p = *pp;
  uint32_t v = 0, base = 10;
  int digits = 0;
  while (*p == ' ') p++;
  if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) { base = 16; p += 2; }
  else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) { base = 2; p += 2; }
  for (;; p++, digits++) {
    uint32_t d = *p >= '0' && *p <= '9' ? (uint32_t)(*p - '0') : *p >= 'a' && *p <= 'f' ? (uint32_t)(*p - 'a' + 10) :
                 *p >= 'A' && *p <= 'F' ? (uint32_t)(*p - 'A' + 10) : 99;
    if (d >= base) break;
    if (v > (0xFFFFFFFFu - d) / base) { digits = -1000; break; }   /* too big for 32 bits: not a number we take */
    v = v * base + d;
  }
  *ok = digits > 0 && (*p == ' ' || *p == 0);
  *pp = p;
  return v;
}
static int sh_end(const char *p) { while (*p == ' ') p++; return *p == 0; }

static uint32_t sh_point(uint32_t f0, uint32_t f1, unsigned n, unsigned i) {
  return n > 1 ? f0 + (uint32_t)((uint64_t)(f1 - f0) * i / (n - 1)) : f0;
}
static int sh_range_ok(uint32_t f0, uint32_t f1, uint32_t n) {
  return f0 >= SH_F_MIN && f1 <= SH_F_MAX && f0 <= f1 && n >= 2 && n <= SH_POINTS_MAX;
}

static void sh_cmd_scan(const char *a) {
  uint32_t f0 = sh_f0, f1 = sh_f1, n = sh_n, mask = 0;
  int ok = 1;
  if (!sh_end(a)) {
    f0 = sh_num(&a, &ok);
    if (ok) f1 = sh_num(&a, &ok);
    if (ok && !sh_end(a)) n = sh_num(&a, &ok);
    if (ok && !sh_end(a)) mask = sh_num(&a, &ok);
    if (!ok || !sh_end(a)) { sh_puts("usage: scan <start> <stop> [points [mask]]\r\n"); return; }
  }
  if (!sh_range_ok(f0, f1, n) || mask > 7) { sh_puts("range: 50000 to 3000000000 Hz, 2 to 1024 points, mask 0 to 7\r\n"); return; }
  int keep = n <= SH_KEEP;
  sh_kept_n = 0;                                       /* nothing half-done is left for data */
  for (unsigned i = 0; i < n; i++) {
    uint32_t f = sh_point(f0, f1, n, i);
    float s11[2] = {0, 0}, s21[2] = {0, 0};
    if (!sh_measure(f, (int)(mask | (keep ? 6 : 0)), s11, s21)) { sh_puts("no data from the receiver\r\n"); return; }
    if (keep) { sh_kept[0][i][0] = s11[0]; sh_kept[0][i][1] = s11[1]; sh_kept[1][i][0] = s21[0]; sh_kept[1][i][1] = s21[1]; }
    if (mask) {
      char b[80], *p = b;
      if (mask & 1) { p = sh_u32(p, f); *p++ = ' '; }
      if (mask & 2) { p = sh_float(p, s11[0]); *p++ = ' '; p = sh_float(p, s11[1]); *p++ = ' '; }
      if (mask & 4) { p = sh_float(p, s21[0]); *p++ = ' '; p = sh_float(p, s21[1]); *p++ = ' '; }
      p[-1] = '\r'; *p++ = '\n';
      sh_out(b, (unsigned)(p - b));
    }
    sh_busy();
  }
  if (keep) { sh_kept_n = (uint16_t)n; sh_kept_f0 = f0; sh_kept_f1 = f1; }
}

static void sh_cmd_sweep(const char *a) {
  char b[48], *p;
  if (sh_end(a)) {
    p = sh_u32(b, sh_f0); *p++ = ' '; p = sh_u32(p, sh_f1); *p++ = ' '; p = sh_u32(p, sh_n);
    sh_puts(b); sh_nl();
    return;
  }
  int ok;
  uint32_t n = sh_n, f0 = sh_num(&a, &ok), f1 = ok ? sh_num(&a, &ok) : 0;
  if (ok && !sh_end(a)) n = sh_num(&a, &ok);
  if (!ok || !sh_end(a)) { sh_puts("usage: sweep [<start> <stop> [points]]\r\n"); return; }
  if (!sh_range_ok(f0, f1, n)) { sh_puts("range: 50000 to 3000000000 Hz, 2 to 1024 points\r\n"); return; }
  sh_f0 = f0; sh_f1 = f1; sh_n = (uint16_t)n;
}

static void sh_cmd_frequencies(void) {
  char b[16];
  unsigned n = sh_kept_n ? sh_kept_n : (unsigned)sh_ui_points();
  for (unsigned i = 0; i < n; i++) {
    char *p = sh_u32(b, sh_kept_n ? sh_point(sh_kept_f0, sh_kept_f1, n, i) : sh_ui_freq((int)i));
    *p++ = '\r'; *p++ = '\n';
    sh_out(b, (unsigned)(p - b));
  }
}

static void sh_cmd_data(const char *a) {
  int ok = 1;
  uint32_t ch = sh_end(a) ? 0 : sh_num(&a, &ok);
  if (!ok || !sh_end(a) || ch > 1) { sh_puts("usage: data [0|1]\r\n"); return; }
  unsigned n = sh_kept_n ? sh_kept_n : (unsigned)sh_ui_points();
  for (unsigned i = 0; i < n; i++) {
    float v[2];
    char b[40], *p;
    if (sh_kept_n) { v[0] = sh_kept[ch][i][0]; v[1] = sh_kept[ch][i][1]; }
    else sh_ui_data((int)ch, (int)i, v);
    p = sh_float(b, v[0]); *p++ = ' '; p = sh_float(p, v[1]); *p++ = '\r'; *p++ = '\n';
    sh_out(b, (unsigned)(p - b));
  }
}

static void sh_cmd_dump(const char *a) {
  int ok;
  uint32_t addr = sh_num(&a, &ok), len = ok ? sh_num(&a, &ok) : 0;
  if (!ok || !sh_end(a)) { sh_puts("usage: dump <address> <bytes>\r\n"); return; }
  if (addr < SH_FLASH0 || addr >= SH_FLASH1 || len == 0 || len > SH_FLASH1 - addr) { sh_puts("range: 0x08000000 to 0x080FFFFF\r\n"); return; }
  uint32_t sum = 0;
  for (uint32_t done = 0; done < len;) {
    char b[80], *p = b;
    for (int k = 28; k >= 0; k -= 4) *p++ = sh_hex[(addr + done) >> k & 15];
    *p++ = ':';
    for (int i = 0; i < 32 && done < len; i++, done++) {
      uint8_t v = sh_peek(addr + done);
      sum += v;
      *p++ = sh_hex[v >> 4]; *p++ = sh_hex[v & 15];
    }
    *p++ = '\r'; *p++ = '\n';
    sh_out(b, (unsigned)(p - b));
    if ((done & 0x3FF) == 0) sh_busy();
  }
  { char b[32], *p = b;
    memcpy(p, "sum ", 4); p += 4;
    p = sh_u32(p, sum);
    sh_puts(b); sh_nl(); }
}

static void sh_cmd_raw(const char *a) {
  static const char *const name[3] = {"ref", "port1", "port2"};
  int ok, db10[3], lo[3], hi[3];
  uint32_t f = sh_num(&a, &ok);
  if (!ok || !sh_end(a)) { sh_puts("usage: raw <frequency>\r\n"); return; }
  if (f < SH_F_MIN || f > SH_F_MAX) { sh_puts("range: 50000 to 3000000000 Hz\r\n"); return; }
  if (!sh_raw(f, db10, lo, hi)) { sh_puts("no data from the receiver\r\n"); return; }
  for (int i = 0; i < 3; i++) {
    char b[48], *p = b;
    int v = db10[i] < 0 ? -db10[i] : db10[i];
    p = sh_cat(p, name[i]); *p++ = ' ';
    if (db10[i] < 0) *p++ = '-';
    p = sh_u32(p, (uint32_t)v / 10); *p++ = '.'; *p++ = (char)('0' + v % 10);
    p = sh_cat(p, " dB "); p = sh_u32(p, (uint32_t)lo[i]); *p++ = '.'; *p++ = '.'; p = sh_u32(p, (uint32_t)hi[i]);
    *p++ = '\r'; *p++ = '\n';
    sh_out(b, (unsigned)(p - b));
  }
}

static int sh_is(const char *line, const char *cmd, const char **args) {
  unsigned n = (unsigned)strlen(cmd);
  if (strncmp(line, cmd, n) || (line[n] != ' ' && line[n] != 0)) return 0;
  *args = line + n;
  return 1;
}

static void sh_prompt(void) { sh_puts("ch> "); }

/* Run the line that is waiting, if there is one. Only from the top of the main loop. */
static void shell_run(void) {
  const char *a, *l = sh_line;
  if (!sh_ready) return;
  while (*l == ' ') l++;
  if (!*l) {}
  else if (sh_is(l, "help", &a)) sh_puts("Commands: help info version scan sweep frequencies data pause resume vbat gain raw dump\r\n");
  else if (sh_is(l, "version", &a)) sh_puts(SH_VERSION_NUM "\r\n");
  else if (sh_is(l, "info", &a))
    sh_puts("Board: NanoVNA-F_V2\r\nFirmware: " SH_VERSION_TEXT "\r\nRange: 50 kHz - 3 GHz\r\nPort 2 (S21): experimental\r\n");
  else if (sh_is(l, "scan", &a)) sh_cmd_scan(a);
  else if (sh_is(l, "sweep", &a)) sh_cmd_sweep(a);
  else if (sh_is(l, "frequencies", &a)) sh_cmd_frequencies();
  else if (sh_is(l, "data", &a)) sh_cmd_data(a);
  else if (sh_is(l, "pause", &a)) shell_paused = 1;
  else if (sh_is(l, "resume", &a)) { shell_paused = 0; sh_kept_n = 0; }
  else if (sh_is(l, "vbat", &a)) { char b[16], *p = sh_u32(b, (uint32_t)sh_vbat_mv()); memcpy(p, " mV", 4); sh_puts(b); sh_nl(); }
  else if (sh_is(l, "gain", &a)) {
    int ok = 1;
    uint32_t g = sh_end(a) ? sh_gain_now : sh_num(&a, &ok);
    if (!ok || !sh_end(a) || g > 3) sh_puts("usage: gain [0-3]\r\n");
    else { char b[12] = "gain "; sh_gain_now = (uint8_t)g; sh_gain((int)g); sh_u32(b + 5, g); sh_puts(b); sh_nl(); }
  }
  else if (sh_is(l, "raw", &a)) sh_cmd_raw(a);
  else if (sh_is(l, "dump", &a)) sh_cmd_dump(a);
  else { sh_puts(l); sh_puts("?\r\n"); }
  sh_len = 0; sh_ready = 0;
  sh_prompt();
}

/* Take in what the PC has sent, echoing it, up to the end of a line. Safe to call from anywhere. */
static void shell_poll(void) {
  int c;
  while (!sh_ready && (c = sh_in()) >= 0) {
    if (c == '\n' && sh_skip_lf) { sh_skip_lf = 0; continue; }
    sh_skip_lf = 0;
    if (c == '\r' || c == '\n') {
      sh_skip_lf = c == '\r';
      sh_line[sh_len] = 0;
      sh_nl();
      sh_ready = 1;
    } else if (c == 8 || c == 127) {
      if (sh_len) { sh_len--; sh_out("\b \b", 3); }
    } else if (c >= 0x20 && c < 0x7F && sh_len < SH_LINE - 1) {
      char e = (char)c;
      sh_line[sh_len++] = e;
      sh_out(&e, 1);
    }
  }
}
static int shell_line_waiting(void) { return sh_ready; }
