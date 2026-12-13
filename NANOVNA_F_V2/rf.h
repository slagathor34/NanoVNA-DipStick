/*
 * DipStick for NanoVNA-F V2: signal source, receiver switching and sampling.
 * Written from scratch for this board. GPL v3 or later, like DipStick.
 */
#pragma once
#include <stdint.h>

typedef struct { float re, im; } cf_t;
typedef struct {
  cf_t ref, dut, aux;      /* receiver reading on the reference path, the test port, the internal standard */
  int lo, hi;              /* smallest and largest raw sample seen on the reference reading */
  int ok;                  /* 0 if the sampler did not deliver data */
} rf_meas_t;

#define RF_SI5351_FOUND 1
#define RF_ADC_RUNNING  2
int  rf_init(void);                       /* returns RF_* flags */
void rf_set_freq(uint32_t hz);            /* 50 kHz .. 3 GHz; waits for the source to settle */
void rf_measure(rf_meas_t *m, uint32_t nsamp);   /* nsamp is a multiple of 10 (1500 = 1 ms; Rev.C 750) */
int  rf_measure_s11(cf_t *g, uint32_t nsamp);    /* raw reflection (test port / reference); 0 if no data */
/* Raw through reading (PORT 2 / reference), experimental: the receiver's input is moved from the
   reflection bridge to PORT 2 for it, at the gain rf_s21_gain() chose, and put back. 0 if no data. */
int  rf_measure_s21(cf_t *t, uint32_t nsamp);
void rf_s21_gain(int g);                         /* 0 (lowest, as for reflection) .. 3 */
/* What the receiver sees on each of its three inputs at the frequency set, for finding out how the
   through path behaves: level in dB below full scale, and the smallest and largest raw sample
   (0 and 4095 are the converter's limits). [0] reference, [1] test port, [2] PORT 2 at the through gain. */
typedef struct { float db[3]; int lo[3], hi[3]; int ok; } rf_probe_t;
void rf_probe(rf_probe_t *p, uint32_t nsamp);
float rf_level_db(const cf_t *z, uint32_t nsamp);   /* signal level, dB below full scale */
#ifdef DT_FV3
int  rf_v3_lmx(void);                     /* 1: LMX2572-type synthesizers, 0: MAX2870-type (known after rf_init) */
#endif
