/*
 * DipStick for NanoVNA-F V2: signal source, receiver switching and sampling.
 * Written from scratch for this board. GPL v3 or later, like DipStick.
 *
 * How the board measures (worked out on a Rev.D unit):
 *   Below 135 MHz an Si5351 makes both signals: CLK1 = test signal, CLK0 = test signal + 150 kHz.
 *   From 135 MHz up two HMC830-type synthesizers do the same job (24 MHz reference). Rev.C: ADF4351 type.
 *   One receiver; switches pick what it listens to. Its 150 kHz output goes to ADC1 channel 6 (PA6),
 *   sampled at 1.5 MHz, so one cycle is exactly 10 samples. (Rev.C: 750 kHz and 5 samples.)
 *
 *   Si5351 I2C        SCL PB8, SDA PB9
 *   Synth 1 (signal)  SEN PE2, SCK PE4, SDI PE3
 *   Synth 2 (LO)      SEN PE6, SCK PE5, SDI PE3
 *   Source select     PA7 = 1, PB1 = 0: Si5351;  PA7 = 0, PB1 = 1: synthesizers
 *   Receiver gain     PC1, PC2 (0 = lowest)
 *   Receiver input    PA5 = 1, PB0 = 0: reflection bridge;  PA5 = 0, PB0 = 1: port 2
 *   Bridge mode       PC3 = 0, PC4 = 1: reference;  0, 0: test port;  1, 0: internal standard
 *   PA8               high while measuring (the original firmware does the same)
 */
#include <math.h>
#include "hw.h"
#include "rf.h"

#define RCC_AHBENR  REG(0x40021014)
#define RCC_APB2ENR REG(0x40021018)
#define ADC1_SR    REG(0x40012400)
#define ADC1_CR1   REG(0x40012404)
#define ADC1_CR2   REG(0x40012408)
#define ADC1_SMPR2 REG(0x40012410)
#define ADC1_SQR1  REG(0x4001242C)
#define ADC1_SQR3  REG(0x40012434)
#define ADC1_DR_ADDR 0x4001244C
#define DMA_CCR1   REG(0x40020008)
#define DMA_CNDTR1 REG(0x4002000C)
#define DMA_CPAR1  REG(0x40020010)
#define DMA_CMAR1  REG(0x40020014)

#define XTAL     24000000u
#define IF_HZ    150000u
#define LF_LIMIT 135000000u      /* below this the Si5351 is the source */

/* ---------------- Si5351 over bit-banged I2C ---------------- */
#define SCL_H() PIN_HI(GPIOB, 8)
#define SCL_L() PIN_LO(GPIOB, 8)
#define SDA_H() PIN_HI(GPIOB, 9)
#define SDA_L() PIN_LO(GPIOB, 9)
#define I2C_T 120                 /* about 2.5 us a half clock: a 200 kHz bus */
static void i2c_start(void) { SDA_H(); SCL_H(); spin(I2C_T); SDA_L(); spin(I2C_T); SCL_L(); spin(I2C_T); }
static void i2c_stop(void)  { SDA_L(); spin(I2C_T); SCL_H(); spin(I2C_T); SDA_H(); spin(I2C_T); }
static int i2c_tx(uint8_t b) {
  for (int i = 0; i < 8; i++, b <<= 1) {
    PIN_SET(GPIOB, 9, b & 0x80);
    spin(I2C_T); SCL_H(); spin(I2C_T); SCL_L();
  }
  SDA_H(); spin(I2C_T); SCL_H(); spin(I2C_T);
  int ack = !((G_IDR(GPIOB) >> 9) & 1);
  SCL_L(); spin(I2C_T);
  return ack;
}
static int si_wn(uint8_t reg, const uint8_t *d, int n) {
  i2c_start();
  int ok = i2c_tx(0xC0) && i2c_tx(reg);
  for (int i = 0; ok && i < n; i++) ok = i2c_tx(d[i]);
  i2c_stop();
  return ok;
}
static int si_w(uint8_t reg, uint8_t v) { return si_wn(reg, &v, 1); }

static uint32_t gcd(uint32_t a, uint32_t b) { while (b) { uint32_t t = a % b; a = b; b = t; } return a; }
static void reduce(uint32_t *num, uint32_t *den) {
  if (*num) { uint32_t g = gcd(*num, *den); *num /= g; *den /= g; }
  while (*den >= (1u << 20)) { *num >>= 1; *den >>= 1; }
}
/* the three numbers the chip wants for the ratio a + b/c */
static void si_params(uint8_t *r, uint32_t a, uint32_t b, uint32_t c, uint8_t rdiv) {
  uint32_t p1, p2, p3;
  if (b == 0) { p1 = 128 * a - 512; p2 = 0; p3 = 1; }
  else { uint32_t f = 128 * b / c; p1 = 128 * a + f - 512; p2 = 128 * b - c * f; p3 = c; }
  r[0] = (uint8_t)(p3 >> 8); r[1] = (uint8_t)p3;
  r[2] = (uint8_t)(rdiv | ((p1 >> 16) & 3)); r[3] = (uint8_t)(p1 >> 8); r[4] = (uint8_t)p1;
  r[5] = (uint8_t)(((p3 >> 16) & 0xF) << 4 | ((p2 >> 16) & 0xF)); r[6] = (uint8_t)(p2 >> 8); r[7] = (uint8_t)p2;
}
static void si_pll(int pllb, uint32_t a, uint32_t b, uint32_t c) {
  uint8_t r[8]; si_params(r, a, b, c, 0);
  si_wn(pllb ? 34 : 26, r, 8);
}
static void si_ms(int ch, int pllb, uint32_t a, uint32_t b, uint32_t c, uint8_t rdiv) {
  uint8_t r[8]; si_params(r, a, b, c, rdiv);
  si_wn((uint8_t)(42 + 8 * ch), r, 8);
  si_w((uint8_t)(16 + ch), (uint8_t)(0x0C | (pllb ? 0x20 : 0) | (b == 0 ? 0x40 : 0)));   /* 2 mA drive */
}
/* output = pllfreq / (a + b/c), PLL left alone */
static void si_out_fixedpll(int ch, int pllb, uint32_t pllfreq, uint32_t freq, uint8_t rdiv) {
  uint32_t a = pllfreq / freq, num = pllfreq - a * freq, den = freq;
  reduce(&num, &den);
  si_ms(ch, pllb, a, num, den, rdiv);
}
/* output = freq with a whole-number divider `div`; the PLL does the fine tuning */
static void si_out_tunedpll(int ch, int pllb, uint32_t freq, uint32_t div) {
  uint32_t total = freq * div, a = total / XTAL, num = total - a * XTAL, den = XTAL;
  reduce(&num, &den);
  si_pll(pllb, a, num, den);
  si_ms(ch, pllb, div, 0, 1, 0);
}

static int8_t si_band = -1;      /* -1: not programmed yet */
static int8_t si_outputs = -1;   /* 1: outputs on */
static void si_off(void) {
  if (si_outputs == 0) return;
  si_w(3, 0xFF); si_w(16, 0x80);
  si_outputs = 0;
}
static int si_init(void) {
  int ok = si_w(3, 0xFF);
  static const uint8_t pd[3] = {0x80, 0x80, 0x80};
  si_wn(16, pd, 3);
  si_w(183, 0xC0);                 /* crystal load */
  si_pll(0, 32, 0, 1);             /* both PLLs at 24 MHz x 32 = 768 MHz */
  si_pll(1, 32, 0, 1);
  si_w(177, 0xA0);
  si_ms(2, 1, 104, 0, 1, 0);       /* third output kept as the board had it */
  si_w(3, 0x00);
  si_outputs = 1;                  /* band stays unknown: the first tuning restarts the PLLs */
  return ok;
}
static void si_set(uint32_t freq) {
  uint32_t ofreq = freq + IF_HZ;
  uint8_t rdiv = 0; uint32_t mul = 1;
  if (freq <= 500000u) { rdiv = 0x60; mul = 64; }          /* extra divide by 64 */
  else if (freq <= 4000000u) { rdiv = 0x30; mul = 8; }     /* extra divide by 8 */
  int band = freq <= 100000000u ? 0 : 1;
  int changed = band != si_band || si_outputs != 1;
  if (changed) si_off();
  if (band == 0) {
    if (si_band != 0) si_pll(0, 32, 0, 1);
    si_out_fixedpll(0, 0, XTAL * 32, ofreq * mul, rdiv);
    si_out_fixedpll(1, 0, XTAL * 32, freq * mul, rdiv);
  } else {
    si_out_tunedpll(0, 0, ofreq, 6);
    si_out_tunedpll(1, 1, freq, 6);
    si_out_fixedpll(2, 1, freq * 6, 8000000u, 0);
  }
  if (changed) {
    si_w(177, 0xAC);               /* restart both PLLs */
    si_w(3, 0x00);
    si_outputs = 1;
    delay_ms(8);
  }
  si_band = (int8_t)band;
}

#ifdef DT_FV2_REVC
/* ---------------- Rev.C: the two synthesizers have the ADF4351 register set ----------------
   Same pins: SEN is the chip's latch (LE). Six 32-bit registers, the low 3 bits are the address. */
#define SYN_STEP 15000u                             /* tuning step of the VCO: 24 MHz / 1600 */
static void syn_write(int n, uint32_t val) {
  int le = n ? 6 : 2, sck = n ? 5 : 4, sdi = 3;
  enum { T = 20 };                                  /* about 0.5 us a half clock */
  PIN_LO(GPIOE, le); PIN_LO(GPIOE, sck); spin(T);
  for (int i = 0; i < 32; i++, val <<= 1) {
    PIN_SET(GPIOE, sdi, val & 0x80000000u); spin(T); PIN_HI(GPIOE, sck); spin(T); PIN_LO(GPIOE, sck);
  }
  spin(T); PIN_HI(GPIOE, le); spin(T); PIN_LO(GPIOE, le);
}
static void syn_init(void) {
  delay_ms(100);
  static const uint32_t init[] = {0x00400005, 0x00A55024, 0x00000033, 0x04005E42, 0x08000000 | (1600 << 3) | 1, 0x00008000};
  for (int k = 0; k < 12; k++)                      /* R5 down to R0, twice over */
    for (int n = 0; n < 2; n++) syn_write(n, init[k % 6]);
}
static void syn_off(void) {
  static const uint32_t off[] = {0, 4};             /* outputs off */
  for (int k = 0; k < 4; k++) syn_write(k & 1, off[k >> 1]);
}
static void syn_set(uint32_t f) {
  uint32_t d = 0;                                   /* output divider 2^d: the VCO runs at 2.2 .. 4.4 GHz */
  while (d < 6 && f <= (2200000000u >> d)) d++;
  uint32_t r4 = 0x00855034u | (d << 20) | (f >= 1200000000u ? 8 : 0);   /* more output level higher up */
  uint32_t k = (uint32_t)((((uint64_t)f << d) + SYN_STEP / 2) / SYN_STEP);
  for (int n = 0; n < 2; n++, k += (IF_HZ / SYN_STEP) << d) {           /* signal, then signal + 150 kHz */
    syn_write(n, r4);
    syn_write(n, (k / 1600) << 15 | (k % 1600) << 3);
  }
}
#else
/* ---------------- the two synthesizers (HMC830 register set) ---------------- */
static void hmc_write(int n, uint8_t reg, uint32_t val) {
  int sen = n ? 6 : 2, sck = n ? 5 : 4, sdi = 3;
  enum { T = 20 };                                  /* about 0.5 us a half clock */
  PIN_LO(GPIOE, sen); spin(T); PIN_HI(GPIOE, sen); spin(T); PIN_LO(GPIOE, sck); spin(T);
  uint8_t a = reg & 0x1F;                           /* leading 0 = write, then 6 address bits */
  for (int i = 0; i < 7; i++, a <<= 1) {
    PIN_LO(GPIOE, sck); PIN_SET(GPIOE, sdi, a & 0x40); spin(T); PIN_HI(GPIOE, sck); spin(T);
  }
  for (int i = 0; i < 24; i++, val <<= 1) {
    PIN_LO(GPIOE, sck); PIN_SET(GPIOE, sdi, val & 0x800000u); spin(T); PIN_HI(GPIOE, sck); spin(T);
  }
  PIN_LO(GPIOE, sdi); PIN_LO(GPIOE, sck); spin(T); PIN_HI(GPIOE, sck); spin(T); PIN_LO(GPIOE, sck); spin(T);
  PIN_LO(GPIOE, sen); spin(T);
}
static void hmc_setup(int n) {
  static const struct { uint8_t reg; uint32_t val; } init[] = {
    {0x01, 0x000001}, {0x02, 0x000001},              /* enable by pin; reference divider 1 */
    {0x05, 0x00E090}, {0x05, 0x000898}, {0x05, 0x000000},   /* VCO output stage */
    {0x06, 0x000F4A}, {0x07, 0x000CCD}, {0x08, 0xC1BEFF}, {0x09, 0x00376E},
    {0x0A, 0x002046}, {0x0B, 0x07C061}, {0x0F, 0x000081},
  };
  for (unsigned i = 0; i < sizeof init / sizeof init[0]; i++) hmc_write(n, init[i].reg, init[i].val);
}
static int8_t hmc_on[2] = {-1, -1};
static void hmc_enable(int n, int on) {
  if (hmc_on[n] == on) return;
  hmc_write(n, 0x05, on ? 0xF88 : 0x008);            /* VCO on / off */
  hmc_on[n] = (int8_t)on;
}
static void hmc_set(int n, uint32_t f) {
  if (f > 3001000000u) f = 3001000000u;
  if (f < 25000000u) f = 25000000u;
  /* the VCO runs at 1.5 .. 3 GHz; pick the output divider that puts it there */
  uint32_t k = 3000000000u / f, div, top;
  if (k < 2) { div = 1; top = 1; }
  else if (k < 3) { div = 2; top = 1; }
  else if (k > 62) { div = 62; top = 0; }
  else { div = k & ~1u; top = div < 3; }
  uint32_t vco = f * div;
  uint32_t nint = vco / XTAL;
  uint32_t nfrac = (uint32_t)(((uint64_t)(vco % XTAL) << 24) / XTAL);
  hmc_setup(n);
  hmc_write(n, 0x05, 0x10 | (top ? 0x8000u : 0) | (div << 7) | (3u << 13));   /* divider, full output level */
  hmc_write(n, 0x05, 0);
  hmc_write(n, 0x03, nint);
  hmc_write(n, 0x04, nfrac);
}
static void hmc_init(void) {
  delay_ms(100);
  PIN_LO(GPIOE, 2); PIN_LO(GPIOE, 6); PIN_LO(GPIOE, 4); PIN_LO(GPIOE, 5);
  delay_ms(5);
  /* The chips take their serial mode from which of the two lines rises first: enable, then clock,
     clearly apart (they used to go up within nanoseconds of each other, on slow pin drivers). */
  PIN_HI(GPIOE, 2); PIN_HI(GPIOE, 6);
  udelay(5);
  PIN_HI(GPIOE, 4); PIN_HI(GPIOE, 5);
  udelay(5);
  hmc_setup(0);
  delay_ms(100);
  hmc_setup(1);
  /* hmc_on stays "not known": the first hmc_enable writes the VCO on or off, whatever it is. A chip
     that kept its supply through a restart can still be off from the last low-band sweep. */
}
#endif

/* ---------------- switches ---------------- */
enum { SW_REF, SW_DUT, SW_AUX };
static void sw_bridge(int s) {
  PIN_SET(GPIOC, 3, s == SW_AUX);
  PIN_SET(GPIOC, 4, s == SW_REF);
  PIN_LO(GPIOB, 0);
  PIN_HI(GPIOA, 5);
}
static void sw_source(uint32_t f) {
  if (f < LF_LIMIT) { PIN_HI(GPIOA, 7); PIN_LO(GPIOB, 1); }
  else              { PIN_LO(GPIOA, 7); PIN_HI(GPIOB, 1); }
#ifdef DT_FV2_REVC                                  /* above the Si5351's range, the gain stock uses there */
  PIN_SET(GPIOC, 1, f > 2500000000u); PIN_SET(GPIOC, 2, f >= LF_LIMIT && f <= 2500000000u);
#else
  PIN_LO(GPIOC, 1); PIN_LO(GPIOC, 2);                /* lowest receiver gain */
#endif
}

/* ---------------- sampling ---------------- */
#ifdef DT_FV2_REVC
#define CYCLE  5u                /* samples in one 150 kHz cycle */
#define NBUF   1500u             /* multiple of CYCLE, so a buffer position also tells the phase */
#define SETTLE 75u               /* samples to skip after moving a switch (100 us) */
#else
#define CYCLE  10u
#define NBUF   3000u
#define SETTLE 150u
#endif
static uint16_t adc_buf[NBUF];
static uint32_t rd;
static int adc_dead;
#ifdef DT_FV2_REVC
static const int16_t tab_cos[CYCLE] = {32767, 10126, -26509, -26509, 10126};
static const int16_t tab_sin[CYCLE] = {0, 31163, 19260, -19260, -31163};
#else
static const int16_t tab_cos[CYCLE] = {32767, 26509, 10126, -10126, -26509, -32767, -26509, -10126, 10126, 26509};
static const int16_t tab_sin[CYCLE] = {0, 19260, 31163, 31163, 19260, 0, -19260, -31163, -31163, -19260};
#endif

static uint32_t adc_wr(void) { uint32_t n = DMA_CNDTR1; return (n && n <= NBUF) ? NBUF - n : 0; }
static uint32_t adc_avail(void) {
  uint32_t spins = 0;
  for (;;) {
    uint32_t w = adc_wr(), av = w >= rd ? w - rd : w + NBUF - rd;
    if (av) return av;
    if (++spins > 400000u) { adc_dead = 1; return 0; }
  }
}
static void adc_skip(uint32_t n) {
  while (n && !adc_dead) {
    uint32_t av = adc_avail();
    if (av > n) av = n;
    rd += av; if (rd >= NBUF) rd -= NBUF;
    n -= av;
  }
}
static void adc_acc(uint32_t n, cf_t *z, int *lo, int *hi) {
  int64_t si = 0, sq = 0;
  int mn = 4095, mx = 0;
  uint32_t ph = rd % CYCLE;
  while (n && !adc_dead) {
    uint32_t av = adc_avail();
    if (av > n) av = n;
    n -= av;
    while (av--) {
      int32_t s = adc_buf[rd];
      si += s * tab_cos[ph];
      sq += s * tab_sin[ph];
      if (s < mn) mn = s;
      if (s > mx) mx = s;
      if (++rd == NBUF) rd = 0;
      if (++ph == CYCLE) ph = 0;
    }
  }
  z->re = (float)si; z->im = -(float)sq;
  if (lo) *lo = mn;
  if (hi) *hi = mx;
}

static int adc_start(void) {
  RCC_AHBENR |= 1;                                   /* DMA1 */
  RCC_APB2ENR |= 1u << 9;                            /* ADC1 */
  pin_mode(GPIOA, 6, PM_ANALOG);
  DMA_CCR1 = 0;
  DMA_CPAR1 = ADC1_DR_ADDR;
  DMA_CMAR1 = (uint32_t)adc_buf;
  DMA_CNDTR1 = NBUF;
  DMA_CCR1 = 0x15A1;                                 /* 16-bit, memory increment, circular, on */
  ADC1_CR1 = 0;
  ADC1_CR2 = 1; delay_ms(2);
  ADC1_CR2 |= 1u << 3;
  for (int i = 0; i < 200000 && (ADC1_CR2 & (1u << 3)); i++) {}
  ADC1_CR2 |= 1u << 2;
  for (int i = 0; i < 200000 && (ADC1_CR2 & (1u << 2)); i++) {}
  ADC1_SMPR2 = 0;                                    /* shortest sample time: 14 clocks per sample */
  ADC1_SQR1 = 0; ADC1_SQR3 = 6;
  ADC1_CR2 = 1u | (1u << 1) | (1u << 8) | (7u << 17) | (1u << 20);   /* on, continuous, DMA, software start */
  ADC1_CR2 |= 1u << 22;
  delay_ms(3);
  uint32_t a = adc_wr(); delay_ms(1);
  return adc_wr() != a || DMA_CNDTR1 != NBUF;
}

/* ---------------- public ---------------- */
int rf_init(void) {
  /* switch and control pins, all low to start with */
  static const struct { uint32_t port; uint8_t pin, mode; } out[] = {
    {GPIOA, 5, PM_OUT50}, {GPIOA, 7, PM_OUT50}, {GPIOA, 8, PM_OUT50},
    {GPIOB, 0, PM_OUT50}, {GPIOB, 1, PM_OUT50},
    {GPIOC, 1, PM_OUT50}, {GPIOC, 2, PM_OUT50}, {GPIOC, 3, PM_OUT50}, {GPIOC, 4, PM_OUT50},
    {GPIOE, 2, PM_OUT2}, {GPIOE, 3, PM_OUT2}, {GPIOE, 4, PM_OUT2}, {GPIOE, 5, PM_OUT2}, {GPIOE, 6, PM_OUT2},
  };
  for (unsigned i = 0; i < sizeof out / sizeof out[0]; i++) { PIN_LO(out[i].port, out[i].pin); pin_mode(out[i].port, out[i].pin, out[i].mode); }
  /* four more lines the original firmware drives; held at the levels it leaves them at */
  PIN_HI(GPIOB, 7);  pin_mode(GPIOB, 7, PM_OUT2);
  PIN_LO(GPIOC, 5);  pin_mode(GPIOC, 5, PM_OUT2);
  PIN_LO(GPIOC, 12); pin_mode(GPIOC, 12, PM_OUT2);
  PIN_HI(GPIOC, 10); pin_mode(GPIOC, 10, PM_OUT50);
  /* I2C lines idle high, open drain */
  SCL_H(); SDA_H(); pin_mode(GPIOB, 8, PM_OD50); pin_mode(GPIOB, 9, PM_OD50);
  delay_ms(20);
  int flags = 0;
  if (si_init()) flags |= RF_SI5351_FOUND;
#ifdef DT_FV2_REVC
  syn_init();
#else
  hmc_init();
#endif
  if (adc_start()) flags |= RF_ADC_RUNNING;
  PIN_HI(GPIOA, 8);                                  /* on for as long as we are measuring */
  return flags;
}

void rf_set_freq(uint32_t f) {
  static int8_t mode = -1;                           /* 0 = Si5351, 1 = synthesizers */
  static uint32_t last;
  if (f == last && mode >= 0) return;                /* already there (one-frequency modes) */
  last = f;
  int m = f >= LF_LIMIT;
#ifdef DT_FV2_REVC
  if (!m) {
    if (mode != 0) syn_off();
    si_set(f);
  } else {
    si_off();
    syn_set(f);
  }
#else
  if (!m) {
    hmc_enable(0, 0); hmc_enable(1, 0);
    si_set(f);
  } else {
    si_off();
    hmc_enable(0, 1); hmc_enable(1, 1);
    hmc_set(0, f);
    hmc_set(1, f + IF_HZ);
  }
#endif
  sw_source(f);
  /* settling: the Si5351 follows at once, the synthesizers re-tune their VCO (the original firmware waits 5 ms) */
  delay_ms(m != mode ? 30 : m ? 6 : 3);
  mode = (int8_t)m;
}

void rf_measure(rf_meas_t *m, uint32_t n) {
  adc_dead = 0;
  sw_bridge(SW_AUX); rd = adc_wr();
  adc_skip(SETTLE); adc_acc(n, &m->aux, 0, 0);
  sw_bridge(SW_REF);
  adc_skip(SETTLE); adc_acc(n, &m->ref, &m->lo, &m->hi);
  sw_bridge(SW_DUT);
  adc_skip(SETTLE); adc_acc(n, &m->dut, 0, 0);
  m->ok = !adc_dead;
}

/* Reflection only, for sweeps: reference then test port, back to back */
int rf_measure_s11(cf_t *g, uint32_t n) {
  cf_t ref, dut;
  adc_dead = 0;
  sw_bridge(SW_REF); rd = adc_wr();
  adc_skip(SETTLE); adc_acc(n, &ref, 0, 0);
  sw_bridge(SW_DUT);
  adc_skip(SETTLE); adc_acc(n, &dut, 0, 0);
  float d = ref.re * ref.re + ref.im * ref.im;
  if (adc_dead || d <= 0) { g->re = g->im = 0; return 0; }
  g->re = (dut.re * ref.re + dut.im * ref.im) / d;
  g->im = (dut.im * ref.re - dut.re * ref.im) / d;
  return 1;
}

/* Through (S21), experimental. From the pin notes at the top: PA5 = 0, PB0 = 1 puts PORT 2 on the
   receiver in place of the bridge. The reference is read first, through the bridge as for
   reflection. Then the bridge is set to "test port", so that the signal leaves by PORT 1 (in
   "reference" it does not: on a Rev.D unit a cable between the ports then read 58 dB down, and
   about 12 dB up once this was done), the receiver's input is moved to PORT 2, the gain raised if
   asked for, and after a longer settle (the switches and the gain stage have moved) the same number
   of samples is taken. Gain and input go back before returning, so the next reflection reading
   finds them as it expects. Measured on that unit with a short cable, 5 to 134 MHz: at gain 0 the
   converter is used to about a third of its range; gains 1 and 3 overload it, so 0 is the default.
   The ratio is raw: cable, switch and gain step are all in it. A through normalization (cable
   between the ports) divides them out. */
static uint8_t s21_gain;
void rf_s21_gain(int g) { s21_gain = (uint8_t)(g & 3); }
int rf_measure_s21(cf_t *t, uint32_t n) {
  cf_t ref, thr;
  adc_dead = 0;
  sw_bridge(SW_REF); rd = adc_wr();
  adc_skip(SETTLE); adc_acc(n, &ref, 0, 0);
  sw_bridge(SW_DUT);                                 /* the signal out of PORT 1 */
  PIN_LO(GPIOA, 5); PIN_HI(GPIOB, 0);                /* receiver to PORT 2 */
  uint32_t c1 = G_ODR(GPIOC) & 2u, c2 = G_ODR(GPIOC) & 4u;   /* the gain as it was (sw_source set it) */
  if (s21_gain) { PIN_SET(GPIOC, 1, s21_gain & 1); PIN_SET(GPIOC, 2, s21_gain & 2); }
  adc_skip(4 * SETTLE); adc_acc(n, &thr, 0, 0);
  PIN_SET(GPIOC, 1, c1); PIN_SET(GPIOC, 2, c2);
  sw_bridge(SW_DUT);                                 /* receiver back on the bridge */
  adc_skip(SETTLE);                                  /* and settled there, should a reflection reading follow at once */
  float d = ref.re * ref.re + ref.im * ref.im;
  if (adc_dead || d <= 0) { t->re = t->im = 0; return 0; }
  t->re = (thr.re * ref.re + thr.im * ref.im) / d;
  t->im = (thr.im * ref.re - thr.re * ref.im) / d;
  return 1;
}

float rf_level_db(const cf_t *z, uint32_t n);
void rf_probe(rf_probe_t *p, uint32_t n) {
  cf_t z;
  adc_dead = 0;
  sw_bridge(SW_REF); rd = adc_wr();
  adc_skip(SETTLE); adc_acc(n, &z, &p->lo[0], &p->hi[0]); p->db[0] = rf_level_db(&z, n);
  sw_bridge(SW_DUT);
  adc_skip(SETTLE); adc_acc(n, &z, &p->lo[1], &p->hi[1]); p->db[1] = rf_level_db(&z, n);
  PIN_LO(GPIOA, 5); PIN_HI(GPIOB, 0);                /* receiver to PORT 2, as rf_measure_s21 does */
  uint32_t c1 = G_ODR(GPIOC) & 2u, c2 = G_ODR(GPIOC) & 4u;
  if (s21_gain) { PIN_SET(GPIOC, 1, s21_gain & 1); PIN_SET(GPIOC, 2, s21_gain & 2); }
  adc_skip(4 * SETTLE); adc_acc(n, &z, &p->lo[2], &p->hi[2]); p->db[2] = rf_level_db(&z, n);
  PIN_SET(GPIOC, 1, c1); PIN_SET(GPIOC, 2, c2);
  sw_bridge(SW_DUT);
  adc_skip(SETTLE);
  p->ok = !adc_dead;
}

float rf_level_db(const cf_t *z, uint32_t n) {
  float mag = sqrtf(z->re * z->re + z->im * z->im);
  float pk = 2.0f * mag / ((float)n * 32767.0f);     /* peak, in converter counts */
  if (pk < 0.01f) pk = 0.01f;
  return 20.0f * log10f(pk / 2048.0f);
}
