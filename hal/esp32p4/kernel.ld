/* kernel.ld -- a QOS kernel in the ESP32-P4's PSRAM: loaded at its start
 * by loader.c, which passes the memory's size; kernel.c refuses to run on
 * a part of another size than LENGTH here. The symbols are the ones the
 * runtime and start.S ask for (as bsp/spectre-mpu/system.ld.S). */
OUTPUT_ARCH(riscv)
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x48000000, LENGTH = 32M }
SECTIONS {
  .text : { KEEP(*(.text.entry)) *(.text .text.*) } > RAM
  .rodata : { *(.rodata .rodata.* .srodata .srodata.*) } > RAM
  .data : { . = ALIGN(16); *(.data .data.*) PROVIDE(__global_pointer$ = . + 0x800); *(.sdata .sdata.*) } > RAM
  _image_end = .;
  .bss (NOLOAD) : {
    . = ALIGN(16); _bss_start = .;
    *(.bss .bss.* .sbss .sbss.* COMMON)
    . = ALIGN(16); _bss_end = .;
  } > RAM
  _heap_start = .;
  _memory_bytes = LENGTH(RAM);
  _stack_top = ORIGIN(RAM) + LENGTH(RAM);
  _heap_end = _stack_top - 64K;
  ASSERT(_heap_start + 4K <= _heap_end, "the image leaves less than 4 KiB of heap under a 64 KiB stack")
}
