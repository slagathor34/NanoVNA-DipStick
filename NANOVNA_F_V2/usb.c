/*
 * DipStick for NanoVNA-F V2 (Rev.D): the USB port as a serial port (CDC ACM), for the console in
 * shell.c. Written from scratch for this board by slagathor34. GPL v3 or later, like DipStick.
 *
 * The bus is served from the USB interrupt (number 20), the only interrupt this firmware uses. It
 * has to be: a PC gives a device two milliseconds to take up a new address, and a screen redraw or
 * a flash erase keeps the main loop away for far longer. (The first version only looked at the bus
 * from the main loop and from waits, and a Mac gave up on it at exactly that step.) The handler
 * takes tens of microseconds, and the receiver's samples arrive by DMA into a buffer two
 * milliseconds deep, so a reading does not notice it.
 *   - Everything the handler and the main program share is touched by the main program only with
 *     the interrupt held off (usb_hold / usb_release, which nest).
 *   - usb_poll() does the same work from the main program. It is still called from the main loop
 *     and from waits: it costs nothing when the handler has already done it.
 *
 * The Artery AT32F403A's full-speed device is the STM32F103's: the same endpoint registers, the
 * same packet memory at 0x40006000 with one 16-bit word every four bytes. What differs:
 *   - 48 MHz for it comes from the 168 MHz core clock divided by 3.5 (clock configuration bit 27
 *     set, bits 23:22 clear), so USB only starts when the unit is running from its crystal.
 *   - The pull-up on D+ that tells the host a device is there is inside the chip: bit 1 of the
 *     register at 0x40005C60, 0 = on.
 *
 * Every register and packet memory access goes through USB_RD / USB_WR and PMA_RD / PMA_WR, so the
 * PC test (tools/sim/fv2_usb_test.c) can put a simulated peripheral behind them and play the host.
 */
#include <stdint.h>
#include <string.h>
#include "usb.h"

#ifndef USB_RD                       /* the PC test has a simulated peripheral instead */
#include "hw.h"
#define USB_RD(off)    ((uint16_t)REG(0x40005C00u + (off)))
#define USB_WR(off, v) (REG(0x40005C00u + (off)) = (uint16_t)(v))
#define PMA_RD(off)    (*(volatile uint16_t *)(0x40006000u + 2u * (off)))   /* off: byte offset in packet memory, even */
#define PMA_WR(off, v) (*(volatile uint16_t *)(0x40006000u + 2u * (off)) = (uint16_t)(v))
#define USB_CLK_CFG    REG(0x40021004)
#define USB_APB1ENR    REG(0x4002101C)
#define USB_APB1RSTR   REG(0x40021010)
#define USB_WAIT_MS(n) delay_ms(n)
#define USB_NOW_MS()   now_ms()
#define USB_ON_CRYSTAL (cpu_hz == 168000000u)
/* NVIC: interrupt 20 off (and no longer on its way), and on again. Each is also a point the
   compiler may not move memory accesses across ("memory"): what the main program does to the
   queues between the two must really happen between the two. */
#define USB_IRQ_OFF()  do { REG(0xE000E180) = 1u << 20; __asm volatile ("dsb\n isb" ::: "memory"); } while (0)
#define USB_IRQ_ON()   do { __asm volatile ("" ::: "memory"); REG(0xE000E100) = 1u << 20; } while (0)
#endif

#define EPR(n)   (4u * (n))          /* register offsets */
#define CNTR     0x40
#define ISTR     0x44
#define DADDR    0x4C
#define BTABLE   0x50
#define USBCFG   0x60                /* Artery: bit 1 = D+ pull-up off */

#define EP_CTR_RX   0x8000u
#define EP_DTOG_RX  0x4000u
#define EP_STAT_RX  0x3000u
#define EP_SETUP    0x0800u
#define EP_TYPE     0x0600u
#define EP_KIND     0x0100u
#define EP_CTR_TX   0x0080u
#define EP_DTOG_TX  0x0040u
#define EP_STAT_TX  0x0030u
#define EP_ADDR     0x000Fu
#define EP_KEEP     (EP_TYPE | EP_KIND | EP_ADDR)      /* plain read/write bits */
#define EP_BULK     0x0000u
#define EP_CONTROL  0x0200u
#define EP_INTERRUPT 0x0600u
enum { ST_DISABLED = 0, ST_STALL = 1, ST_NAK = 2, ST_VALID = 3 };

#define ISTR_CTR    0x8000u
#define ISTR_RESET  0x0400u
#define CNTR_CTRM    0x8000u         /* interrupt on: a packet went through; */
#define CNTR_RESETM  0x0400u         /* a bus reset */

/* Packet memory: the table of buffers first (8 bytes an endpoint), then the buffers */
#define PM_EP0_TX 0x20
#define PM_EP0_RX 0x60
#define PM_EP1_TX 0xA0
#define PM_EP1_RX 0xE0
#define PM_EP2_TX 0x120
#define BT_ADDR_TX(n)  (8u * (n) + 0)   /* packet memory offsets of endpoint n's table entry */
#define BT_COUNT_TX(n) (8u * (n) + 2)
#define BT_ADDR_RX(n)  (8u * (n) + 4)
#define BT_COUNT_RX(n) (8u * (n) + 6)
#define RX_64 0x8400u                /* a 64-byte receive buffer: 2 blocks of 32 */
#define PKT 64

/* ---- descriptors: a plain CDC ACM serial port, with the ID PC programs for the NanoVNA look for ---- */
static const uint8_t desc_device[18] = {
  18, 1, 0x00, 0x02, 0x02, 0, 0, PKT, 0x83, 0x04, 0x40, 0x57, 0x00, 0x02, 1, 2, 3, 1,
};
static const uint8_t desc_config[67] = {
  9, 2, 67, 0, 2, 1, 0, 0xC0, 50,                 /* two interfaces, self-powered, 100 mA */
  9, 4, 0, 0, 1, 0x02, 0x02, 0x01, 0,             /* 0: control (AT commands, which we ignore) */
  5, 0x24, 0x00, 0x10, 0x01,
  5, 0x24, 0x01, 0x00, 1,
  4, 0x24, 0x02, 0x02,
  5, 0x24, 0x06, 0, 1,
  7, 5, 0x82, 0x03, 8, 0, 0xFF,                   /*    its notification endpoint, never used */
  9, 4, 1, 0, 2, 0x0A, 0, 0, 0,                   /* 1: data */
  7, 5, 0x01, 0x02, PKT, 0, 0,                    /*    from the PC */
  7, 5, 0x81, 0x02, PKT, 0, 0,                    /*    to the PC */
};
static const uint8_t desc_lang[4] = {4, 3, 0x09, 0x04};
static const char *const desc_text[3] = {"DipStick", "NanoVNA-F V2", "FV2-DIPSTICK"};

/* ---- state ---- */
static volatile uint8_t started, configured;
static uint8_t  new_addr;
static uint8_t  irq_live;            /* the interrupt is in use (set once, by usb_start) */
static uint8_t  hold;                /* how many usb_hold() are open */
static const uint8_t *ctl_tx;        /* what is left of the answer to a set-up request */
static uint16_t ctl_left;
static uint8_t  ctl_zlp;             /* the answer ended on a full packet and was shorter than asked for: an empty one follows */
static uint8_t  ctl_out_len;         /* data the host sends after its request (SET_LINE_CODING): how much */
static uint8_t  ctl_buf[PKT];
static uint8_t  line_coding[7] = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8};   /* 115200 8N1: kept and given back, nothing more */

#define RXQ 256u
#define TXQ 2048u
static uint8_t  rxq[RXQ], txq[TXQ];
static volatile uint16_t rx_w, rx_r, tx_w, tx_r;
static volatile uint8_t rx_held;     /* a packet is waiting in the endpoint: no room for it yet */
static volatile uint8_t tx_busy, tx_full;   /* a packet is on its way; it was a full one */
static volatile uint8_t tx_stuck;    /* nobody is reading: output is dropped until a packet gets through */

/* The main program holds the interrupt off while it touches what the handler touches */
void usb_hold(void) { if (irq_live) USB_IRQ_OFF(); hold++; }
void usb_release(void) { if (hold && --hold == 0 && irq_live) USB_IRQ_ON(); }

static uint16_t rx_used(void) { return (uint16_t)((rx_w - rx_r) % RXQ); }
static uint16_t tx_used(void) { return (uint16_t)((tx_w - tx_r) % TXQ); }

/* The endpoint registers: bits 4-5, 6, 12-13 and 14 flip when written 1, bits 7 and 15 clear when written 0 */
static void ep_set(unsigned n, uint16_t set_mask, uint16_t want) {
  uint16_t r = USB_RD(EPR(n));
  USB_WR(EPR(n), ((r & (EP_KEEP | set_mask)) ^ want) | EP_CTR_RX | EP_CTR_TX);
}
static void ep_tx(unsigned n, int stat) { ep_set(n, EP_STAT_TX, (uint16_t)(stat << 4)); }
static void ep_rx(unsigned n, int stat) { ep_set(n, EP_STAT_RX, (uint16_t)(stat << 12)); }
static void ep_clear(unsigned n, uint16_t ctr) { USB_WR(EPR(n), (USB_RD(EPR(n)) & EP_KEEP) | ((EP_CTR_RX | EP_CTR_TX) & ~ctr)); }
/* every status and toggle bit flipped back to 0, the type and address cleared */
static void ep_zero(unsigned n) { USB_WR(EPR(n), USB_RD(EPR(n)) & ~(EP_CTR_RX | EP_CTR_TX | EP_KEEP)); }

static void pm_write(unsigned off, const uint8_t *d, unsigned n) {
  for (unsigned i = 0; i < n; i += 2) PMA_WR(off + i, d[i] | (i + 1 < n ? d[i + 1] << 8 : 0));
}
static void pm_read(unsigned off, uint8_t *d, unsigned n) {
  for (unsigned i = 0; i < n; i += 2) {
    uint16_t v = PMA_RD(off + i);
    d[i] = (uint8_t)v;
    if (i + 1 < n) d[i + 1] = (uint8_t)(v >> 8);
  }
}

static void bus_reset(void) {
  USB_WR(BTABLE, 0);
  PMA_WR(BT_ADDR_TX(0), PM_EP0_TX); PMA_WR(BT_COUNT_TX(0), 0); PMA_WR(BT_ADDR_RX(0), PM_EP0_RX); PMA_WR(BT_COUNT_RX(0), RX_64);
  PMA_WR(BT_ADDR_TX(1), PM_EP1_TX); PMA_WR(BT_COUNT_TX(1), 0); PMA_WR(BT_ADDR_RX(1), PM_EP1_RX); PMA_WR(BT_COUNT_RX(1), RX_64);
  PMA_WR(BT_ADDR_TX(2), PM_EP2_TX); PMA_WR(BT_COUNT_TX(2), 0);
  for (unsigned n = 0; n < 8; n++) ep_zero(n);
  USB_WR(EPR(0), EP_CONTROL | 0);
  ep_rx(0, ST_VALID); ep_tx(0, ST_NAK);
  configured = 0; new_addr = 0; ctl_left = 0; ctl_zlp = 0; ctl_out_len = 0;
  rx_w = rx_r = tx_w = tx_r = 0; rx_held = tx_busy = tx_full = tx_stuck = 0;
  USB_WR(DADDR, 0x80);                            /* address 0, answering */
}

static void data_endpoints(void) {                /* the host has chosen the configuration */
  ep_zero(1); ep_zero(2);
  PMA_WR(BT_COUNT_RX(1), RX_64);
  USB_WR(EPR(1), EP_BULK | 1);
  USB_WR(EPR(2), EP_INTERRUPT | 2);
  ep_rx(1, ST_VALID); ep_tx(1, ST_NAK);
  ep_tx(2, ST_NAK);
  rx_w = rx_r = tx_w = tx_r = 0;                  /* a new port starts with nothing queued either way */
  rx_held = tx_busy = tx_full = tx_stuck = 0;
  configured = 1;
}

/* Send the next packet of the answer to a set-up request */
static void ctl_send(void) {
  unsigned n = ctl_left > PKT ? PKT : ctl_left;
  pm_write(PM_EP0_TX, ctl_tx, n);
  PMA_WR(BT_COUNT_TX(0), n);
  ctl_tx += n; ctl_left = (uint16_t)(ctl_left - n);
  ep_tx(0, ST_VALID);
}
static void ctl_answer(const uint8_t *d, unsigned len, unsigned asked) {
  if (len > asked) len = asked;
  ctl_tx = d; ctl_left = (uint16_t)len;
  ctl_zlp = len < asked && len && len % PKT == 0;
  ctl_send();
}
static void ctl_ack(void) { ctl_tx = ctl_buf; ctl_left = 0; ctl_zlp = 0; ctl_send(); }   /* the empty packet that ends a request with no answer */
static void ctl_stall(void) { ep_tx(0, ST_STALL); ep_rx(0, ST_STALL); }

/* A request from the host. Returns 0 when it was refused (both directions left answering STALL,
   which the hardware lifts by itself for the next request). */
static int setup(const uint8_t *s) {
  unsigned type = s[0], req = s[1], val = s[2] | (unsigned)s[3] << 8, idx = s[4] | (unsigned)s[5] << 8, len = s[6] | (unsigned)s[7] << 8;
  ctl_left = 0; ctl_zlp = 0; ctl_out_len = 0; new_addr = 0;
  ep_tx(0, ST_NAK);                               /* nothing of an earlier request, or an earlier refusal, is left to send */
  if ((type & 0x60) == 0) {                       /* the requests every device answers */
    switch (req) {
    case 0:                                       /* status: nothing to report */
      ctl_buf[0] = (type & 0x1F) == 0 ? 1 : 0; ctl_buf[1] = 0;   /* the device: self-powered */
      ctl_answer(ctl_buf, 2, len); return 1;
    case 5: new_addr = (uint8_t)(val | 0x80); ctl_ack(); return 1;   /* address: takes effect once this request is done */
    case 6: {                                     /* descriptor */
      unsigned kind = val >> 8, idx = val & 0xFF;
      if (kind == 1) { ctl_answer(desc_device, sizeof desc_device, len); return 1; }
      if (kind == 2) { ctl_answer(desc_config, sizeof desc_config, len); return 1; }
      if (kind == 3 && idx == 0) { ctl_answer(desc_lang, sizeof desc_lang, len); return 1; }
      if (kind == 3 && idx <= 3) {
        const char *t = desc_text[idx - 1];
        unsigned n = 0;
        ctl_buf[1] = 3;
        while (t[n] && 2 + 2 * n + 1 < sizeof ctl_buf) { ctl_buf[2 + 2 * n] = (uint8_t)t[n]; ctl_buf[3 + 2 * n] = 0; n++; }
        ctl_buf[0] = (uint8_t)(2 + 2 * n);
        ctl_answer(ctl_buf, ctl_buf[0], len); return 1;
      }
      break;                                      /* anything else (a high-speed descriptor): we have none */
    }
    case 8: ctl_buf[0] = configured; ctl_answer(ctl_buf, 1, len); return 1;
    case 9:                                       /* configuration: ours is number 1; 0 is "none" */
      if (val == 1) data_endpoints();
      else if (val == 0) { ep_zero(1); ep_zero(2); configured = 0; }
      else break;
      ctl_ack(); return 1;
    case 10: ctl_buf[0] = 0; ctl_answer(ctl_buf, 1, len); return 1;   /* interface setting: the only one */
    case 11: ctl_ack(); return 1;
    case 1:                                       /* clear a feature. For a data endpoint that is "start again": */
      if ((type & 0x1F) == 2 && val == 0 && configured) {   /* its next packet is DATA0, as the host's will be */
        if (idx == 0x81) { ep_set(1, EP_DTOG_TX | EP_STAT_TX, ST_NAK << 4); tx_busy = 0; tx_full = 0; tx_stuck = 0; }
        if (idx == 0x01) { ep_set(1, EP_DTOG_RX | EP_STAT_RX, ST_VALID << 12); rx_held = 0; }
      }
      ctl_ack(); return 1;
    case 3: ctl_ack(); return 1;                  /* set a feature: accepted, nothing to do */
    }
  } else if ((type & 0x60) == 0x20) {             /* the serial port's own */
    switch (req) {
    case 0x20:                                    /* line coding from the host: 7 bytes follow */
      if (len == sizeof line_coding) { ctl_out_len = (uint8_t)len; ep_rx(0, ST_VALID); return 1; }
      break;
    case 0x21: ctl_answer(line_coding, sizeof line_coding, len); return 1;
    case 0x22: ctl_ack(); return 1;                 /* DTR and RTS: accepted, not used */
    case 0x23: ctl_ack(); return 1;                 /* break */
    }
  }
  ctl_stall();
  return 0;
}

static void ep0(uint16_t r) {
  if (r & EP_CTR_RX) {
    unsigned n = PMA_RD(BT_COUNT_RX(0)) & 0x3FF;
    if (n > PKT) n = PKT;
    if (r & EP_SETUP) {
      /* A new request ends whatever the last one had not finished. If its last packet to the host
         did get through meanwhile (r still says so), a new address it carried takes effect first;
         then both "done" flags go, so that nothing below mistakes that old packet for one of this
         request's and sends the next piece too early. */
      uint8_t s[8];
      pm_read(PM_EP0_RX, s, 8);
      if ((r & EP_CTR_TX) && new_addr) USB_WR(DADDR, new_addr);
      ep_clear(0, EP_CTR_RX | EP_CTR_TX);
      if (setup(s) && !ctl_out_len) ep_rx(0, ST_VALID);   /* ready for the end of this request; a refusal stays a refusal */
      return;
    } else {
      ep_clear(0, EP_CTR_RX);
      if (ctl_out_len) {                          /* the data of SET_LINE_CODING */
        if (n == sizeof line_coding) pm_read(PM_EP0_RX, line_coding, n);
        ctl_out_len = 0;
        ctl_ack();
      }
      ep_rx(0, ST_VALID);
    }
  }
  if (r & EP_CTR_TX) {
    ep_clear(0, EP_CTR_TX);
    if (new_addr) { USB_WR(DADDR, new_addr); new_addr = 0; }   /* the acknowledgement went out at the old address: now the new one */
    if (ctl_left) ctl_send();
    else if (ctl_zlp) { ctl_zlp = 0; PMA_WR(BT_COUNT_TX(0), 0); ep_tx(0, ST_VALID); }
  }
}

/* Take the packet waiting in the data endpoint, if there is room for all of it */
static void rx_take(void) {
  unsigned n = PMA_RD(BT_COUNT_RX(1)) & 0x3FF;
  if (n > PKT) n = PKT;
  if (RXQ - 1 - rx_used() < n) { rx_held = 1; return; }
  uint8_t b[PKT];
  pm_read(PM_EP1_RX, b, n);
  for (unsigned i = 0; i < n; i++) { rxq[rx_w] = b[i]; rx_w = (uint16_t)((rx_w + 1) % RXQ); }
  rx_held = 0;
  ep_rx(1, ST_VALID);
}
/* Start the next packet to the PC, if one is not on its way already */
static void tx_kick(void) {
  if (tx_busy || !configured) return;
  unsigned n = tx_used();
  if (!n && !tx_full) return;
  if (n > PKT) n = PKT;
  uint8_t b[PKT];
  for (unsigned i = 0; i < n; i++) { b[i] = txq[tx_r]; tx_r = (uint16_t)((tx_r + 1) % TXQ); }
  pm_write(PM_EP1_TX, b, n);
  PMA_WR(BT_COUNT_TX(1), n);
  tx_full = n == PKT;                             /* after a full packet with nothing behind it, an empty one says "that was all" */
  tx_busy = 1;
  ep_tx(1, ST_VALID);
}

/* The work itself: from the interrupt, or from the main program with the interrupt held off */
static void serve(void) {
  uint16_t is = USB_RD(ISTR);
  if (is & ISTR_RESET) { USB_WR(ISTR, ~ISTR_RESET); bus_reset(); return; }      /* (a flag clears when written 0) */
  if (is & 0x7F00u & ~ISTR_RESET) USB_WR(ISTR, 0x8000u | ISTR_RESET);   /* suspend, wake-up, frame starts, errors: noted, not used */
  for (int guard = 0; guard < 16 && ((is = USB_RD(ISTR)) & ISTR_CTR); guard++) {
    unsigned n = is & 0xF;
    uint16_t r = USB_RD(EPR(n));
    if (n == 0) ep0(r);
    else if (n == 1) {
      if (r & EP_CTR_RX) { ep_clear(1, EP_CTR_RX); rx_take(); }
      if (r & EP_CTR_TX) { ep_clear(1, EP_CTR_TX); tx_busy = 0; tx_stuck = 0; }
    } else ep_clear(n, EP_CTR_RX | EP_CTR_TX);
  }
  if (rx_held) rx_take();
  tx_kick();
}

void usb_irq_handler(void) { if (started) serve(); }   /* interrupt 20 (startup.c) */

void usb_poll(void) {
  if (!started) return;
  usb_hold();
  serve();
  usb_release();
}

void usb_start(void) {
  if (!USB_ON_CRYSTAL) return;                    /* no 48 MHz without the crystal */
  USB_CLK_CFG = (USB_CLK_CFG & ~(3u << 22)) | (1u << 27);   /* 168 MHz / 3.5 */
  USB_APB1ENR |= 1u << 23;
  (void)USB_APB1ENR;
  USB_APB1RSTR |= 1u << 23;                       /* whatever the bootloader's drive left */
  USB_APB1RSTR &= ~(1u << 23);
  (void)USB_APB1RSTR;
  USB_WR(USBCFG, USB_RD(USBCFG) | 2u);            /* pull-up off: to the PC the unit has been unplugged */
  USB_WR(CNTR, 1);                                /* out of power-down, held in reset */
  USB_WAIT_MS(40);
  USB_WR(CNTR, 0);                                /* running */
  USB_WR(ISTR, 0);
  bus_reset();
  started = 1;
  USB_WR(CNTR, CNTR_CTRM | CNTR_RESETM);          /* interrupt for a packet through and for a bus reset, nothing else */
  irq_live = 1;
  USB_IRQ_ON();                                   /* (the caller lets interrupts in: cpsie i) */
  USB_WR(USBCFG, USB_RD(USBCFG) & ~2u);           /* pull-up on: the PC sees a new device and resets the bus */
}

int usb_connected(void) { return started && configured; }

/* For the crash screen: the port is left alone from here on (the caller has masked interrupts) */
void usb_halt(void) { started = 0; }

int usb_read(void) {
  int c = -1;
  usb_hold();
  if (rx_r != rx_w) {
    c = rxq[rx_r];
    rx_r = (uint16_t)((rx_r + 1) % RXQ);
    if (rx_held) rx_take();                       /* room again for a packet that was waiting */
  }
  usb_release();
  return c;
}

void usb_write(const void *data, unsigned n) {
  const uint8_t *d = (const uint8_t *)data;
  if (!usb_connected()) return;
  for (unsigned i = 0; i < n; i++) {
    uint32_t t0 = USB_NOW_MS();
    for (;;) {
      /* Everything is decided and done with the interrupt held off: between a check and the write
         it allows, a bus reset or a finished packet could otherwise change what was checked. */
      usb_hold();
      if (!usb_connected() || tx_stuck) { usb_release(); return; }   /* no program is reading the port: the rest is dropped */
      if (tx_used() < TXQ - 1) {
        txq[tx_w] = d[i];
        tx_w = (uint16_t)((tx_w + 1) % TXQ);
        usb_release();
        break;
      }
      serve();                                    /* full: let it drain, but not for ever */
      if (tx_used() == TXQ - 1 && USB_NOW_MS() - t0 > 100) tx_stuck = 1;
      usb_release();
    }
  }
  usb_poll();
}

void usb_flush(void) {
  uint32_t t0 = USB_NOW_MS();
  while (usb_connected() && !tx_stuck && (tx_used() || tx_busy || tx_full) && USB_NOW_MS() - t0 < 100) usb_poll();
}
