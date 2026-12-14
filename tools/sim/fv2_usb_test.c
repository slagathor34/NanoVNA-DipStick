// build: -DDT_HOST_TEST
// PC test of the F V2 Rev.D's USB serial port (NANOVNA_F_V2/usb.c) against a simulated peripheral,
// with this file playing the PC: bus reset, the set-up requests a PC makes when a serial port is
// plugged in, data both ways, a PC that stops reading, a PC that sends faster than it is read,
// and a reset in the middle of it all. Written by slagathor34.
//
// The simulated peripheral follows the STM32F103 / AT32F403A full-speed device: endpoint register
// bits that flip when written 1 or clear when written 0, a table of buffers in packet memory, and
// the rule that a packet only goes through while its endpoint's status is VALID. It also checks
// what a real PC checks silently: that each packet carries the DATA0/DATA1 toggle it expects.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int fails;
static void expect(const char *what, int ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

// ---- the simulated peripheral ----
static uint16_t reg[0x80 / 4];           // by offset / 4
static uint16_t pma[256];                // packet memory, 512 bytes
static uint32_t clk_cfg, apb1enr, apb1rstr, sim_ms;
static int on_crystal = 1, pullup_log[4], pullup_n;

static uint16_t sim_rd(unsigned off) { return reg[off / 4]; }
static void sim_wr(unsigned off, unsigned v) {
  v &= 0xFFFF;
  if (off < 0x20) {                      // an endpoint register
    uint16_t r = reg[off / 4];
    r = (uint16_t)((r & ~0x070Fu) | (v & 0x070F));          // type, kind, address: as written
    r ^= (uint16_t)(v & 0x7070);                            // status and toggle bits: flipped by a 1
    r &= (uint16_t)(v | ~0x8080u);                          // the two "done" flags: cleared by a 0
    reg[off / 4] = r;
  } else if (off == 0x44) reg[off / 4] &= (uint16_t)(v | 0x80FF);   // interrupt flags: cleared by a 0
  else {
    if (off == 0x60 && pullup_n < 4 && (!pullup_n || pullup_log[pullup_n - 1] != !(v & 2))) pullup_log[pullup_n++] = !(v & 2);
    reg[off / 4] = (uint16_t)v;
  }
}
#define USB_RD(off)    sim_rd(off)
#define USB_WR(off, v) sim_wr(off, (unsigned)(v))
#define PMA_RD(off)    pma[(off) / 2]
#define PMA_WR(off, v) (pma[(off) / 2] = (uint16_t)(v))
#define USB_CLK_CFG    clk_cfg
#define USB_APB1ENR    apb1enr
#define USB_APB1RSTR   apb1rstr
#define USB_WAIT_MS(n) (sim_ms += (n))
static uint32_t tick(void);             // time passes while the firmware waits, and a PC may act meanwhile (below)
#define USB_NOW_MS()   tick()
#define USB_ON_CRYSTAL on_crystal
static int irq_enabled, irq_offs, irq_bad;   // the interrupt's enable bit; times it was switched off; a switch-on while it should be held
#define USB_IRQ_OFF()  (irq_enabled = 0, irq_offs++)
static void irq_fire(void);             // an interrupt that came while held off runs the moment it is let in again
#define USB_IRQ_ON()   (irq_enabled = 1, irq_fire())
#include "../../NANOVNA_F_V2/usb.c"

// ---- the PC ----
static int host_addr, tog_in[3], tog_out[3], tog_err;
static int lazy;   // 1: the firmware does not get to look at the bus after each packet (it was busy measuring)
// Looking at the bus is the interrupt handler when the interrupt is enabled, as on the unit
#define SERVE() do { if (!lazy) for (int i_ = 0; i_ < 4; i_++) { if (irq_enabled) usb_irq_handler(); else irq_bad++; usb_poll(); } } while (0)
enum { H_NAK = -1, H_STALL = -2, H_GONE = -3 };
static int listening(void) { return (reg[0x4C / 4] & 0x80) && (reg[0x4C / 4] & 0x7F) == host_addr; }
static void done(unsigned ep, int rx) { reg[ep] |= rx ? 0x8000 : 0x0080; reg[0x44 / 4] = (uint16_t)((reg[0x44 / 4] & ~0x1Fu) | 0x8000 | ep | (rx ? 0x10 : 0)); }
static void host_reset(void) {
  reg[0x44 / 4] |= 0x0400; host_addr = 0;
  for (int i = 0; i < 8; i++) reg[i] = 0;         // a bus reset clears the endpoint registers
  reg[0x4C / 4] = 0;
  for (int i = 0; i < 4; i++) { if (irq_enabled) usb_irq_handler(); usb_poll(); }   // the interrupt first, as on the unit
}
static void host_setup(const uint8_t *s) {
  if (!listening()) return;
  unsigned a = pma[(8 * 0 + 4) / 2];
  for (int i = 0; i < 8; i += 2) pma[(a + i) / 2] = (uint16_t)(s[i] | s[i + 1] << 8);
  pma[(8 * 0 + 6) / 2] = (uint16_t)((pma[(8 * 0 + 6) / 2] & 0xFC00) | 8);
  // A set-up packet is always taken: both ways then answer NAK, both toggles are 1. A "sent" flag
  // the firmware has not looked at yet stays as it is.
  reg[0] = (uint16_t)((reg[0] & 0x078F) | 0x0800 | 0x2000 | 0x0020 | 0x4000 | 0x0040);
  done(0, 1);
  tog_in[0] = tog_out[0] = 1;
  SERVE();
}
// The PC asks endpoint ep for a packet. Returns its length, or H_NAK / H_STALL.
static int host_in(unsigned ep, uint8_t *buf) {
  if (!listening()) return H_GONE;
  unsigned st = reg[ep] >> 4 & 3;
  if (st == 1) return H_STALL;
  if (st != 3) return H_NAK;
  unsigned a = pma[(8 * ep + 0) / 2], n = pma[(8 * ep + 2) / 2] & 0x3FF;
  for (unsigned i = 0; i < n; i++) buf[i] = (uint8_t)(pma[(a + i) / 2] >> (i & 1 ? 8 : 0));
  if ((reg[ep] >> 6 & 1) != (unsigned)tog_in[ep]) tog_err++;
  tog_in[ep] ^= 1;
  reg[ep] ^= 0x0040;                               // the toggle moves on
  reg[ep] = (uint16_t)((reg[ep] & ~0x0030u) | 0x0020);   // and the endpoint says NAK until the firmware has another
  done(ep, 0);
  SERVE();
  return (int)n;
}
// The PC sends a packet to endpoint ep. Returns n, or H_NAK / H_STALL.
static int host_out(unsigned ep, const uint8_t *d, unsigned n) {
  if (!listening()) return H_GONE;
  unsigned st = reg[ep] >> 12 & 3;
  if (st == 1) return H_STALL;
  if (st != 3) return H_NAK;
  unsigned a = pma[(8 * ep + 4) / 2];
  for (unsigned i = 0; i < n; i += 2) pma[(a + i) / 2] = (uint16_t)(d[i] | (i + 1 < n ? d[i + 1] << 8 : 0));
  pma[(8 * ep + 6) / 2] = (uint16_t)((pma[(8 * ep + 6) / 2] & 0xFC00) | n);
  if ((reg[ep] >> 14 & 1) != (unsigned)tog_out[ep]) tog_err++;
  tog_out[ep] ^= 1;
  reg[ep] ^= 0x4000;
  reg[ep] = (uint16_t)((reg[ep] & ~0x3800u) | 0x2000);   // NAK until the firmware is ready again; and this was not a set-up packet
  done(ep, 1);
  SERVE();
  return (int)n;
}
// A whole request that reads from the device. Returns the bytes received, or H_STALL.
static int ctrl_in(uint8_t type, uint8_t req, uint16_t val, uint16_t idx, uint16_t len, uint8_t *out) {
  uint8_t s[8] = {type, req, (uint8_t)val, (uint8_t)(val >> 8), (uint8_t)idx, (uint8_t)(idx >> 8), (uint8_t)len, (uint8_t)(len >> 8)};
  int got = 0;
  host_setup(s);
  for (;;) {
    uint8_t b[64];
    int n = host_in(0, b);
    if (n == H_STALL) return H_STALL;
    if (n < 0) return -10;                          // the answer never came
    memcpy(out + got, b, (size_t)n); got += n;
    if (n < 64 || got >= len) break;
  }
  tog_out[0] = 1;
  if (host_out(0, (const uint8_t *)"", 0) != 0) return -11;   // the PC's "thank you"
  return got;
}
// A whole request with no answer, with or without data of its own. 0, or H_STALL.
static int ctrl_out(uint8_t type, uint8_t req, uint16_t val, uint16_t idx, const uint8_t *data, uint16_t len) {
  uint8_t s[8] = {type, req, (uint8_t)val, (uint8_t)(val >> 8), (uint8_t)idx, (uint8_t)(idx >> 8), (uint8_t)len, (uint8_t)(len >> 8)}, b[64];
  host_setup(s);
  if (len) { int r = host_out(0, data, len); if (r < 0) return r == H_STALL ? H_STALL : -12; }
  tog_in[0] = 1;
  int n = host_in(0, b);
  return n == 0 ? 0 : n == H_STALL ? H_STALL : -13;
}
static int enumerate(void) {                         // what a PC does when the port is plugged in
  uint8_t b[256];
  host_reset();
  if (ctrl_in(0x80, 6, 0x0100, 0, 64, b) != 18) return 0;
  if (ctrl_out(0x00, 5, 7, 0, NULL, 0) != 0) return 0;
  host_addr = 7;
  if (ctrl_in(0x80, 6, 0x0200, 0, 9, b) != 9) return 0;
  if (ctrl_in(0x80, 6, 0x0200, 0, 67, b) != 67) return 0;
  if (ctrl_out(0x00, 9, 1, 0, NULL, 0) != 0) return 0;
  tog_in[1] = tog_out[1] = 0;                        // a new configuration starts both ways at DATA0
  return usb_connected();
}
// Read everything the device has to send; returns the byte count (packets are checked by the caller)
static int drain(uint8_t *out, int max, int *packets, int *last) {
  int got = 0, n;
  uint8_t b[64];
  *packets = 0; *last = -1;
  while ((n = host_in(1, b)) >= 0 && got + n <= max) { memcpy(out + got, b, (size_t)n); got += n; (*packets)++; *last = n; }
  return got;
}

// A PC that reads while the firmware is in the middle of something: each time the firmware looks at
// the clock (it does inside its waits) the PC may take one packet. What that raises is an interrupt:
// it runs at once if the interrupt is enabled, and otherwise waits until the firmware lets it in.
static int busy_pc, in_tick, irq_pending, irq_late, irq_at_once, cap_n;
static uint8_t cap[8192];
static void irq_fire(void) { if (irq_pending && irq_enabled) { irq_pending = 0; usb_irq_handler(); } }
static uint32_t tick(void) {
  uint32_t t = sim_ms++;
  if (busy_pc && !in_tick && t % 90 == 0) {         // a 64-byte packet every 90 ms: slower than the firmware fills its queue, inside its 100 ms patience
    uint8_t p[64];
    in_tick = 1; lazy = 1;                           // the packet moves on the wire; nothing in the firmware runs yet
    int n = host_in(1, p);
    lazy = 0; in_tick = 0;
    if (n >= 0) {
      if (cap_n + n <= (int)sizeof cap) { memcpy(cap + cap_n, p, (size_t)n); cap_n += n; }
      irq_pending = 1;
      if (irq_enabled) irq_at_once++; else irq_late++;
      irq_fire();
    }
  }
  return t;
}

int main(void) {
  static uint8_t b[8192], pat[8192];
  int pk, last;
  for (unsigned i = 0; i < sizeof pat; i++) pat[i] = (uint8_t)(i * 31 + i / 251);
  printf("F V2 USB serial port\n");

  on_crystal = 0; usb_start(); usb_poll();
  expect("without the crystal the port stays off", !usb_connected() && apb1enr == 0 && pullup_n == 0);
  on_crystal = 1; clk_cfg = 3u << 22;
  reg[0x60 / 4] = 0;
  usb_start();
  expect("48 MHz is the core clock divided by 3.5, and the port's clock is on", (clk_cfg >> 27 & 1) && !(clk_cfg >> 22 & 3) && (apb1enr >> 23 & 1) && !(apb1rstr >> 23 & 1));
  expect("the pull-up goes off, then on: the PC sees the unit plugged in afresh", pullup_n == 2 && pullup_log[0] == 0 && pullup_log[1] == 1 && sim_ms >= 20);
  expect("two interrupt sources are on, a packet through and a bus reset, and the interrupt itself", reg[0x40 / 4] == 0x8400 && irq_enabled);
  { int e = irq_enabled, o = irq_offs;
    usb_hold(); usb_hold(); int inner = irq_enabled; usb_poll(); int still = irq_enabled; usb_release(); int half = irq_enabled; usb_release();
    expect("held off, it stays off through nested holds and a poll, and comes back with the last release", e && !inner && !still && !half && irq_enabled && irq_offs > o); }

  host_reset();
  expect("after a bus reset: address 0, the control endpoint listening", reg[0x4C / 4] == 0x80 && (reg[0] >> 12 & 3) == 3 && (reg[0] & 0x0600) == 0x0200);
  expect("device descriptor: 18 bytes, a serial port with the ID 0483:5740", ctrl_in(0x80, 6, 0x0100, 0, 64, b) == 18 && b[0] == 18 && b[1] == 1 && b[4] == 2 && b[7] == 64 &&
         b[8] == 0x83 && b[9] == 0x04 && b[10] == 0x40 && b[11] == 0x57 && b[17] == 1);
  expect("asked for 8 bytes of it, 8 come", ctrl_in(0x80, 6, 0x0100, 0, 8, b) == 8);
  expect("a new address is acknowledged at the old one", ctrl_out(0x00, 5, 7, 0, NULL, 0) == 0 && (reg[0x4C / 4] & 0x7F) == 7);
  host_addr = 7;
  expect("configuration descriptor, first 9 bytes: 67 in all, two interfaces", ctrl_in(0x80, 6, 0x0200, 0, 9, b) == 9 && b[2] == 67 && b[3] == 0 && b[4] == 2);
  { int n = ctrl_in(0x80, 6, 0x0200, 0, 255, b), eps = 0, total = 0;
    for (int i = 0; i < n; i += b[i]) { if (!b[i]) { total = -1; break; } if (b[i + 1] == 5) eps++; total = i + b[i]; }
    expect("all of it: 67 bytes in two packets, well formed, three endpoints", n == 67 && total == 67 && eps == 3 && b[9 + 5] == 2 && b[9 + 6] == 2); }
  expect("asked for exactly 64 bytes, 64 come and nothing after", ctrl_in(0x80, 6, 0x0200, 0, 64, b) == 64);
  expect("language list", ctrl_in(0x80, 6, 0x0300, 0, 255, b) == 4 && b[2] == 0x09 && b[3] == 0x04);
  { int n = ctrl_in(0x80, 6, 0x0302, 0x0409, 255, b);
    char t[32] = ""; for (int i = 2; i < n && i < 60; i += 2) t[i / 2 - 1] = (char)b[i];
    expect("the product name is NanoVNA-F V2", n == 2 + 2 * 12 && b[1] == 3 && !strcmp(t, "NanoVNA-F V2")); }
  expect("maker and serial number strings", ctrl_in(0x80, 6, 0x0301, 0x0409, 255, b) > 4 && ctrl_in(0x80, 6, 0x0303, 0x0409, 255, b) > 4);
  expect("a descriptor we do not have is refused", ctrl_in(0x80, 6, 0x0600, 0, 10, b) == H_STALL && ctrl_in(0x80, 6, 0x0304, 0x0409, 255, b) == H_STALL);
  expect("and the next request is answered all the same", ctrl_in(0x80, 6, 0x0100, 0, 64, b) == 18);
  expect("not set up yet: no data endpoint, nothing sent", !usb_connected() && (usb_write("x", 1), host_in(1, b)) == H_NAK);
  expect("the PC chooses the configuration: the port is there", ctrl_out(0x00, 9, 1, 0, NULL, 0) == 0 && usb_connected() &&
         (reg[1] & 0x060F) == 0x0001 && (reg[2] & 0x060F) == 0x0602 && (reg[1] >> 12 & 3) == 3);
  tog_in[1] = tog_out[1] = 0;
  expect("which configuration, device status", ctrl_in(0x80, 8, 0, 0, 1, b) == 1 && b[0] == 1 && ctrl_in(0x80, 0, 0, 0, 2, b) == 2);
  { static const uint8_t lc[7] = {0x80, 0x25, 0, 0, 0, 0, 8};   // 9600 8N1
    expect("line settings are taken", ctrl_out(0x21, 0x20, 0, 0, lc, 7) == 0);
    expect("and given back", ctrl_in(0xA1, 0x21, 0, 0, 7, b) == 7 && !memcmp(b, lc, 7)); }
  expect("DTR and RTS, and a break, are accepted", ctrl_out(0x21, 0x22, 3, 0, NULL, 0) == 0 && ctrl_out(0x21, 0x23, 0, 0, NULL, 0) == 0);
  expect("a request nobody knows is refused", ctrl_out(0x21, 0x77, 0, 0, NULL, 0) == H_STALL && ctrl_out(0x40, 1, 0, 0, NULL, 0) == H_STALL);
  expect("the notification endpoint never has anything", host_in(2, b) == H_NAK);

  printf("requests that arrive before the last one was looked at\n");
  { // The firmware only looks at the bus every few milliseconds. A PC may read the first packet of an
    // answer, give up on the rest and ask something else, all in between two looks.
    uint8_t s1[8] = {0x80, 6, 0x00, 0x02, 0, 0, 67, 0}, s2[8] = {0x80, 6, 0x00, 0x01, 0, 0, 18, 0};
    host_setup(s1);
    lazy = 1;
    int n1 = host_in(0, b);                          // first 64 bytes of the configuration
    host_setup(s2);                                  // "never mind: the device descriptor, please"
    lazy = 0;
    for (int i = 0; i < 4; i++) usb_poll();
    int n2 = host_in(0, b);
    expect("a new request cuts an unfinished answer short and gets its own answer, whole",
           n1 == 64 && n2 == 18 && b[0] == 18 && b[1] == 1 && b[8] == 0x83 && host_in(0, b + 32) == H_NAK);
    tog_out[0] = 1; host_out(0, (const uint8_t *)"", 0); }
  { // The same with a change of address as the second request: the old "sent" flag must not make the
    // new address take effect before the PC has had its acknowledgement at the old one.
    uint8_t s1[8] = {0x80, 6, 0x00, 0x01, 0, 0, 8, 0}, s2[8] = {0x00, 5, 9, 0, 0, 0, 0, 0};
    host_setup(s1);
    lazy = 1;
    host_in(0, b);                                   // the 8 bytes; its "sent" flag is left unseen
    host_setup(s2);
    lazy = 0;
    for (int i = 0; i < 4; i++) usb_poll();
    int before = reg[0x4C / 4] & 0x7F;
    tog_in[0] = 1;
    int ack = host_in(0, b);
    expect("a new address still waits for its own acknowledgement", before == 7 && ack == 0 && (reg[0x4C / 4] & 0x7F) == 9);
    host_addr = 9; }
  { // And a request straight after a change of address, before the firmware saw that it was acknowledged
    uint8_t s1[8] = {0x00, 5, 7, 0, 0, 0, 0, 0}, s2[8] = {0x80, 6, 0x00, 0x01, 0, 0, 18, 0};
    host_setup(s1);
    lazy = 1;
    tog_in[0] = 1; host_in(0, b);                    // acknowledged at 9; the firmware has not looked yet
    lazy = 0;
    usb_poll();
    expect("an acknowledged address is taken up at the next look", (reg[0x4C / 4] & 0x7F) == 7);
    host_addr = 7;
    host_setup(s2);
    expect("and the PC is answered there", host_in(0, b) == 18);
    tog_out[0] = 1; host_out(0, (const uint8_t *)"", 0); }
  { static const uint8_t five[5] = {1, 2, 3, 4, 5};
    expect("a request with data we do not take is refused at its data, not swallowed", ctrl_out(0x21, 0x20, 0, 0, five, 5) == H_STALL && ctrl_out(0x00, 7, 0x0100, 0, five, 5) == H_STALL);
    expect("the line settings are untouched by it", ctrl_in(0xA1, 0x21, 0, 0, 7, b) == 7 && b[0] == 0x80 && b[1] == 0x25); }
  expect("a configuration we do not have is refused; the port stays", ctrl_out(0x00, 9, 2, 0, NULL, 0) == H_STALL && usb_connected());

  printf("data\n");
  expect("nothing to read at first", usb_read() == -1);
  expect("the PC sends a line", host_out(1, (const uint8_t *)"help\r", 5) == 5);
  { char t[8] = ""; int n = 0, c; while ((c = usb_read()) >= 0 && n < 7) t[n++] = (char)c;
    expect("and it is read byte by byte", !strcmp(t, "help\r") && usb_read() == -1); }
  usb_write("ch> ", 4);
  expect("a short answer is one packet", drain(b, sizeof b, &pk, &last) == 4 && pk == 1 && !memcmp(b, "ch> ", 4));
  usb_write(pat, 64);
  expect("exactly 64 bytes: a full packet, then an empty one to say that was all", drain(b, sizeof b, &pk, &last) == 64 && pk == 2 && last == 0 && !memcmp(b, pat, 64));
  usb_write(pat, 200);
  expect("200 bytes: three full packets and one of 8", drain(b, sizeof b, &pk, &last) == 200 && pk == 4 && last == 8 && !memcmp(b, pat, 200));
  { int got = 0;                                     // more than the queue holds, the PC reading as it goes
    for (int i = 0; i < 6000; i += 100) { usb_write(pat + i, 100); int n = drain(b + got, (int)sizeof b - got, &pk, &last); got += n; }
    expect("6000 bytes written while the PC reads: all of them, in order", got == 6000 && !memcmp(b, pat, 6000)); }
  expect("every packet so far carried the toggle the PC expected", tog_err == 0);

  printf("a PC that sends faster than it is read\n");
  { int sent = 0, r;
    while (sent < 64 * 8 && (r = host_out(1, pat + sent, 64)) == 64) sent += 64;
    expect("the fourth packet is held, the fifth is told to wait", sent == 64 * 4 && host_out(1, pat + sent, 64) == H_NAK);
    int got = 0, c;
    for (int i = 0; i < 100 && (c = usb_read()) >= 0; i++) b[got++] = (uint8_t)c;
    usb_poll();
    expect("once there is room the held packet comes through", host_out(1, pat + sent, 64) == 64);
    sent += 64;
    for (int empty = 0; empty < 2;) { if ((c = usb_read()) >= 0) { b[got++] = (uint8_t)c; empty = 0; } else { usb_poll(); empty++; } }
    expect("and not a byte is lost or out of order", got == sent && !memcmp(b, pat, (size_t)sent)); }

  printf("a PC that stops reading\n");
  { uint32_t t0 = sim_ms;
    usb_write(pat, 5000);                            // nobody is reading
    expect("writing gives up after a moment instead of hanging", sim_ms - t0 < 5000 && tx_stuck);
    t0 = sim_ms; usb_write(pat, 5000);
    expect("and does not wait again while nobody reads", sim_ms - t0 < 50);
    int n = drain(b, sizeof b, &pk, &last);
    expect("when the PC reads again it gets what was queued, in order", n >= (int)TXQ - 1 && n <= (int)TXQ + 64 && !memcmp(b, pat, (size_t)n));   // the queue, and the packet that was already on its way
    usb_write("ok\r\n", 4);
    expect("and new output goes through", drain(b, sizeof b, &pk, &last) == 4 && !memcmp(b, "ok\r\n", 4)); }
  { usb_write(pat, 30);
    uint32_t t0 = sim_ms;
    usb_flush();
    expect("flush gives up after its 100 ms when the PC has not read", sim_ms - t0 >= 100 && sim_ms - t0 < 110);
    expect("and what was written is still there for the PC", drain(b, sizeof b, &pk, &last) == 30 && !memcmp(b, pat, 30)); }

  printf("the PC reads in the middle of one long write\n");
  { int bad0 = irq_bad, stuck0 = tx_stuck;
    int tin = tog_in[1];
    cap_n = 0; irq_late = irq_at_once = 0;
    usb_write(pat, 2000);                            // the queue all but full, nobody reading yet
    busy_pc = 1;
    usb_write(pat + 2000, 4000);                     // more than it holds: the firmware has to wait for the PC inside the call
    busy_pc = 0;
    int n = drain(cap + cap_n, (int)sizeof cap - cap_n, &pk, &last);
    expect("6000 bytes in one call, the PC taking packets meanwhile: all of them, in order", cap_n + n == 6000 && !memcmp(cap, pat, 6000));
    expect("packets were taken both while the interrupt was let in and while it was held off", irq_at_once > 0 && irq_late > 0);
    expect("a held-off interrupt ran as soon as it was let in, never inside the held part", irq_pending == 0 && irq_bad == bad0);
    expect("the write never gave up, and the toggles stayed right", tx_stuck == stuck0 && tog_err == 0);
    if (tog_in[1] != tin) { usb_write(pat, 1); drain(b, sizeof b, &pk, &last); } }   // leave the toggle as the next part found it before

  printf("the PC starts an endpoint again, and takes the configuration away\n");
  usb_write(pat, 10); drain(b, sizeof b, &pk, &last);          // one packet each way: both toggles now at DATA1
  host_out(1, pat, 3); while (usb_read() >= 0) {}
  expect("(the toggles are at DATA1 now)", tog_in[1] == 1 && tog_out[1] == 1);
  expect("clearing a halt on the two data endpoints is accepted", ctrl_out(0x02, 1, 0, 0x81, NULL, 0) == 0 && ctrl_out(0x02, 1, 0, 0x01, NULL, 0) == 0);
  tog_in[1] = tog_out[1] = 0;                                    // the PC starts both again at DATA0
  { int e0 = tog_err;
    usb_write("abc", 3);
    int n = drain(b, sizeof b, &pk, &last);
    int o = host_out(1, (const uint8_t *)"xyz", 3);
    expect("and so does the unit: data goes both ways with the toggles the PC expects", n == 3 && !memcmp(b, "abc", 3) && o == 3 && usb_read() == 'x' && usb_read() == 'y' && usb_read() == 'z' && tog_err == e0); }
  expect("configuration 0: no port any more, the data endpoint takes nothing", ctrl_out(0x00, 9, 0, 0, NULL, 0) == 0 && !usb_connected() && host_out(1, pat, 4) == H_NAK && host_in(1, b) == H_NAK);
  expect("configuration 1 again: it is back", ctrl_out(0x00, 9, 1, 0, NULL, 0) == 0 && usb_connected());
  tog_in[1] = tog_out[1] = 0;
  usb_write("ch> ", 4);
  expect("and works", drain(b, sizeof b, &pk, &last) == 4 && !memcmp(b, "ch> ", 4) && host_out(1, (const uint8_t *)"q", 1) == 1 && usb_read() == 'q');

  printf("unplugged and plugged in again\n");
  usb_write(pat, 300); host_out(1, pat, 10);
  host_reset();
  expect("a reset in the middle: not set up any more, queues empty", !usb_connected() && usb_read() == -1 && reg[0x4C / 4] == 0x80);
  usb_write(pat, 100);                               // dropped: no port
  expect("the PC sets the port up again", enumerate());
  expect("nothing left over from before", host_in(1, b) == H_NAK && usb_read() == -1);
  usb_write("ch> ", 4);
  expect("and it works as before", drain(b, sizeof b, &pk, &last) == 4 && !memcmp(b, "ch> ", 4) && host_out(1, (const uint8_t *)"x", 1) == 1 && usb_read() == 'x');
  { int ok = 1;                                      // ten more times, with traffic each time
    for (int i = 0; i < 10 && ok; i++) {
      usb_write(pat, 70 + i);
      ok = enumerate();
      usb_write(pat, 65);
      ok = ok && drain(b, sizeof b, &pk, &last) == 65 && !memcmp(b, pat, 65);
    }
    expect("ten more resets, each followed by a working port", ok); }
  expect("toggles were right all the way through", tog_err == 0);
  expect("the interrupt was never left off between two packets", irq_bad == 0 && irq_enabled);
  printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
  return fails != 0;
}
