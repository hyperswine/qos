/* ram.ld -- a RAM-loaded test image in the 64 KiB of low internal SRAM
 * that the ROM downloader leaves free (qualified in fprisc
 * machine/builtin/esp32p4/baremetal/ram.ld). */
ENTRY(_start)
MEMORY { ram (rwx) : ORIGIN = 0x4ff10000, LENGTH = 64K }
PHDRS { code PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  .text : { KEEP(*(.text.entry)) *(.text .text.*) } > ram :code
  .data : { *(.rodata .rodata.* .srodata .srodata.* .sdata .sdata.* .data .data.*) } > ram :data
  .bss (NOLOAD) : {
    . = ALIGN(4);
    _bss_start = .;
    *(.sbss .sbss.* .bss .bss.* COMMON)
    . = ALIGN(4);
    _bss_end = .;
  } > ram :data
  _stack_top = ORIGIN(ram) + LENGTH(ram);
  ASSERT(_bss_end + 8192 <= _stack_top, "the image leaves less than 8 KiB of stack")
}
