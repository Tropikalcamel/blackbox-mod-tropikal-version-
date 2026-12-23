/* test-only layout for run_pitch_arm.py: code in "flash", data + bss in RAM, both loaded by the harness */
MEMORY { FLASH (rx) : ORIGIN = 0x08100000, LENGTH = 1M
         RAM  (rwx) : ORIGIN = 0x24000000, LENGTH = 512K }
SECTIONS {
  .text : { *(.text*) *(.rodata*) } > FLASH
  .data : { *(.data*) } > RAM AT > FLASH
  .bss  (NOLOAD) : { *(.bss*) *(COMMON) } > RAM
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
