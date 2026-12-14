// build: -DDT_HOST_TEST -DDT_LAND
// PC test of the F V2 Rev.D signal path code (NANOVNA_F_V2/rf.c) against a simulated board: the
// processor's pin and converter registers, an Si5351 on its two-wire bus, two HMC830-type
// synthesizers on their serial lines, and a receiver whose output depends on what the switches
// select. Written by slagathor34.
//   - Start: both chips are found and set up; the synthesizers see "enable" rise clearly before
//     "clock" (that order decides which serial mode they take), and are not assumed to be on or off.
//   - Frequencies: from what was really written to the chips, the test signal is the frequency
//     asked for and the second signal is 150 kHz above it, across both sources and at every place
//     the code changes divider or source.
//   - Readings: reflection and through readings are the selected input over the reference, the
//     through reading is taken with the switches where its comment says and puts them back, and a
//     converter that delivers nothing is reported instead of hanging.
// It says nothing about the chips' analogue behaviour: only that the numbers sent are the right ones.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

static int fails;
static void expect(const char *what, int ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

// ---- the processor's registers ----
// A register is read and written through a pointer, so a write is only seen at the next register
// access: settle() then acts on it (pin changes go to the chips on those pins).
static struct { uint32_t addr; volatile uint32_t val; } regs[128];
static int n_regs;
static volatile uint32_t *raw(uint32_t a) {
  for (int i = 0; i < n_regs; i++) if (regs[i].addr == a) return &regs[i].val;
  if (n_regs == 128) { printf("  FAIL more registers used than the test holds\n"); exit(1); }
  regs[n_regs].addr = a; regs[n_regs].val = 0;
  return &regs[n_regs++].val;
}
static void settle(void);
static void adc_advance(void);
static int si_present = 1;
#define P_A 0x40010800u
#define P_B 0x40010C00u
#define P_C 0x40011000u
#define P_E 0x40011800u
#define A_CNDTR 0x4002000Cu
#define A_ADC_CR2 0x40012408u
static int pin(uint32_t port, int n) { return (int)((*raw(port + 0x0C) >> n) & 1); }
static volatile uint32_t *reg_at(uint32_t a) {
  settle();
  if (a == P_B + 0x08) *raw(a) = *raw(P_B + 0x0C) & ~(si_present ? 1u << 9 : 0u);   // the Si5351 answers by pulling the data line low
  if (a == A_CNDTR) adc_advance();
  return raw(a);
}
#define REG(a) (*reg_at(a))
#include "../../NANOVNA_F_V2/hw.h"

// ---- what rf.c asks of hw.c ----
static int n_ev;                                    // a running count of things that happened, to tell their order
static int ev_udelay[8], n_udelay, clock_ms, bus_traffic;
void delay_ms(uint32_t ms) { settle(); clock_ms += (int)ms; }
void udelay(uint32_t us) { (void)us; settle(); if (n_udelay < 8) ev_udelay[n_udelay++] = n_ev++; }
void wdt_feed(void) {}
void pin_mode(uint32_t port, int p, uint32_t mode) {
  volatile uint32_t *cr = raw(port + (p < 8 ? 0x00 : 0x04));
  int sh = (p & 7) * 4;
  *cr = (*cr & ~(0xFu << sh)) | (mode << sh);
}

// ---- the Si5351 ----
static uint8_t si_reg[256];
static int si_writes, i2c_on, i2c_bits, i2c_n;
static uint8_t i2c_byte, i2c_buf[16];
static void i2c_pins(uint32_t was, uint32_t now) {
  int scl0 = (was >> 8) & 1, scl1 = (now >> 8) & 1, sda0 = (was >> 9) & 1, sda1 = (now >> 9) & 1;
  if (scl0 && scl1 && sda0 != sda1) {
    if (!sda1) { i2c_on = 1; i2c_bits = 0; i2c_n = 0; }                    // start
    else if (i2c_on) {                                                        // stop: a write to the chip's address
      if (i2c_n >= 2 && i2c_buf[0] == 0xC0 && si_present) { for (int i = 2; i < i2c_n; i++) si_reg[(uint8_t)(i2c_buf[1] + i - 2)] = i2c_buf[i]; si_writes++; bus_traffic++; }
      i2c_on = 0;
    }
    return;
  }
  if (!scl0 && scl1 && i2c_on) {
    if (i2c_bits < 8) { i2c_byte = (uint8_t)(i2c_byte << 1 | sda1); i2c_bits++; }
    else { if (i2c_n < 16) i2c_buf[i2c_n++] = i2c_byte; i2c_bits = 0; }     // the ninth clock: the answer
  }
}
static long double si_ratio(int base) {                                       // a + b/c as the chip reads its eight bytes
  const uint8_t *r = si_reg + base;
  uint32_t p3 = (uint32_t)r[0] << 8 | r[1] | (uint32_t)(r[5] >> 4) << 16;
  uint32_t p1 = (uint32_t)(r[2] & 3) << 16 | (uint32_t)r[3] << 8 | r[4];
  uint32_t p2 = (uint32_t)(r[5] & 0xF) << 16 | (uint32_t)r[6] << 8 | r[7];
  return ((long double)p1 * p3 + p2 + 512.0L * p3) / (128.0L * p3);
}
static long double si_out(int ch) {                                           // output frequency of a channel, Hz
  int pllb = (si_reg[16 + ch] >> 5) & 1;
  long double pll = 24000000.0L * si_ratio(pllb ? 34 : 26);
  return pll / si_ratio(42 + 8 * ch) / (long double)(1u << ((si_reg[44 + 8 * ch] >> 4) & 7));
}

// ---- the two synthesizers ----
typedef struct { int sen, sck; uint32_t sh; int bits; uint32_t reg[32]; int ev_sen_up, ev_sck_up, n_words; uint8_t order[64]; uint32_t vals[64]; } hmc_t;
static hmc_t hmc[2] = { {2, 4, 0, 0, {0}, -1, -1, 0, {0}, {0}}, {6, 5, 0, 0, {0}, -1, -1, 0, {0}, {0}} };
static void hmc_pins(uint32_t was, uint32_t now) {
  for (int n = 0; n < 2; n++) {
    hmc_t *h = &hmc[n];
    int sen0 = (was >> h->sen) & 1, sen1 = (now >> h->sen) & 1, sck0 = (was >> h->sck) & 1, sck1 = (now >> h->sck) & 1;
    if (!sen0 && sen1) { if (h->ev_sen_up < 0) h->ev_sen_up = n_ev++; h->bits = 0; h->sh = 0; }
    if (!sck0 && sck1) {
      if (h->ev_sck_up < 0) h->ev_sck_up = n_ev++;
      if (sen1) { h->sh = h->sh << 1 | ((now >> 3) & 1); h->bits++; }
    }
    if (sen0 && !sen1 && h->bits == 32) {           // a whole word: a 0 for "write", 6 address bits, 24 of data, one more clock
      int r = (int)((h->sh >> 25) & 0x3F); uint32_t v = (h->sh >> 1) & 0xFFFFFFu;
      if (r < 32) h->reg[r] = v;
      if (h->n_words < 64) { h->order[h->n_words] = (uint8_t)r; h->vals[h->n_words] = v; h->n_words++; }
      bus_traffic++;
    }
  }
}
static uint32_t hmc_div[2];
static void hmc_note_div(void) {                    // the divider word is the last write to register 5 that selects VCO register 2
  for (int n = 0; n < 2; n++)
    for (int i = 0; i < hmc[n].n_words; i++) if (hmc[n].order[i] == 5 && ((hmc[n].vals[i] >> 3) & 0xF) == 2) hmc_div[n] = (hmc[n].vals[i] >> 7) & 0x3F;
}
static long double hmc_out(int n) { return 24000000.0L * ((long double)hmc[n].reg[3] + (long double)hmc[n].reg[4] / 16777216.0L) / (long double)hmc_div[n]; }
static long double hmc_vco(int n) { return hmc_out(n) * hmc_div[n]; }

// ---- the receiver and its converter ----
// 150 kHz at the converter, ten samples a cycle. What it carries depends on the switches at the moment
// each sample is taken: [0] reference, [1] test port, [2] internal standard, [3] PORT 2.
static float amp[4] = {400, 100, 50, 800}, deg[4] = {20, 65, -40, -10};
static int adc_live = 1, picks[4];
static uint32_t adc_w;
static uint16_t *adc_mem;
static uint32_t adc_len;
static int selected(void) {
  if (!pin(P_A, 5) && pin(P_B, 0)) return 3;
  return pin(P_C, 3) ? 2 : pin(P_C, 4) ? 0 : 1;
}
static void adc_advance(void) {
  if (!adc_mem || !adc_live) return;
  int s = selected();
  float g = s == 3 ? (float)(1 + pin(P_C, 1) + 2 * pin(P_C, 2)) : 1.0f;      // the gain pins, as far as this test goes: PORT 2 only
  for (int i = 0; i < 61; i++) {
    adc_mem[adc_w] = (uint16_t)lroundf(2048.0f + g * amp[s] * cosf(6.2831853f * (float)(adc_w % 10) / 10.0f + deg[s] * 0.017453293f));
    adc_w = (adc_w + 1) % adc_len;
    picks[s]++;
  }
  *raw(A_CNDTR) = adc_w ? adc_len - adc_w : adc_len;
}

static void settle(void) {
  static const uint32_t ports[] = {P_A, P_B, P_C, 0x40011400u, P_E};
  for (unsigned i = 0; i < 5; i++) {
    uint32_t b = *raw(ports[i] + 0x10);
    if (!b) continue;
    uint32_t was = *raw(ports[i] + 0x0C), now = (was | (b & 0xFFFF)) & ~(b >> 16);
    *raw(ports[i] + 0x10) = 0; *raw(ports[i] + 0x0C) = now;
    if (ports[i] == P_B) i2c_pins(was, now);
    if (ports[i] == P_E) hmc_pins(was, now);
  }
  *raw(A_ADC_CR2) &= ~0xCu;                         // the converter's self-calibration is done at once
}

#include "../../NANOVNA_F_V2/rf.c"

static void words_clear(void) { settle(); hmc[0].n_words = hmc[1].n_words = 0; bus_traffic = 0; }
static void tune(uint32_t f) { words_clear(); rf_set_freq(f); settle(); hmc_note_div(); }
static int near(float a, float b, float tol) { return fabsf(a - b) <= tol; }
// The smallest and the largest of the ten samples a cycle of input s is made of
static void span(int s, float g, int *lo, int *hi) {
  *lo = 4095; *hi = 0;
  for (int i = 0; i < 10; i++) { int v = (int)lroundf(2048.0f + g * amp[s] * cosf(6.2831853f * (float)i / 10.0f + deg[s] * 0.017453293f)); if (v < *lo) *lo = v; if (v > *hi) *hi = v; }
}

int main(void) {
  adc_mem = adc_buf; adc_len = NBUF;

  printf("F V2 Rev.D signal path: start\n");
  int flags = rf_init(); settle();
  expect("both the Si5351 and the converter are found", flags == (RF_SI5351_FOUND | RF_ADC_RUNNING));
  expect("the Si5351 was written to, and its outputs are switched on", si_writes > 5 && si_reg[3] == 0x00 && si_reg[183] == 0xC0);
  { int ok = 1;
    for (int n = 0; n < 2; n++) if (hmc[n].ev_sen_up < 0 || hmc[n].ev_sck_up < 0 || hmc[n].ev_sen_up > hmc[n].ev_sck_up) ok = 0;
    int last_sen = hmc[0].ev_sen_up > hmc[1].ev_sen_up ? hmc[0].ev_sen_up : hmc[1].ev_sen_up;
    int first_sck = hmc[0].ev_sck_up < hmc[1].ev_sck_up ? hmc[0].ev_sck_up : hmc[1].ev_sck_up;
    int between = 0;
    for (int i = 0; i < n_udelay; i++) if (ev_udelay[i] > last_sen && ev_udelay[i] < first_sck) between = 1;
    expect("each synthesizer sees its enable line rise before its clock line", ok);
    expect("with a pause between the two, for both chips (they used to rise together)", ok && between); }
  { static const uint8_t want[12] = {1, 2, 5, 5, 5, 6, 7, 8, 9, 10, 11, 15};
    int ok = 1;
    for (int n = 0; n < 2; n++) { if (hmc[n].n_words != 12) ok = 0; for (int i = 0; i < 12 && ok; i++) if (hmc[n].order[i] != want[i]) ok = 0; }
    expect("both synthesizers received their twelve set-up words, whole and in order", ok && hmc[0].reg[2] == 1 && hmc[1].reg[9] == 0x00376E); }
  expect("the measuring supply line (PA8) is on, the receiver on the bridge side is not yet chosen", pin(P_A, 8) == 1);

  printf("the first tuning after a start does not assume what the synthesizers were left doing\n");
  tune(146000000u);                                  // straight to the high band, as a unit left on 2m does
  expect("high band first: both synthesizers are told to switch their VCO on, before their frequency is written", hmc[0].order[0] == 5 && hmc[0].vals[0] == 0xF88 && hmc[1].order[0] == 5 && hmc[1].vals[0] == 0xF88 && hmc[0].n_words > 4);
  expect("the synthesizers are the source: PA7 low, PB1 high, receiver gain lowest; the Si5351's outputs are off", pin(P_A, 7) == 0 && pin(P_B, 1) == 1 && pin(P_C, 1) == 0 && pin(P_C, 2) == 0 && si_reg[3] == 0xFF);
  tune(146000000u);
  expect("asking for the frequency already set sends nothing", bus_traffic == 0);
  tune(146100000u);
  expect("another high-band frequency: no on or off word again, only the tuning", hmc[0].n_words > 4 && hmc[0].vals[0] != 0xF88 && hmc[0].vals[0] != 0x008);
  tune(14000000u);
  expect("to the low band: both are told to switch their VCO off, and that is all they are sent", hmc[0].n_words == 1 && hmc[1].n_words == 1 && hmc[0].order[0] == 5 && hmc[0].vals[0] == 0x008 && hmc[1].vals[0] == 0x008);
  expect("the Si5351 is the source: PA7 high, PB1 low, its outputs on", pin(P_A, 7) == 1 && pin(P_B, 1) == 0 && si_reg[3] == 0x00);
  tune(14100000u);
  expect("another low-band frequency: nothing is sent to the synthesizers", hmc[0].n_words == 0 && hmc[1].n_words == 0);
  tune(146000000u);
  expect("back to the high band: switched on again", hmc[0].vals[0] == 0xF88 && hmc[1].vals[0] == 0xF88 && pin(P_A, 7) == 0);

  printf("frequencies, from what was written to the chips\n");
  { // Frequencies a sweep really uses are round numbers; a frequency typed to the last hertz is not.
    static const uint32_t lf[] = {50000, 100000, 500000, 501000, 1000000, 3999000, 4000000, 4001000, 7100000, 13825000, 14175000, 14525000, 28500000, 50100000,
                                  95000000, 95850000, 96000000, 98000000, 99999000, 100000000, 100001000, 101200000, 120000000, 134000000, 134999000};
    static const uint32_t odd[] = {499999, 500001, 3999999, 4000001, 14175003, 78262273, 99999999, 100000001, 115097651, 134999999};
    long double worst_f = 0, worst_if = 0, odd_f = 0, odd_if = 0; uint32_t at_f = 0, at_if = 0, odd_at = 0; int below8 = 0; uint32_t b8lo = 0, b8hi = 0, frac_int = 0;
    for (unsigned i = 0; i < sizeof lf / sizeof *lf + sizeof odd / sizeof *odd; i++) {
      int is_odd = i >= sizeof lf / sizeof *lf;
      uint32_t f = is_odd ? odd[i - sizeof lf / sizeof *lf] : lf[i];
      tune(f);
      long double sig = si_out(1), lo = si_out(0), ef = fabsl(sig - f), ei = fabsl(lo - sig - 150000.0L);
      if (is_odd) { if (ef > odd_f) odd_f = ef; if (ei > odd_if) { odd_if = ei; odd_at = f; } }
      else { if (ef > worst_f) { worst_f = ef; at_f = f; } if (ei > worst_if) { worst_if = ei; at_if = f; } }
      for (int ch = 0; ch < 2 && !is_odd; ch++) {
        long double d = si_ratio(42 + 8 * ch);
        if (d < 8.0L && d != 4.0L && d != 6.0L) { below8++; if (!b8lo) b8lo = f; b8hi = f; }
        if ((si_reg[16 + ch] & 0x40) && d != floorl(d)) frac_int++;
      }
    }
    char what[200];
    snprintf(what, sizeof what, "Si5351, 50 kHz to 135 MHz, whole kilohertz: the test signal is exactly what was asked (worst %.3f Hz at %.6f MHz)", (double)worst_f, at_f / 1e6);
    expect(what, worst_f <= 0.01L);
    snprintf(what, sizeof what, "and the second signal is exactly 150 kHz above it (worst %.3f Hz at %.6f MHz)", (double)worst_if, at_if / 1e6);
    expect(what, worst_if <= 0.01L);
    snprintf(what, sizeof what, "at frequencies given to the hertz both stay within 25 Hz (test signal %.1f Hz, spacing %.1f Hz at %.6f MHz)", (double)odd_f, (double)odd_if, odd_at / 1e6);
    expect(what, odd_f <= 25.0L && odd_if <= 25.0L);
    if (odd_if > 1.0L) printf("  note at such a frequency the spacing is off by up to %.1f Hz (the divider's fraction is cut to 20 bits): a reading's phase then drifts\n"
                             "       between its reference and its test-port half, differently for the longer calibration reading than for a sweep reading\n", (double)odd_if);
    expect("a divider is only marked whole-number when it is one", frac_int == 0);
    if (below8) printf("  note the output divider is below 8 and not 4 or 6 at %d settings between %.3f and %.3f MHz: outside the chip's stated range (measured fine on a unit)\n", below8, b8lo / 1e6, b8hi / 1e6);
  }
  { static const uint32_t hf[] = {135000000, 135000001, 146000000, 149999999, 150000000, 250000000, 374900000, 375000000, 375100000, 440000000, 499999999, 500000000,
                                  749900000, 750000000, 750100000, 915000000, 1090000000, 1296000000, 1499900000, 1500000000, 1500100000, 2400000000u, 2999000000u, 3000000000u};
    long double worst_f = 0, worst_if = 0; uint32_t at_f = 0, at_if = 0; int vco_out = 0, same = 1; uint32_t vlo = 0, vhi = 0;
    for (unsigned i = 0; i < sizeof hf / sizeof *hf; i++) {
      tune(hf[i]);
      long double sig = hmc_out(0), lo = hmc_out(1), ef = fabsl(sig - hf[i]), ei = fabsl(lo - sig - 150000.0L);
      if (ef > worst_f) { worst_f = ef; at_f = hf[i]; }
      if (ei > worst_if) { worst_if = ei; at_if = hf[i]; }
      for (int n = 0; n < 2; n++) if (hmc_vco(n) < 1499999999.0L || hmc_vco(n) > 3000000001.0L) { vco_out++; if (!vlo) vlo = hf[i]; vhi = hf[i]; }
      if (hmc[0].n_words != hmc[1].n_words) same = 0;
    }
    char what[160];
    snprintf(what, sizeof what, "synthesizers, 135 MHz to 3 GHz: the test signal is within 2 Hz of what was asked (worst %.2f Hz at %.6f MHz)", (double)worst_f, at_f / 1e6);
    expect(what, worst_f <= 2.0L);
    snprintf(what, sizeof what, "and the second signal is 150 kHz above it, within 2 Hz (worst %.2f Hz at %.6f MHz)", (double)worst_if, at_if / 1e6);
    expect(what, worst_if <= 2.0L);
    expect("both chips get the same sequence of words at every frequency", same);
    if (vco_out) printf("  note a VCO is asked for a frequency outside 1.5 to 3.0 GHz at %d settings between %.3f and %.3f MHz (the second signal, 150 kHz above a band edge)\n", vco_out, vlo / 1e6, vhi / 1e6);
  }

  printf("readings\n");
  tune(14000000u);
  { cf_t g; memset(picks, 0, sizeof picks);
    int ok = rf_measure_s11(&g, 900); settle();
    float m = hypotf(g.re, g.im), a = atan2f(g.im, g.re) * 57.29578f;
    expect("reflection: the test port over the reference, 100 / 400 in size", ok && near(m, 0.25f, 0.002f));
    // The reading is the phase at the converter. The second signal is ABOVE the test signal, so the
    // converter's phase is the opposite of the phase at the port: a delay at the port arrives here as
    // an advance. Whether the unit corrects for that is what upstream issue #116 is about; this line
    // records what the code does today and has to change with it.
    expect("its angle is the test port's phase at the converter less the reference's, as it stands (+45 here)", near(a, 45.0f, 0.3f));
    expect("only the reference and the test port were listened to, and the bridge is left on the test port", picks[0] > 900 && picks[1] > 900 && picks[2] == 0 && picks[3] == 0 && selected() == 1); }
  { rf_meas_t m; memset(picks, 0, sizeof picks);
    rf_measure(&m, 900); settle();
    expect("the three-way reading takes the internal standard, the reference and the test port", m.ok && picks[2] > 900 && picks[0] > 900 && picks[1] > 900 &&
           near(hypotf(m.aux.re, m.aux.im) / hypotf(m.ref.re, m.ref.im), 50.0f / 400.0f, 0.002f) && near(hypotf(m.dut.re, m.dut.im) / hypotf(m.ref.re, m.ref.im), 0.25f, 0.002f));
    int lo, hi; span(0, 1, &lo, &hi);
    expect("and reports the reference's smallest and largest sample", m.lo == lo && m.hi == hi && hi - lo > 700); }
  { cf_t t; memset(picks, 0, sizeof picks);
    rf_s21_gain(0);
    int ok = rf_measure_s21(&t, 900); settle();
    float m = hypotf(t.re, t.im), a = atan2f(t.im, t.re) * 57.29578f;
    expect("through: PORT 2 over the reference, 800 / 400 in size, -30 in angle", ok && near(m, 2.0f, 0.01f) && near(a, -30.0f, 0.3f));
    expect("PORT 2 was listened to, and afterwards the receiver is back on the bridge, on the test port", picks[3] > 900 && pin(P_A, 5) == 1 && pin(P_B, 0) == 0 && selected() == 1);
    expect("the gain pins are as they were", pin(P_C, 1) == 0 && pin(P_C, 2) == 0);
    cf_t g; ok = rf_measure_s11(&g, 900); settle();
    expect("a reflection reading straight after it is right", ok && near(hypotf(g.re, g.im), 0.25f, 0.002f)); }
  { cf_t t; amp[3] = 200;                            // a weaker through signal, so more gain does not overflow this test's converter
    rf_s21_gain(1); int ok = rf_measure_s21(&t, 900); settle();
    float m1 = hypotf(t.re, t.im); int p1 = pin(P_C, 1), p2 = pin(P_C, 2);
    rf_s21_gain(3); ok = ok && rf_measure_s21(&t, 900); settle();
    float m3 = hypotf(t.re, t.im);
    expect("through gain 1 and 3 are set for the PORT 2 reading only, and taken off again", ok && near(m1, 2 * 200.0f / 400.0f, 0.01f) && near(m3, 4 * 200.0f / 400.0f, 0.02f) && !p1 && !p2 && !pin(P_C, 1) && !pin(P_C, 2));
    rf_s21_gain(0); amp[3] = 800; }
  { rf_probe_t p; rf_s21_gain(0);
    rf_probe(&p, 3000); settle();
    expect("levels: each input in dB below full scale (400, 100 and 800 counts of 2048)", p.ok && near(p.db[0], 20 * log10f(400.0f / 2048), 0.05f) && near(p.db[1], 20 * log10f(100.0f / 2048), 0.05f) && near(p.db[2], 20 * log10f(800.0f / 2048), 0.05f));
    int lo[4], hi[4]; for (int i = 0; i < 4; i++) span(i, 1, &lo[i], &hi[i]);
    expect("with each input's smallest and largest sample, and the switches put back", p.lo[0] == lo[0] && p.hi[0] == hi[0] && p.lo[1] == lo[1] && p.hi[1] == hi[1] && p.lo[2] == lo[3] && p.hi[2] == hi[3] && pin(P_A, 5) == 1 && pin(P_B, 0) == 0); }
  { cf_t z = {0, 0};
    expect("no signal at all reads as a floor, not as an error", rf_level_db(&z, 900) < -100.0f && isfinite(rf_level_db(&z, 900))); }
  { cf_t g = {1, 1}, t = {1, 1}; rf_meas_t m; rf_probe_t p;
    adc_live = 0;                                    // the converter stops delivering
    int a = rf_measure_s11(&g, 900), b = rf_measure_s21(&t, 900);
    rf_measure(&m, 900); rf_probe(&p, 900); settle();
    expect("a converter that delivers nothing: every reading says so and comes back, none hangs", a == 0 && b == 0 && g.re == 0 && g.im == 0 && t.re == 0 && !m.ok && !p.ok);
    expect("and the switches are still put back", pin(P_A, 5) == 1 && pin(P_B, 0) == 0 && pin(P_C, 1) == 0 && pin(P_C, 2) == 0);
    adc_live = 1;
    a = rf_measure_s11(&g, 900);
    expect("when it delivers again, readings are right again", a == 1 && near(hypotf(g.re, g.im), 0.25f, 0.002f)); }

  printf("a unit whose Si5351 does not answer\n");
  si_present = 0;
  { extern int rf_init(void); int f2 = rf_init(); settle();
    expect("is reported as not found, with the converter still running", !(f2 & RF_SI5351_FOUND) && (f2 & RF_ADC_RUNNING)); }

  printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
  return fails != 0;
}
