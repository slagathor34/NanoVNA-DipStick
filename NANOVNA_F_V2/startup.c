#include <stdint.h>
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
int main(void);
// Rev.C has always started this way. Rev.D now does too: the processor is put in a known state
// first, whatever the bootloader left, and a fault shows a screen instead of a silent stop.
// The V3 build keeps the plain start it has run with on a real unit.
#if defined(DT_FV2_REVC) || !defined(DT_FV3)
#define DT_HARD_START
#endif
#ifdef DT_HARD_START
#define Reset_Handler start_c   /* the stack is set first, whatever the bootloader left */
__attribute__((used))
#endif
void Reset_Handler(void) {
  uint32_t *s = &_sidata, *d = &_sdata;
  while (d < &_edata) *d++ = *s++;
  for (d = &_sbss; d < &_ebss;) *d++ = 0;
  main();
  for (;;) {}
}
#ifdef DT_HARD_START
#undef Reset_Handler
__attribute__((naked)) void Reset_Handler(void) {
#ifdef DT_FV2_REVC
  __asm volatile ("cpsid i\n movs r0, #0\n msr control, r0\n isb\n ldr r0, =_estack\n msr msp, r0\n b start_c");
#else   /* Rev.D: also no interrupt priority mask left over */
  __asm volatile ("cpsid i\n movs r0, #0\n msr control, r0\n msr basepri, r0\n isb\n ldr r0, =_estack\n msr msp, r0\n b start_c");
#endif
}
#ifdef DT_FV2_REVC
__attribute__((naked)) void Default_Handler(void) {
  __asm volatile ("mrs r0, msp\n ldr r1, =_estack\n msr msp, r1\n b fault_show");
}
#else
/* Rev.D: the faulting address is read from the old stack before the stack is moved, because the
   screen code's own stack use could otherwise overwrite it when the fault came early. */
__attribute__((naked)) void Default_Handler(void) {
  __asm volatile ("cpsid i\n mrs r0, msp\n ldr r3, =_estack\n movs r1, #0\n"
                  " ldr r2, =0x20000000\n cmp r0, r2\n bcc 1f\n"
                  " sub r2, r3, #32\n cmp r0, r2\n bhi 1f\n"
                  " ldr r0, [r0, #24]\n movs r1, #1\n"
                  "1: msr msp, r3\n b fault_show_pc");
}
#endif
#else
void Default_Handler(void) { for (;;) {} }
#endif
#if defined(DT_FV2) && !defined(DT_FV2_REVC) && !defined(DT_FV3) && !defined(DT_F1)
/* Rev.D: one interrupt is used, the USB port's (number 20; usb.c). Everything else still ends on the crash screen. */
void usb_irq_handler(void);
__attribute__((section(".isr_vector"), used))
const void *const vectors[16 + 60] = {
  &_estack, (void *)Reset_Handler,
  [2 ... 16 + 19] = (void *)Default_Handler,
  [16 + 20] = (void *)usb_irq_handler,
  [16 + 21 ... 75] = (void *)Default_Handler,
};
#else
__attribute__((section(".isr_vector"), used))
const void *const vectors[16 + 60] = {
  &_estack, (void *)Reset_Handler,
  [2 ... 75] = (void *)Default_Handler,
};
#endif
