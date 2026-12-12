/* NanoVNA-F V2 (Artery AT32F403AVGT7: 1 MB flash, 96 KB RAM).
 *   0x08000000  64 KB   the U-disk bootloader (never touched)
 *   0x08010000  224 KB  the application (this image; the stock firmware goes here too)
 *   0x08048000  224 KB  where the stock firmware keeps its own settings (left alone)
 *   0x08080000  512 KB  second flash bank: DipStick's settings and calibrations
 */
MEMORY {
  FLASH (rx)  : ORIGIN = 0x08010000, LENGTH = 224K
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 96K
}
_estack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
  .isr_vector : { KEEP(*(.isr_vector)) } > FLASH
  .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > FLASH
  _sidata = LOADADDR(.data);
  .data : { _sdata = .; *(.data*) . = ALIGN(4); _edata = .; } > RAM AT > FLASH
  .bss  : { _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
}
ASSERT(_estack - _ebss >= 8K, "less than 8 KB left for the stack")
