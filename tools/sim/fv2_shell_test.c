// build: -DDT_HOST_TEST
// PC test of the F V2 Rev.D's USB console (NANOVNA_F_V2/shell.c): what each command answers, in the
// form PC programs for the NanoVNA family read (echo, CR LF lines, the "ch> " prompt), and what it
// refuses. The measuring behind it is a stand-in with known numbers. Written by slagathor34.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

static int fails;
static void expect_(const char *what, int ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }
#define expect(what, cond) expect_(what, (cond) ? 1 : 0)   // conditions here are often pointers (strstr)

// ---- what shell.c asks of its includer ----
static char out[1 << 20]; static unsigned out_n;
static const char *in; static unsigned in_pos;
static int measured, busy_calls, gain_set = -1, dead_at = -1, vbat = 4123;
static void sh_out(const char *s, unsigned n) { if (out_n + n < sizeof out) { memcpy(out + out_n, s, n); out_n += n; out[out_n] = 0; } }
static int  sh_in(void) { return in && in[in_pos] ? (unsigned char)in[in_pos++] : -1; }
// A made-up device: S11 = (f in GHz, -0.5), S21 = (0.0001, f in GHz)
static int sh_measure(uint32_t hz, int mask, float s11[2], float s21[2]) {
  if (measured++ == dead_at) return 0;
  if (mask & 2) { s11[0] = (float)hz / 1e9f; s11[1] = -0.5f; }
  if (mask & 4) { s21[0] = 0.0001f; s21[1] = (float)hz / 1e9f; }
  return 1;
}
static int  sh_ui_points(void) { return 3; }
static uint32_t sh_ui_freq(int i) { return 14000000u + (uint32_t)i * 175000u; }
static void sh_ui_data(int ch, int i, float v[2]) { v[0] = ch ? 0.25f : 0.5f; v[1] = (float)i; }
static int  sh_vbat_mv(void) { return vbat; }
static void sh_gain(int g) { gain_set = g; }
static int raw_ok = 1;
static int sh_raw(uint32_t hz, int db10[3], int lo[3], int hi[3]) {
  db10[0] = -123; db10[1] = -5; db10[2] = -1004 + (int)(hz / 1000000000u);
  for (int i = 0; i < 3; i++) { lo[i] = 100 * i; hi[i] = 4095 - i; }
  return raw_ok;
}
static void sh_busy(void) { busy_calls++; }
static uint8_t flash[64];
static uint8_t sh_peek(uint32_t addr) { return flash[addr & 63]; }
#define SH_VERSION_TEXT "DipStick TEST"
#include "../../NANOVNA_F_V2/shell.c"

// Type a line and run it; returns what came back
static const char *run(const char *line) {
  out_n = 0; out[0] = 0; in = line; in_pos = 0;
  shell_poll();
  if (shell_line_waiting()) shell_run();
  return out;
}
static int ends_with(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); return a >= b && !strcmp(s + a - b, e); }
static int lines(const char *s) { int n = 0; for (; *s; s++) if (*s == '\n') n++; return n; }

int main(void) {
  printf("F V2 USB console\n");
  expect("a line is echoed, answered and followed by the prompt", !strcmp(run("version\r"), "version\r\n0.17.3\r\nch> "));
  { const char *v = strstr(run("version\r"), "\r\n");    // what the console itself answered, after the echo
    expect("the version it answers is a number a PC program can compare", v && atof(v + 2) > 0 && atof(v + 2) < 100); }
  expect("LF alone ends a line too, and CR LF is one end, not two", !strcmp(run("version\n"), "version\r\n0.17.3\r\nch> ") && !strcmp(run("version\r\nversion\r\n"), "version\r\n0.17.3\r\nch> "));
  run("");   // (the second "version" of that pair is still to be read)
  expect("an empty line just gives the prompt", !strcmp(run("\r"), "\r\nch> "));
  expect("info names the board the way NanoVNA-Saver looks for it", strstr(run("info\r"), "NanoVNA-F_V2") && strstr(out, "DipStick TEST") && ends_with(out, "\r\nch> "));
  expect("help lists the commands", strstr(run("help\r"), "scan") && strstr(out, "frequencies") && strstr(out, "data"));
  expect("an unknown command is said back with a question mark", !strcmp(run("bogus 1 2\r"), "bogus 1 2\r\nbogus 1 2?\r\nch> "));
  expect("a command is a whole word", strstr(run("versions\r"), "versions?") && strstr(run("dat\r"), "dat?"));
  expect("backspace takes a character back", !strcmp(run("versiom\bn\r"), "versiom\b \bn\r\n0.17.3\r\nch> "));
  { char longline[200]; memset(longline, 'x', 199); longline[198] = '\r'; longline[199] = 0;
    run(longline);
    expect("an overlong line is cut, not overrun", sh_len == 0 && strlen(sh_line) == SH_LINE - 1 && strstr(out, "?\r\nch> ") && out_n < 200); }
  { static const char ctl[] = {'v', 1, 2, 27, 'e', 'r', 's', 'i', 'o', 'n', (char)200, '\r', 0};
    expect("control characters and bytes above ASCII are ignored", strstr(run(ctl), "0.17.3")); }

  printf("the sweep on the screen\n");
  expect("frequencies: one a line", !strcmp(run("frequencies\r"), "frequencies\r\n14000000\r\n14175000\r\n14350000\r\nch> "));
  expect("data: S11, real and imaginary part, nine decimals", !strcmp(run("data\r"), "data\r\n0.500000000 0.000000000\r\n0.500000000 1.000000000\r\n0.500000000 2.000000000\r\nch> "));
  expect("data 1: S21", strstr(run("data 1\r"), "\r\n0.250000000 2.000000000\r\nch> ") && lines(out) == 4);
  expect("data 2 and data x are refused", strstr(run("data 2\r"), "usage") && strstr(run("data x\r"), "usage") && strstr(run("data 0 0\r"), "usage"));

  printf("scan\n");
  measured = 0;
  expect("scan with mask 7: frequency, S11 and S21 on each line", !strcmp(run("scan 1000000000 2000000000 3 7\r"),
         "scan 1000000000 2000000000 3 7\r\n1000000000 1.000000000 -0.500000000 0.000100000 1.000000000\r\n1500000000 1.500000000 -0.500000000 0.000100000 1.500000000\r\n"
         "2000000000 2.000000000 -0.500000000 0.000100000 2.000000000\r\nch> ") && measured == 3);
  expect("a binary mask as NanoVNA-Saver sends it (0b110): S11 and S21 only", strstr(run("scan 1000000000 2000000000 2 0b110\r"), "\r\n1.000000000 -0.500000000 0.000100000 1.000000000\r\n2.000000000 "));
  expect("mask 1: frequencies only", !strcmp(run("scan 50000 150000 3 1\r"), "scan 50000 150000 3 1\r\n50000\r\n100000\r\n150000\r\nch> "));
  expect("no mask: nothing printed, the scan is kept", !strcmp(run("scan 1000000000 2000000000 3\r"), "scan 1000000000 2000000000 3\r\nch> "));
  expect("frequencies are now that scan's", !strcmp(run("frequencies\r"), "frequencies\r\n1000000000\r\n1500000000\r\n2000000000\r\nch> "));
  expect("and so is data", strstr(run("data 0\r"), "1.500000000 -0.500000000") && strstr(run("data 1\r"), "0.000100000 1.500000000"));
  expect("resume gives data back to the screen's sweep", (run("resume\r"), strstr(run("frequencies\r"), "14175000") != NULL));
  { int b0 = busy_calls; measured = 0; run("scan 100000000 200000000 1024 2\r");
    expect("1024 points: all measured and printed, the bus served between them", measured == 1024 && lines(out) == 1025 && busy_calls - b0 == 1024);
    expect("too many to keep: data is still the screen's", strstr(run("frequencies\r"), "14000000") != NULL); }
  expect("the two ends of the range are measured exactly", strstr(run("scan 50000 3000000000 2 1\r"), "\r\n50000\r\n3000000000\r\n"));
  expect("one frequency twice is allowed", strstr(run("scan 14000000 14000000 2 1\r"), "\r\n14000000\r\n14000000\r\n"));
  measured = 0;
  expect("refused: 1 point, 1025 points, below 50 kHz, above 3 GHz, start after stop, mask 8", strstr(run("scan 1000000 2000000 1\r"), "range") && strstr(run("scan 1000000 2000000 1025\r"), "range") &&
         strstr(run("scan 49999 2000000 11\r"), "range") && strstr(run("scan 1000000 3000000001 11\r"), "range") && strstr(run("scan 2000000 1000000 11\r"), "range") &&
         strstr(run("scan 1000000 2000000 11 8\r"), "range") && measured == 0);
  expect("refused: not numbers, too many numbers, a number too big for 32 bits", strstr(run("scan a b\r"), "usage") && strstr(run("scan 1000000 2000000 11 2 9\r"), "usage") &&
         strstr(run("scan 99999999999 2000000\r"), "usage") && strstr(run("scan 1000000 20000x0\r"), "usage") && strstr(run("scan 1000000\r"), "usage") && measured == 0);
  measured = 0; dead_at = 2;
  expect("a receiver that stops answering ends the scan with a message", strstr(run("scan 1000000 2000000 5 2\r"), "no data from the receiver\r\nch> ") && lines(out) == 4);
  expect("and what was half done is not left for data", strstr(run("frequencies\r"), "14000000") != NULL);
  dead_at = -1;

  printf("sweep\n");
  expect("sweep shows the range scan uses by default", !strcmp(run("sweep\r"), "sweep\r\n1000000 30000000 101\r\nch> "));
  expect("sweep sets it", !strcmp(run("sweep 7000000 7300000 11\r"), "sweep 7000000 7300000 11\r\nch> ") && !strcmp(run("sweep\r"), "sweep\r\n7000000 7300000 11\r\nch> "));
  measured = 0;
  expect("scan with no numbers uses it", (run("scan\r"), measured == 11) && strstr(run("frequencies\r"), "\r\n7000000\r\n7030000\r\n") && strstr(out, "7300000\r\nch> "));
  expect("sweep refuses what scan would", strstr(run("sweep 1 2\r"), "range") && strstr(run("sweep 7000000\r"), "usage") && !strcmp(run("sweep\r"), "sweep\r\n7000000 7300000 11\r\nch> "));

  printf("the rest\n");
  expect("pause and resume", (run("pause\r"), shell_paused == 1) && (run("resume\r"), shell_paused == 0));
  expect("vbat in millivolts", !strcmp(run("vbat\r"), "vbat\r\n4123 mV\r\nch> "));
  expect("gain shows and sets the through gain", !strcmp(run("gain\r"), "gain\r\ngain 0\r\nch> ") && !strcmp(run("gain 3\r"), "gain 3\r\ngain 3\r\nch> ") && gain_set == 3 && strstr(run("gain 4\r"), "usage") && gain_set == 3);
  expect("raw: the three inputs, level and sample range each", !strcmp(run("raw 1000000000\r"), "raw 1000000000\r\nref -12.3 dB 0..4095\r\nport1 -0.5 dB 100..4094\r\nport2 -100.3 dB 200..4093\r\nch> "));
  raw_ok = 0;
  expect("raw refuses a frequency out of range or missing, and says when the receiver is silent", strstr(run("raw 1\r"), "range") && strstr(run("raw\r"), "usage") && strstr(run("raw 1000000\r"), "no data"));
  raw_ok = 1;
  for (int i = 0; i < 64; i++) flash[i] = (uint8_t)(i * 3);
  expect("dump: address, 32 bytes a line in hex, then the sum", !strncmp(run("dump 0x08010000 40\r") + 20, "08010000:000306090C0F", 21) && lines(out) == 4 && strstr(out, "\r\n08010020:606366696C6F7275\r\nsum 2340\r\nch> "));
  expect("dump stays inside the flash", strstr(run("dump 0x08100000 1\r"), "range") && strstr(run("dump 0x07FFFFFF 2\r"), "range") && strstr(run("dump 0x080FFFFF 2\r"), "range") &&
         strstr(run("dump 0x08000000 0\r"), "range") && strstr(run("dump 0x080FFFFF 1\r"), "080FFFFF:") && strstr(run("dump\r"), "usage"));

  printf("lines that arrive in pieces, and while another is waiting\n");
  out_n = 0; in = "vers"; in_pos = 0; shell_poll();
  expect("half a line is not a command yet", !shell_line_waiting() && !strcmp(out, "vers"));
  in = "ion\rhelp\r"; in_pos = 0; shell_poll();
  expect("the rest of it makes one; what follows waits its turn", shell_line_waiting() && in_pos == 4);
  shell_poll();
  expect("polling again does not run or lose anything", shell_line_waiting() && in_pos == 4);
  shell_run();
  expect("it runs from shell_run only", strstr(out, "0.17.3\r\nch> ") && !shell_line_waiting());
  shell_poll(); shell_run();
  expect("then the next one", strstr(out, "Commands:") != NULL);
  { float v[] = {0.0f, -0.0f, 1e-9f, 0.9999999999f, 12345.0f, -12345.0f, (float)NAN, 3.999999999f};
    char b[32]; int ok = 1;
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) { sh_float(b, v[i]); if (strlen(b) > 16 || strstr(b, "nan") || strchr(b, 'e') || strchr(b, ':')) ok = 0; }
    sh_float(b, 12345.0f);
    expect("numbers always print as plain decimals a PC can read: no exponent, no nan, out-of-range held at 9999", ok && !strcmp(b, "9999.000000000")); }
  printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
  return fails != 0;
}
