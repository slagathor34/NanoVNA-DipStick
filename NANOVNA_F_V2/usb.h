/*
 * DipStick for NanoVNA-F V2 (Rev.D): the USB port as a serial port. See usb.c.
 * GPL v3 or later, like DipStick.
 */
#pragma once
void usb_start(void);                       /* switch the port on (only when running from the crystal) */
void usb_poll(void);                        /* serve the bus: call it every few milliseconds, from anywhere */
int  usb_connected(void);                   /* a PC has set the port up */
int  usb_read(void);                        /* the next byte from the PC, or -1 */
void usb_write(const void *data, unsigned n);   /* to the PC; dropped if no program is reading the port */
void usb_flush(void);                       /* wait, briefly, for what was written to go */
