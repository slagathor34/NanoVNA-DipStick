/*
 * DipStick for NanoVNA-F V2 (Rev.D): the USB port as a serial port. See usb.c.
 * GPL v3 or later, like DipStick.
 */
#pragma once
void usb_start(void);                       /* switch the port on (only when running from the crystal) */
void usb_poll(void);                        /* serve the bus from the main program (the interrupt does the same) */
int  usb_connected(void);                   /* a PC has set the port up */
int  usb_read(void);                        /* the next byte from the PC, or -1 */
void usb_write(const void *data, unsigned n);   /* to the PC; dropped if no program is reading the port */
void usb_irq_handler(void);                 /* interrupt 20 */
void usb_hold(void);                        /* keep the interrupt off, e.g. while flash is being written; nests */
void usb_release(void);
void usb_halt(void);                        /* stop serving the port: for the crash screen, with interrupts masked */
void usb_flush(void);                       /* wait, briefly, for what was written to go */
