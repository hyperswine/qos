#include "mpu.h"
OUTPUT_ARCH(riscv)
ENTRY(_start)
#ifdef MPU_HANDOFF
#define KERNEL_BYTES 0x360000
#elif defined(MPU_GAME)
#define KERNEL_BYTES 0x2c0000
#elif defined(MPU_DESKTOP_SD)
#define KERNEL_BYTES (MPU_SYSTEM_BYTES - 1048576)
#elif defined(MPU_DESKTOP)
#define KERNEL_BYTES (MPU_SYSTEM_BYTES - 0x260000)
#elif defined(MPU_DISPLAY_APP)
#define KERNEL_BYTES (MPU_SYSTEM_BYTES - 2097152)
#elif defined(MPU_SOAK)
#define KERNEL_BYTES (MPU_SYSTEM_BYTES - 1048576)
#else
#define KERNEL_BYTES MPU_SYSTEM_BYTES
#endif
MEMORY { RAM (rwx) : ORIGIN = MPU_RAM, LENGTH = KERNEL_BYTES }
SECTIONS {
  .text : { KEEP(*(.text.entry)) *(.text .text.*) } > RAM
  .rodata : { *(.rodata .rodata.* .srodata .srodata.*) } > RAM
  .data : { . = ALIGN(16); *(.data .data.*) PROVIDE(__global_pointer$ = . + 0x800); *(.sdata .sdata.*) } > RAM
  _image_end = .;
  ASSERT(_image_end - ORIGIN(RAM) <= 2M, "SDRAM loader currently supports 2 MiB images")
  .bss (NOLOAD) : {
    . = ALIGN(16); _bss_start = .;
    *(.bss .bss.* .sbss .sbss.* COMMON)
    . = ALIGN(16); _bss_end = .;
  } > RAM
  _heap_start = .;
  _stack_top = ORIGIN(RAM) + LENGTH(RAM);
  _heap_end = _stack_top - 64K;
  ASSERT(_heap_start + 4K <= _heap_end, "Spectre-MPU image leaves less than 4 KiB heap and 64 KiB stack")
}
