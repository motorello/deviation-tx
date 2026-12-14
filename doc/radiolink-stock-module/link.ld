MEMORY { RAM (rwx) : ORIGIN = 0x2000C000, LENGTH = 12K }
SECTIONS {
  .text : { KEEP(*(.vec)) *(.text*) *(.rodata*) *(.data*) } > RAM
  .bss (NOLOAD) : { *(.bss*) *(COMMON) } > RAM
}
